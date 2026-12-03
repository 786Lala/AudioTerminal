#include "track.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <string>
#include <vector>

#ifndef _WIN32
#include <dirent.h>
#include <sys/stat.h>
#endif

#include "audio.h"

namespace mt {

namespace {

std::wstring stemOf(const std::wstring& fileName) {
    size_t dot = fileName.find_last_of(L'.');
    if (dot == std::wstring::npos || dot == 0) return fileName;
    return fileName.substr(0, dot);
}

std::wstring latin1ToWide(const unsigned char* p, size_t n) {
    std::wstring s;
    s.reserve(n);
    for (size_t i = 0; i < n; ++i) {
        if (p[i] == 0) break;
        s += static_cast<wchar_t>(p[i]);
    }
    return s;
}

std::wstring utf16ToWide(const unsigned char* p, size_t n, bool bigEndian) {
    std::wstring s;
    size_t i = 0;
    if (n >= 2) {
        if (p[0] == 0xFF && p[1] == 0xFE) {
            i = 2;
        } else if (p[0] == 0xFE && p[1] == 0xFF) {
            i = 2;
            bigEndian = true;
        }
    }
    for (; i + 1 < n; i += 2) {
        unsigned int c = bigEndian ? ((p[i] << 8) | p[i + 1]) : (p[i] | (p[i + 1] << 8));
        if (c == 0) break;
        s += static_cast<wchar_t>(c);
    }
    return s;
}

std::wstring decodeId3Text(const unsigned char* p, size_t n, int encoding) {
    if (n == 0) return std::wstring();
    std::wstring s;
    switch (encoding) {
        case 0:
            s = latin1ToWide(p, n);
            break;
        case 1:
            s = utf16ToWide(p, n, false);
            break;
        case 2:
            s = utf16ToWide(p, n, true);
            break;
        case 3:
            s = utf8ToWide(std::string(reinterpret_cast<const char*>(p), n));
            break;
        default:
            s = latin1ToWide(p, n);
            break;
    }
    // Some encoders pad UTF-16 text with a stray BOM at the end.
    while (!s.empty() && (s[s.size() - 1] == 0 || s[s.size() - 1] == 0xFEFF))
        s.erase(s.size() - 1);
    return trimW(s);
}

unsigned int be32(const unsigned char* p) {
    return (static_cast<unsigned int>(p[0]) << 24) | (static_cast<unsigned int>(p[1]) << 16) |
           (static_cast<unsigned int>(p[2]) << 8) | static_cast<unsigned int>(p[3]);
}

unsigned int syncsafe32(const unsigned char* p) {
    return ((static_cast<unsigned int>(p[0]) & 0x7F) << 21) |
           ((static_cast<unsigned int>(p[1]) & 0x7F) << 14) |
           ((static_cast<unsigned int>(p[2]) & 0x7F) << 7) |
           (static_cast<unsigned int>(p[3]) & 0x7F);
}

void readId3v2(const std::wstring& path, Track* t) {
    FILE* f = wfopenW(path.c_str(), L"rb");
    if (!f) return;
    unsigned char hdr[10];
    if (std::fread(hdr, 1, 10, f) != 10) {
        std::fclose(f);
        return;
    }
    if (std::memcmp(hdr, "ID3", 3) != 0) {
        std::fclose(f);
        return;
    }
    int version = hdr[3];
    if (version < 2 || version > 4) {
        std::fclose(f);
        return;
    }
    unsigned int tagSize = syncsafe32(hdr + 6);
    size_t limit = tagSize;
    if (limit > 2 * 1024 * 1024) limit = 2 * 1024 * 1024;
    if (limit < 10) {
        std::fclose(f);
        return;
    }
    std::vector<unsigned char> buf(limit);
    size_t got = std::fread(&buf[0], 1, limit, f);
    std::fclose(f);
    if (got < 10) return;

    size_t off = 0;
    // Extended header (v2.3 / v2.4)
    if (hdr[5] & 0x40) {
        if (version == 4)
            off = syncsafe32(&buf[0]);
        else
            off = be32(&buf[0]) + 4;
        if (off >= got) return;
    }

    while (off + 10 <= got) {
        const unsigned char* h = &buf[off];
        if (h[0] == 0) break;  // padding

        char id[8];
        std::memset(id, 0, sizeof(id));
        unsigned int frameSize = 0;
        size_t headerSize = 0;
        if (version == 2) {
            std::memcpy(id, h, 3);
            frameSize = (static_cast<unsigned int>(h[3]) << 16) |
                        (static_cast<unsigned int>(h[4]) << 8) | h[5];
            headerSize = 6;
        } else {
            std::memcpy(id, h, 4);
            frameSize = (version == 4) ? syncsafe32(h + 4) : be32(h + 4);
            headerSize = 10;
        }
        if (frameSize == 0 || off + headerSize + frameSize > got) break;

        const unsigned char* body = h + headerSize;
        std::wstring* dest = NULL;
        if (std::strcmp(id, "TIT2") == 0 || std::strcmp(id, "TT2") == 0)
            dest = &t->title;
        else if (std::strcmp(id, "TPE1") == 0 || std::strcmp(id, "TP1") == 0)
            dest = &t->artist;
        else if (std::strcmp(id, "TALB") == 0 || std::strcmp(id, "TAL") == 0)
            dest = &t->album;
        else if (std::strcmp(id, "TDRC") == 0 || std::strcmp(id, "TYER") == 0 ||
                 std::strcmp(id, "TYE") == 0)
            dest = &t->year;

        if (dest && dest->empty() && frameSize > 1) {
            int enc = body[0];
            std::wstring value = decodeId3Text(body + 1, frameSize - 1, enc);
            if (!value.empty()) *dest = value;
        }

        off += headerSize + frameSize;
    }
}

// Old files carry their tags in a fixed 128-byte trailer.
void readId3v1(const std::wstring& path, Track* t) {
    FILE* f = wfopenW(path.c_str(), L"rb");
    if (!f) return;
    if (std::fseek(f, -128, SEEK_END) != 0) {
        std::fclose(f);
        return;
    }
    unsigned char buf[128];
    size_t n = std::fread(buf, 1, 128, f);
    std::fclose(f);
    if (n != 128 || std::memcmp(buf, "TAG", 3) != 0) return;
    if (t->title.empty()) t->title = latin1ToWide(buf + 3, 30);
    if (t->artist.empty()) t->artist = latin1ToWide(buf + 33, 30);
    if (t->album.empty()) t->album = latin1ToWide(buf + 63, 30);
    if (t->year.empty()) t->year = latin1ToWide(buf + 93, 4);
}

void titleFromFileName(const std::wstring& path, Track* t) {
    std::wstring stem = stemOf(fileNameOf(path));

    size_t i = 0;
    while (i < stem.size() && iswdigit(stem[i])) ++i;
    if (i > 0 && i < stem.size() &&
        (stem[i] == L' ' || stem[i] == L'-' || stem[i] == L'.' || stem[i] == L'_')) {
        size_t j = i;
        while (j < stem.size() &&
               (stem[j] == L' ' || stem[j] == L'-' || stem[j] == L'.' || stem[j] == L'_'))
            ++j;
        if (j < stem.size()) stem = stem.substr(j);
    }

    size_t dash = stem.find(L" - ");
    if (dash != std::wstring::npos && dash > 0 && dash + 3 < stem.size()) {
        std::wstring left = trimW(stem.substr(0, dash));
        std::wstring right = trimW(stem.substr(dash + 3));
        if (t->artist.empty()) t->artist = left;
        if (t->title.empty()) t->title = right;
    } else if (t->title.empty()) {
        t->title = trimW(stem);
    }
    if (t->title.empty()) t->title = fileNameOf(path);
}

std::wstring playlistNameFromMarker(const std::wstring& marker,
                                    const std::wstring& fallback) {
    FILE* f = wfopenW(marker, L"rb");
    if (!f) return fallback;
    char buf[1024];
    std::string text;
    if (std::fgets(buf, sizeof(buf), f)) text = buf;
    std::fclose(f);
    std::wstring name = trimW(utf8ToWide(text));
    return name.empty() ? fallback : name;
}

void scanDir(const std::wstring& dir, int depth, std::vector<Track>& out,
             std::vector<Playlist>* playlists) {
    if (depth > 7) return;

    if (playlists) {
        std::wstring marker = joinPath(dir, L".minitune-playlist");
        if (pathExists(marker)) {
            Playlist playlist;
            playlist.path = dir;
            playlist.name = playlistNameFromMarker(marker, fileNameOf(dir));
            playlists->push_back(playlist);
        }
    }

#ifdef _WIN32
    WIN32_FIND_DATAW fd;
    std::wstring pattern = dir + L"\\*";
    HANDLE h = ::FindFirstFileW(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;

    do {
        std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;

        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (name[0] == L'.') continue;
            if (name == L"$RECYCLE.BIN" || name == L"System Volume Information") continue;
            scanDir(dir + L"\\" + name, depth + 1, out, playlists);
        } else {
            std::wstring path = dir + L"\\" + name;
            std::wstring ext = extensionOf(name);
            if (!isSupportedAudio(ext)) continue;
            Track t;
            if (loadTrack(path, &t)) out.push_back(t);
        }
    } while (::FindNextFileW(h, &fd));

    ::FindClose(h);
#else
    std::string dir8 = wideToUtf8(dir);
    DIR* d = ::opendir(dir8.c_str());
    if (!d) return;
    while (struct dirent* ent = ::readdir(d)) {
        std::string name8 = ent->d_name;
        if (name8 == "." || name8 == "..") continue;
        std::wstring name = utf8ToWide(name8);
        if (name.empty()) continue;

        std::string full8 = dir8 + "/" + name8;
        struct stat st;
        if (::lstat(full8.c_str(), &st) != 0) continue;
        if (S_ISLNK(st.st_mode)) {
            // Follow links to files, but never into linked directories: that
            // keeps a music library of symlinked tracks working without
            // risking a recursive loop.
            if (::stat(full8.c_str(), &st) != 0 || S_ISDIR(st.st_mode)) continue;
        }

        if (S_ISDIR(st.st_mode)) {
            if (name[0] == L'.') continue;
            if (name == L"$RECYCLE.BIN" || name == L"System Volume Information") continue;
            scanDir(dir + L"/" + name, depth + 1, out, playlists);
        } else if (S_ISREG(st.st_mode)) {
            std::wstring ext = extensionOf(name);
            if (!isSupportedAudio(ext)) continue;
            Track t;
            if (loadTrack(dir + L"/" + name, &t)) out.push_back(t);
        }
    }
    ::closedir(d);
#endif
}

// Listens store: one record per line, tab separated:
//   seconds <TAB> plays <TAB> last-played <TAB> escaped UTF-8 path
// Backslash, tab and newline are escaped so any file name round-trips.
std::string escapeStatField(const std::wstring& value) {
    std::string in = wideToUtf8(value);
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        char c = in[i];
        switch (c) {
            case '\\':
                out += "\\\\";
                break;
            case '\t':
                out += "\\t";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            default:
                out += c;
                break;
        }
    }
    return out;
}

std::wstring unescapeStatField(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '\\' && i + 1 < in.size()) {
            char n = in[++i];
            switch (n) {
                case '\\':
                    out += '\\';
                    break;
                case 't':
                    out += '\t';
                    break;
                case 'n':
                    out += '\n';
                    break;
                case 'r':
                    out += '\r';
                    break;
                default:
                    out += '\\';
                    out += n;
                    break;
            }
        } else {
            out += in[i];
        }
    }
    return utf8ToWide(out);
}

