// download_posix.cpp - Linux/Unix YouTube audio download through yt-dlp.
#include "download.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "track.h"

#ifndef _WIN32

extern char** environ;

namespace mt {

namespace {

const size_t kTailBytes = 16384;

// yt-dlp is updated upstream whenever YouTube changes its player; builds that
// are a few months old start answering with HTTP 403. These are the messages
// that usually mean "the downloader is out of date" rather than "the link is
// bad".
bool needsToolUpdate(const std::wstring& detail) {
    return containsNoCase(detail, L"HTTP Error 403") ||
           containsNoCase(detail, L"forbidden") ||
           containsNoCase(detail, L"sign in to confirm") ||
           containsNoCase(detail, L"not a bot") ||
           containsNoCase(detail, L"page needs to be reloaded") ||
           containsNoCase(detail, L"unable to download video data") ||
           containsNoCase(detail, L"requested format is not available") ||
           containsNoCase(detail, L"signature solving failed");
}

std::wstring moduleDirectory() {
    std::wstring exe = executablePath();
    if (exe.empty()) return std::wstring();
    return directoryOf(exe);
}

std::wstring findNearPlayer(const wchar_t* exe) {
    std::wstring dir = moduleDirectory();
    if (dir.empty()) return std::wstring();
    std::wstring candidates[3] = {
        joinPath(dir, exe),
        joinPath(joinPath(dir, L"tools"), exe),
        joinPath(joinPath(dir, L"bin"), exe),
    };
    for (int i = 0; i < 3; ++i)
        if (isRegularFile(candidates[i])) return candidates[i];
    return std::wstring();
}

std::wstring searchPath(const wchar_t* exe) {
    std::wstring pathVar = environmentVariable(L"PATH");
    if (pathVar.empty()) return std::wstring();
    std::string path = wideToUtf8(pathVar);
    std::string name = wideToUtf8(exe);
    size_t start = 0;
    while (start <= path.size()) {
        size_t colon = path.find(':', start);
        std::string dir = path.substr(start, colon == std::string::npos
                                                 ? std::string::npos
                                                 : colon - start);
        if (!dir.empty()) {
            std::string candidate = dir + "/" + name;
            if (::access(candidate.c_str(), X_OK) == 0) return utf8ToWide(candidate);
        }
        if (colon == std::string::npos) break;
        start = colon + 1;
    }
    return std::wstring();
}

std::wstring findToolInHome(const wchar_t* exe) {
    std::wstring home = environmentVariable(L"HOME");
    if (home.empty()) return std::wstring();
    std::wstring local = joinPath(joinPath(home, L".local"), L"bin");
    std::wstring candidate = joinPath(local, exe);
    if (isRegularFile(candidate)) return candidate;
    return std::wstring();
}

std::wstring findFfmpeg() {
    std::wstring exe = findNearPlayer(L"ffmpeg");
    if (!exe.empty()) return exe;
    exe = findToolInHome(L"ffmpeg");
    if (!exe.empty()) return exe;
    return searchPath(L"ffmpeg");
}

std::wstring cacheDirectory() {
    std::wstring base = environmentVariable(L"XDG_CACHE_HOME");
    if (base.empty()) {
        std::wstring home = environmentVariable(L"HOME");
        if (!home.empty()) base = joinPath(home, L".cache");
    }
    if (base.empty()) base = tempDirectory();
    std::wstring dir = joinPath(base, L"MiniTune");
    if (!makeDirectories(dir)) return std::wstring();
    return dir;
}

std::string readFileTail(const std::wstring& path) {
    FILE* f = wfopenW(path, L"rb");
    if (!f) return std::string();
    if (std::fseek(f, 0, SEEK_END) != 0) {
        std::fclose(f);
        return std::string();
    }
    long size = std::ftell(f);
    if (size < 0) size = 0;
    long start = size > static_cast<long>(kTailBytes) ? size - static_cast<long>(kTailBytes) : 0;
    if (std::fseek(f, start, SEEK_SET) != 0) {
        std::fclose(f);
        return std::string();
    }

    std::string data;
    char chunk[1024];
    size_t n = 0;
    while ((n = std::fread(chunk, 1, sizeof(chunk), f)) > 0) data.append(chunk, n);
    std::fclose(f);

    if (start > 0) {
        size_t nl = data.find('\n');
        if (nl != std::string::npos) data.erase(0, nl + 1);
    }
    return data;
}

std::wstring lastLine(const std::wstring& path) {
    std::wstring text = utf8ToWide(readFileTail(path));
    while (!text.empty()) {
        wchar_t c = text[text.size() - 1];
        if (c == L'\r' || c == L'\n' || c == L' ' || c == L'\t')
            text.erase(text.size() - 1);
        else
            break;
    }
    size_t nl = text.find_last_of(L"\r\n");
    if (nl != std::wstring::npos) text = text.substr(nl + 1);
    return trimW(text);
}

void readFileLines(const std::wstring& path, std::vector<std::wstring>& out) {
    out.clear();
    FILE* f = wfopenW(path, L"rb");
    if (!f) return;

    std::string data;
    char chunk[4096];
    size_t n = 0;
    while ((n = std::fread(chunk, 1, sizeof(chunk), f)) > 0) data.append(chunk, n);
    std::fclose(f);

    std::wstring text = utf8ToWide(data);
    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find(L'\n', start);
        std::wstring line =
            text.substr(start, nl == std::wstring::npos ? std::wstring::npos : nl - start);
        line = trimW(line);
        if (!line.empty()) out.push_back(line);
        if (nl == std::wstring::npos) break;
        start = nl + 1;
    }
}

std::wstring friendlyError(const std::wstring& raw) {
    if (raw.empty()) return L"yt-dlp failed";
    if (containsNoCase(raw, L"ffmpeg"))
        return L"ffmpeg not found - install it to convert audio to MP3";
    if (containsNoCase(raw, L"no space left")) return L"not enough disk space";
    if (containsNoCase(raw, L"HTTP Error 403"))
        return L"YouTube blocked the request (HTTP 403)";
    if (raw.size() > 7 && raw.compare(0, 7, L"ERROR: ") == 0) return trimW(raw.substr(7));
    return raw;
}

// Spawns argv[0] with stdin from /dev/null and stdout/stderr appended to the
// given log files. Returns 0 on success or a spawn error code.
int spawnLogged(const std::vector<std::string>& args, const std::wstring& outLog,
                const std::wstring& errLog, long* pidOut) {
    if (args.empty()) return EINVAL;

    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (size_t i = 0; i < args.size(); ++i) argv.push_back(const_cast<char*>(args[i].c_str()));
    argv.push_back(NULL);

    std::string outLog8 = wideToUtf8(outLog);
    std::string errLog8 = wideToUtf8(errLog);

    posix_spawn_file_actions_t actions;
    int rc = ::posix_spawn_file_actions_init(&actions);
    if (rc != 0) return rc;
    ::posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    ::posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, outLog8.c_str(),
                                       O_WRONLY | O_CREAT | O_TRUNC, 0644);
    ::posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, errLog8.c_str(),
                                       O_WRONLY | O_CREAT | O_TRUNC, 0644);

    pid_t pid = 0;
    rc = ::posix_spawn(&pid, argv[0], &actions, NULL, &argv[0], environ);
    ::posix_spawn_file_actions_destroy(&actions);
    if (rc != 0) return rc;

    if (pidOut) *pidOut = static_cast<long>(pid);
    return 0;
}

}  // namespace

YouTubeDownload::YouTubeDownload()
    : phase_(kDownloadIdle),
      playlist_(false),
      spotify_(false),
      aux_(kAuxNone),
      retried_(false),
      process_(0) {}

YouTubeDownload::~YouTubeDownload() { stop(); }

std::wstring YouTubeDownload::findTool() {
    std::wstring env = environmentVariable(L"MINITUNE_YTDLP");
    if (!env.empty() && isRegularFile(env)) return env;

    const wchar_t* names[3] = {L"yt-dlp", L"yt-dlp_x86", L"yt-dlp_linux"};
    for (int i = 0; i < 3; ++i) {
        std::wstring exe = findNearPlayer(names[i]);
        if (!exe.empty()) return exe;
    }

    // A copy fetched by launchBootstrap() lives in the MiniTune cache and is
    // preferable to an older distro package on PATH.
    std::wstring managed = joinPath(cacheDirectory(), L"yt-dlp");
    if (isRegularFile(managed)) return managed;

    for (int i = 0; i < 3; ++i) {
        std::wstring exe = findToolInHome(names[i]);
        if (!exe.empty()) return exe;
    }
    for (int i = 0; i < 3; ++i) {
        std::wstring exe = searchPath(names[i]);
        if (!exe.empty()) return exe;
    }
    return std::wstring();
}