// Reads one physical line without relying on a fixed buffer. CR is dropped so
// files written on Windows and Linux are interchangeable.
bool readStatLine(FILE* f, std::string* line) {
    line->clear();
    bool any = false;
    for (;;) {
        int c = std::fgetc(f);
        if (c == EOF) return any;
        any = true;
        if (c == '\n') return true;
        if (c != '\r') line->push_back(static_cast<char>(c));
    }
}

bool parseStatLine(const std::string& line, ListenStat* stat) {
    if (line.empty()) return false;
    size_t t1 = line.find('\t');
    if (t1 == std::string::npos) return false;
    size_t t2 = line.find('\t', t1 + 1);
    if (t2 == std::string::npos) return false;
    size_t t3 = line.find('\t', t2 + 1);
    if (t3 == std::string::npos) return false;

    std::string secS = line.substr(0, t1);
    std::string playsS = line.substr(t1 + 1, t2 - t1 - 1);
    std::string lastS = line.substr(t2 + 1, t3 - t2 - 1);
    if (secS.empty() || playsS.empty() || lastS.empty()) return false;

    stat->seconds = std::strtod(secS.c_str(), NULL);
    stat->plays = static_cast<int>(std::strtol(playsS.c_str(), NULL, 10));
    stat->lastPlayed = std::strtod(lastS.c_str(), NULL);
    stat->path = unescapeStatField(line.substr(t3 + 1));
    if (stat->path.empty() || stat->seconds < 0.0 || stat->plays < 0) return false;
    return true;
}

}  // namespace