std::wstring YouTubeDownload::findSpotdl() {
    std::wstring env = environmentVariable(L"MINITUNE_SPOTDL");
    if (!env.empty() && isRegularFile(env)) return env;

    std::wstring exe = findNearPlayer(L"spotdl");
    if (!exe.empty()) return exe;

    std::wstring managed = joinPath(cacheDirectory(), L"spotdl");
    if (isRegularFile(managed)) return managed;

    exe = findToolInHome(L"spotdl");
    if (!exe.empty()) return exe;
    return searchPath(L"spotdl");
}

bool YouTubeDownload::start(const std::wstring& url, const std::wstring& outputDir,
                            bool playlist, bool spotify) {
    reset();

    url_ = url;
    outputDir_ = outputDir;
    spotify_ = spotify;
    playlist_ = playlist || spotify;
    retried_ = false;

    if (spotify_) {
        if (spotdl_.empty()) spotdl_ = findSpotdl();
        if (!spotdl_.empty() && !isRegularFile(spotdl_)) {
            std::wstring found = searchPath(spotdl_.c_str());
            if (!found.empty()) spotdl_ = found;
        }
        if (spotdl_.empty() || !isRegularFile(spotdl_)) {
            phase_ = kDownloadFailed;
            error_ = L"spotdl not found - install it or use --spotdl PATH";
            return false;
        }
        spotdl_ = absolutePath(spotdl_);
    } else {
        if (tool_.empty()) tool_ = findTool();
        if (!tool_.empty() && !isRegularFile(tool_)) {
            std::wstring found = searchPath(tool_.c_str());
            if (!found.empty()) tool_ = found;
        }
        if (tool_.empty() || !isRegularFile(tool_)) {
            phase_ = kDownloadFailed;
            error_ = L"yt-dlp not found - install it or use --yt-dlp PATH";
            return false;
        }
        tool_ = absolutePath(tool_);
    }

    if (!isDirectoryPath(outputDir_)) {
        makeDirectories(outputDir_);
        if (!isDirectoryPath(outputDir_)) {
            phase_ = kDownloadFailed;
            error_ = L"download folder not found: " + outputDir_;
            return false;
        }
    }

    cacheDir_ = cacheDirectory();
    if (cacheDir_.empty()) {
        phase_ = kDownloadFailed;
        error_ = L"cannot create the download cache folder";
        return false;
    }

    std::wstring suffix = L"-" + intToW(processId());
    resultFile_ = joinPath(cacheDir_, L"result" + suffix + L".txt");
    m3uFile_ = joinPath(cacheDir_, L"spotify" + suffix + L".m3u8");
    outLog_ = joinPath(cacheDir_, L"last-download.out");
    errLog_ = joinPath(cacheDir_, L"last-download.err");

    return launchDownload();
}

bool YouTubeDownload::launchDownload() {
    if (spotify_) return launchSpotify();

    removeFile(resultFile_);
    removeFile(outLog_);
    removeFile(errLog_);

    std::wstring outputTemplate;
    if (playlist_) {
        outputTemplate = joinPath(outputDir_, L"%(playlist_title)s");
        outputTemplate += pathSeparator();
        outputTemplate += L"%(playlist_index)02d - %(title)s [%(id)s].%(ext)s";
    } else {
        outputTemplate = joinPath(outputDir_, L"%(title)s [%(id)s].%(ext)s");
    }
    std::wstring ffmpeg = findFfmpeg();

    std::vector<std::string> args;
    args.push_back(wideToUtf8(tool_));
    if (playlist_) {
        args.push_back("--yes-playlist");
        args.push_back("--ignore-errors");
    } else {
        args.push_back("--no-playlist");
    }
    args.push_back("--no-warnings");
    args.push_back("--newline");
    args.push_back("--extract-audio");
    args.push_back("--audio-format");
    args.push_back("mp3");
    args.push_back("--audio-quality");
    args.push_back("0");
    args.push_back("--embed-metadata");
    args.push_back("--trim-filenames");
    args.push_back("120");
    args.push_back("--force-overwrites");
    args.push_back("--print-to-file");
    args.push_back("after_move:filepath");
    args.push_back(wideToUtf8(resultFile_));
    args.push_back("--output");
    args.push_back(wideToUtf8(outputTemplate));
    if (!ffmpeg.empty()) {
        args.push_back("--ffmpeg-location");
        args.push_back(wideToUtf8(ffmpeg));
    }
    args.push_back("--");
    args.push_back(wideToUtf8(url_));

    long pid = 0;
    int rc = spawnLogged(args, outLog_, errLog_, &pid);
    if (rc != 0) {
        phase_ = kDownloadFailed;
        error_ = L"could not start yt-dlp: " + utf8ToWide(std::string(std::strerror(rc)));
        return false;
    }

    process_ = pid;
    phase_ = kDownloadRunning;
    started_ = Clock::now();
    result_.clear();
    error_.clear();
    return true;
}