std::wstring Track::displayTitle() const {
    if (!title.empty()) return title;
    return fileNameOf(path);
}

std::wstring Track::displayArtist() const {
    if (!artist.empty()) return artist;
    return L"Unknown artist";
}

bool isSupportedAudio(const std::wstring& extension) {
    std::wstring e = toLowerW(extension);
    return e == L"mp3" || e == L"wav" || e == L"flac" || e == L"ogg" || e == L"oga";
}

std::wstring fileNameOf(const std::wstring& path) {
    size_t p = path.find_last_of(L"\\/");
    if (p == std::wstring::npos) return path;
    return path.substr(p + 1);
}

std::wstring directoryOf(const std::wstring& path) {
    size_t p = path.find_last_of(L"\\/");
    if (p == std::wstring::npos) return std::wstring();
    if (p == 2 && path.size() > 1 && path[1] == L':') return path.substr(0, 3);
    return path.substr(0, p);
}

std::wstring extensionOf(const std::wstring& path) {
    std::wstring name = fileNameOf(path);
    size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos || dot + 1 >= name.size()) return std::wstring();
    return name.substr(dot + 1);
}

bool pathExists(const std::wstring& path) {
#ifdef _WIN32
    return ::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
#else
    struct stat st;
    return ::stat(wideToUtf8(path).c_str(), &st) == 0;
#endif
}