bool YouTubeDownload::launchSpotify() {
    removeFile(m3uFile_);
    removeFile(outLog_);
    removeFile(errLog_);

    std::wstring outputTemplate =
        joinPath(outputDir_, spotifyFolderPrefix() + L"{list-name}");
    outputTemplate += pathSeparator();
    outputTemplate += L"{list-position} - {artists} - {title}.{output-ext}";

    std::vector<std::string> args;
    args.push_back(wideToUtf8(spotdl_));
    args.push_back("download");
    args.push_back("--format");
    args.push_back("mp3");
    args.push_back("--output");
    args.push_back(wideToUtf8(outputTemplate));
    args.push_back("--m3u");
    args.push_back(wideToUtf8(m3uFile_));
    args.push_back("--");
    args.push_back(wideToUtf8(url_));

    long pid = 0;
    int rc = spawnLogged(args, outLog_, errLog_, &pid);
    if (rc != 0) {
        phase_ = kDownloadFailed;
        error_ = L"could not start spotdl: " + utf8ToWide(std::string(std::strerror(rc)));
        return false;
    }

    process_ = pid;
    phase_ = kDownloadRunning;
    started_ = Clock::now();
    result_.clear();
    results_.clear();
    error_.clear();
    return true;
}

// Asks yt-dlp to update itself. Official binaries support this; package-manager
// installs usually refuse, in which case launchBootstrap() fetches a fresh
// standalone build instead.
bool YouTubeDownload::launchUpdate() {
    std::vector<std::string> args;
    args.push_back(wideToUtf8(tool_));
    args.push_back("-U");

    long pid = 0;
    if (spawnLogged(args, outLog_, errLog_, &pid) != 0) return false;

    process_ = pid;
    aux_ = kAuxUpdate;
    phase_ = kDownloadRunning;
    return true;
}

bool YouTubeDownload::launchBootstrap() {
    std::wstring downloader = searchPath(L"curl");
    bool useCurl = !downloader.empty();
    if (!useCurl) downloader = searchPath(L"wget");
    if (downloader.empty()) return false;

    bootstrapTool_ = joinPath(cacheDir_, L"yt-dlp");
    removeFile(bootstrapTool_);

    const char* url = "https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp";
    std::vector<std::string> args;
    args.push_back(wideToUtf8(downloader));
    if (useCurl) {
        args.push_back("-fL");
        args.push_back("--retry");
        args.push_back("2");
        args.push_back("-o");
        args.push_back(wideToUtf8(bootstrapTool_));
    } else {
        args.push_back("-q");
        args.push_back("-O");
        args.push_back(wideToUtf8(bootstrapTool_));
    }
    args.push_back(url);

    long pid = 0;
    if (spawnLogged(args, outLog_, errLog_, &pid) != 0) return false;

    process_ = pid;
    aux_ = kAuxBootstrap;
    phase_ = kDownloadRunning;
    return true;
}

void YouTubeDownload::failAfterRecovery() {
    phase_ = kDownloadFailed;
    std::wstring base = friendlyError(detail_);
    if (base.empty()) base = L"YouTube blocked the request";
    if (!containsNoCase(base, L"update yt-dlp"))
        base += L" - update yt-dlp and try again";
    error_ = base;
}

void YouTubeDownload::stop() {
    if (process_ > 0) {
        ::kill(static_cast<pid_t>(process_), SIGTERM);
        bool reaped = false;
        for (int i = 0; i < 200; ++i) {
            int status = 0;
            pid_t r = ::waitpid(static_cast<pid_t>(process_), &status, WNOHANG);
            if (r == static_cast<pid_t>(process_) || (r < 0 && errno == ECHILD)) {
                reaped = true;
                break;
            }
            sleepMs(10);
        }
        if (!reaped) {
            ::kill(static_cast<pid_t>(process_), SIGKILL);
            int status = 0;
            ::waitpid(static_cast<pid_t>(process_), &status, 0);
        }
        process_ = 0;
    }
    if (!resultFile_.empty()) {
        removeFile(resultFile_);
        resultFile_.clear();
    }
    if (!m3uFile_.empty()) {
        removeFile(m3uFile_);
        m3uFile_.clear();
    }
    if (phase_ == kDownloadRunning) phase_ = kDownloadIdle;
}