bool isDirectory(const std::wstring& path) {
#ifdef _WIN32
    DWORD a = ::GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    struct stat st;
    return ::stat(wideToUtf8(path).c_str(), &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

bool loadListenStats(const std::wstring& file, std::vector<ListenStat>& out) {
    out.clear();
    FILE* f = wfopenW(file, L"rb");
    if (!f) return false;

    std::string line;
    bool first = true;
    while (readStatLine(f, &line)) {
        if (first) {
            first = false;
            // Header makes the file self-describing and easy to version later.
            if (line.compare(0, 18, "MiniTune listening") == 0) continue;
        }
        ListenStat stat;
        if (parseStatLine(line, &stat)) out.push_back(stat);
    }
    std::fclose(f);
    return true;
}

bool saveListenStats(const std::wstring& file, const std::vector<ListenStat>& stats) {
    FILE* f = wfopenW(file, L"wb");
    if (!f) return false;

    std::string out = "MiniTune listening v1\n";
    for (size_t i = 0; i < stats.size(); ++i) {
        const ListenStat& s = stats[i];
        if (s.path.empty()) continue;
        long long seconds = static_cast<long long>(s.seconds + 0.5);
        if (seconds < 0) seconds = 0;
        out += wideToUtf8(intToW(seconds));
        out += '\t';
        out += wideToUtf8(intToW(s.plays));
        out += '\t';
        out += wideToUtf8(intToW(static_cast<long long>(s.lastPlayed)));
        out += '\t';
        out += escapeStatField(s.path);
        out += '\n';
    }

    bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

static void sanitizeFields(Track* t) {
    std::wstring* fields[4] = {&t->title, &t->artist, &t->album, &t->year};
    for (int f = 0; f < 4; ++f) {
        std::wstring& s = *fields[f];
        for (size_t i = 0; i < s.size(); ++i)
            if (s[i] < 32 || s[i] == 127) s[i] = L' ';
        s = trimW(s);
    }
}

bool loadTrack(const std::wstring& path, Track* out) {
    if (!out) return false;
    Track t;
    t.path = path;
    t.ext = extensionOf(path);

    double dur = probeDuration(path);
    if (dur < 0.0) return false;
    t.duration = dur;

    if (toLowerW(t.ext) == L"mp3") {
        readId3v2(path, &t);
        readId3v1(path, &t);
    }
    titleFromFileName(path, &t);
    sanitizeFields(&t);
    *out = t;
    return true;
}

size_t scanMusic(const std::wstring& root, std::vector<Track>& out, std::wstring* error,
                 std::vector<Playlist>* playlists) {
    out.clear();
    if (error) error->clear();
    if (playlists) playlists->clear();
    if (!isDirectory(root)) {
        if (error) *error = L"Folder not found: " + root;
        return 0;
    }
    scanDir(root, 0, out, playlists);
    std::stable_sort(out.begin(), out.end(), [](const Track& a, const Track& b) {
        return naturalLess(a.path, b.path);
    });
    if (playlists) {
        std::stable_sort(playlists->begin(), playlists->end(),
                         [](const Playlist& a, const Playlist& b) {
                             if (naturalLess(a.name, b.name)) return true;
                             if (naturalLess(b.name, a.name)) return false;
                             return naturalLess(a.path, b.path);
                         });
    }
    return out.size();
}

}  // namespace mt