void YouTubeDownload::poll() {
    if (phase_ != kDownloadRunning || process_ <= 0) return;

    int status = 0;
    pid_t r = ::waitpid(static_cast<pid_t>(process_), &status, WNOHANG);
    if (r == 0) return;
    if (r < 0 && errno != ECHILD) return;

    process_ = 0;
    bool exitedOk = (r > 0) && WIFEXITED(status) && WEXITSTATUS(status) == 0;

    if (aux_ == kAuxUpdate) {
        aux_ = kAuxNone;
        if (exitedOk && launchDownload()) return;
        if (launchBootstrap()) return;
        failAfterRecovery();
        return;
    }

    if (aux_ == kAuxBootstrap) {
        aux_ = kAuxNone;
        if (exitedOk) {
            ::chmod(wideToUtf8(bootstrapTool_).c_str(), 0755);
            if (isRegularFile(bootstrapTool_)) {
                tool_ = bootstrapTool_;
                if (launchDownload()) return;
            }
        }
        failAfterRecovery();
        return;
    }

    if (spotify_) {
        std::vector<std::wstring> lines;
        readFileLines(m3uFile_, lines);
        std::wstring m3uDir = directoryOf(m3uFile_);
        removeFile(m3uFile_);

        std::vector<std::wstring> good;
        for (size_t i = 0; i < lines.size(); ++i) {
            std::wstring line = lines[i];
            if (line.empty() || line[0] == L'#') continue;
            std::wstring path = line;
            if (!pathExists(path)) path = joinPath(outputDir_, line);
            if (!pathExists(path)) path = joinPath(m3uDir, line);
            if (pathExists(path)) good.push_back(path);
        }

        if (!good.empty()) {
            results_ = good;
            result_ = good.back();
            error_.clear();
            phase_ = kDownloadDone;
            return;
        }

        if (exitedOk) {
            phase_ = kDownloadFailed;
            error_ = L"spotdl did not report any downloaded tracks";
            return;
        }

        std::wstring detail = lastLine(errLog_);
        if (detail.empty()) detail = lastLine(outLog_);
        if (detail.empty() && r > 0 && WIFEXITED(status))
            detail = L"spotdl exited with code " + intToW(WEXITSTATUS(status));
        phase_ = kDownloadFailed;
        error_ = friendlyError(detail);
        return;
    }

    std::vector<std::wstring> paths;
    readFileLines(resultFile_, paths);
    removeFile(resultFile_);

    std::vector<std::wstring> good;
    for (size_t i = 0; i < paths.size(); ++i)
        if (pathExists(paths[i])) good.push_back(paths[i]);

    if (!good.empty() && (exitedOk || playlist_)) {
        results_ = good;
        result_ = good.back();
        error_.clear();
        phase_ = kDownloadDone;
        return;
    }

    if (exitedOk) {
        phase_ = kDownloadFailed;
        error_ = paths.empty() ? L"yt-dlp did not report an output file"
                               : L"downloaded file is missing: " + paths.back();
        return;
    }

    std::wstring detail = lastLine(errLog_);
    if (detail.empty()) detail = lastLine(outLog_);

    if (!retried_ && needsToolUpdate(detail)) {
        retried_ = true;
        detail_ = detail;
        if (launchUpdate()) return;
        if (launchBootstrap()) return;
    }

    phase_ = kDownloadFailed;
    if (detail.empty()) {
        if (r > 0 && WIFSIGNALED(status))
            detail = L"yt-dlp was terminated";
        else if (r > 0 && WIFEXITED(status))
            detail = L"yt-dlp exited with code " + intToW(WEXITSTATUS(status));
    }
    error_ = friendlyError(detail);
}

void YouTubeDownload::reset() {
    stop();
    phase_ = kDownloadIdle;
    aux_ = kAuxNone;
    retried_ = false;
    result_.clear();
    results_.clear();
    error_.clear();
    playlist_ = false;
    spotify_ = false;
}

double YouTubeDownload::elapsed() const {
    if (phase_ != kDownloadRunning) return 0.0;
    return std::chrono::duration<double>(Clock::now() - started_).count();
}

}  // namespace mt

#endif  // _WIN32
