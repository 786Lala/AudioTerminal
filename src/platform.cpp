// platform.cpp - the thin OS layer: paths, UTF-8, files, clocks, sleep.
#include "common.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
// MinGW.org hides the wide fopen in C++ mode; msvcrt exports it under this name.
extern "C" FILE* __cdecl _wfopen(const wchar_t* filename, const wchar_t* mode);
#else
#include <ctime>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
extern char** environ;
#endif

namespace mt {

#ifdef _WIN32

FILE* wfopenW(const std::wstring& path, const wchar_t* mode) {
    return ::_wfopen(path.c_str(), mode);
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), NULL, 0);
    if (n <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

std::string wideToUtf8(const std::wstring& s) {
    if (s.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), NULL, 0,
                                NULL, NULL);
    if (n <= 0) return std::string();
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n, NULL,
                        NULL);
    return out;
}

std::wstring executablePath() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = ::GetModuleFileNameW(NULL, buf, MAX_PATH * 2);
    if (n == 0 || n >= MAX_PATH * 2) return std::wstring();
    return std::wstring(buf, n);
}

std::wstring currentDirectory() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = ::GetCurrentDirectoryW(MAX_PATH * 2, buf);
    if (n == 0 || n >= MAX_PATH * 2) return std::wstring();
    return std::wstring(buf, n);
}

std::wstring environmentVariable(const wchar_t* name) {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = ::GetEnvironmentVariableW(name, buf, MAX_PATH * 2);
    if (n == 0 || n >= MAX_PATH * 2) return std::wstring();
    return std::wstring(buf, n);
}

std::wstring tempDirectory() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = ::GetTempPathW(MAX_PATH * 2, buf);
    if (n == 0 || n >= MAX_PATH * 2) return L".";
    return std::wstring(buf, n);
}

std::wstring absolutePath(const std::wstring& path) {
    if (path.empty()) return currentDirectory();
    wchar_t buf[MAX_PATH * 2];
    DWORD n = ::GetFullPathNameW(path.c_str(), MAX_PATH * 2, buf, NULL);
    if (n == 0 || n >= MAX_PATH * 2) return path;
    return std::wstring(buf, n);
}

bool makeDirectory(const std::wstring& path) {
    if (path.empty()) return false;
    if (::CreateDirectoryW(path.c_str(), NULL)) return true;
    return ::GetLastError() == ERROR_ALREADY_EXISTS && isDirectoryPath(path);
}

bool makeDirectories(const std::wstring& path) {
    if (path.empty()) return false;
    if (isDirectoryPath(path)) return true;

    std::wstring prefix;
    size_t start = 0;
    if (path.size() >= 2 && path[1] == L':') {
        prefix = path.substr(0, 2);
        start = 2;
    } else if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') {
        // UNC paths: keep \\server\share as the fixed prefix.
        size_t server = path.find(L'\\', 2);
        if (server == std::wstring::npos) return false;
        size_t share = path.find(L'\\', server + 1);
        if (share == std::wstring::npos) return makeDirectory(path);
        prefix = path.substr(0, share);
        start = share;
    }

    for (size_t i = start; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == L'\\' || path[i] == L'/') {
            std::wstring part = path.substr(0, i);
            if (part.size() > prefix.size()) {
                if (!makeDirectory(part) && !isDirectoryPath(part)) return false;
            }
        }
    }
    return isDirectoryPath(path);
}

bool removeFile(const std::wstring& path) {
    return ::DeleteFileW(path.c_str()) != 0;
}

bool renamePath(const std::wstring& from, const std::wstring& to) {
    return ::MoveFileW(from.c_str(), to.c_str()) != 0;
}

bool isRegularFile(const std::wstring& path) {
    DWORD a = ::GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool isDirectoryPath(const std::wstring& path) {
    DWORD a = ::GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

void sleepMs(int ms) {
    if (ms > 0) ::Sleep(static_cast<DWORD>(ms));
}

unsigned int tickCount() {
    return static_cast<unsigned int>(::GetTickCount());
}

void localClock(int* hour, int* minute) {
    SYSTEMTIME st;
    ::GetLocalTime(&st);
    if (hour) *hour = st.wHour;
    if (minute) *minute = st.wMinute;
}

long processId() {
    return static_cast<long>(::GetCurrentProcessId());
}

bool pathEquals(const std::wstring& a, const std::wstring& b) {
    return toLowerW(a) == toLowerW(b);
}

#else  // POSIX

FILE* wfopenW(const std::wstring& path, const wchar_t* mode) {
    std::string p = wideToUtf8(path);
    std::string m;
    for (const wchar_t* c = mode; c && *c; ++c) m += static_cast<char>(*c);
    return std::fopen(p.c_str(), m.c_str());
}

std::wstring utf8ToWide(const std::string& s) {
    std::wstring out;
    out.reserve(s.size());
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        uint32_t cp = 0;
        int len = 0;
        if (c < 0x80) {
            cp = c;
            len = 1;
        } else if ((c & 0xE0) == 0xC0) {
            cp = c & 0x1F;
            len = 2;
        } else if ((c & 0xF0) == 0xE0) {
            cp = c & 0x0F;
            len = 3;
        } else if ((c & 0xF8) == 0xF0) {
            cp = c & 0x07;
            len = 4;
        } else {
            out.push_back(static_cast<wchar_t>(0xFFFD));
            ++i;
            continue;
        }

        if (i + static_cast<size_t>(len) > s.size()) {
            out.push_back(static_cast<wchar_t>(0xFFFD));
            break;
        }
        bool ok = true;
        for (int k = 1; k < len; ++k) {
            unsigned char cc = static_cast<unsigned char>(s[i + static_cast<size_t>(k)]);
            if ((cc & 0xC0) != 0x80) {
                ok = false;
                break;
            }
            cp = (cp << 6) | (cc & 0x3F);
        }
        if (!ok || (len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) ||
            (len == 4 && cp < 0x10000) || cp > 0x10FFFF ||
            (cp >= 0xD800 && cp <= 0xDFFF)) {
            out.push_back(static_cast<wchar_t>(0xFFFD));
            ++i;
            continue;
        }
        out.push_back(static_cast<wchar_t>(cp));
        i += static_cast<size_t>(len);
    }
    return out;
}

std::string wideToUtf8(const std::wstring& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        uint32_t cp = static_cast<uint32_t>(s[i]);
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out += "\xEF\xBF\xBD";
        }
    }
    return out;
}

std::wstring executablePath() {
    char buf[4096];
    ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n <= 0) return std::wstring();
    return utf8ToWide(std::string(buf, static_cast<size_t>(n)));
}

std::wstring currentDirectory() {
    size_t size = 256;
    for (;;) {
        std::vector<char> buf(size);
        if (::getcwd(&buf[0], size)) return utf8ToWide(std::string(&buf[0]));
        if (errno != ERANGE || size > 65536) return L".";
        size *= 2;
    }
}

std::wstring environmentVariable(const wchar_t* name) {
    std::string key = wideToUtf8(name);
    const char* value = std::getenv(key.c_str());
    if (!value) return std::wstring();
    return utf8ToWide(std::string(value));
}

std::wstring tempDirectory() {
    std::wstring t = environmentVariable(L"TMPDIR");
    if (!t.empty()) return t;
    return L"/tmp";
}

std::wstring absolutePath(const std::wstring& path) {
    if (path.empty()) return currentDirectory();

    std::wstring full = path;
    if (path[0] != L'/') full = joinPath(currentDirectory(), path);

    char* resolved = ::realpath(wideToUtf8(full).c_str(), NULL);
    if (resolved) {
        std::wstring out = utf8ToWide(std::string(resolved));
        std::free(resolved);
        return out;
    }
    return full;
}

bool makeDirectory(const std::wstring& path) {
    if (path.empty()) return false;
    if (::mkdir(wideToUtf8(path).c_str(), 0755) == 0) return true;
    return errno == EEXIST && isDirectoryPath(path);
}

bool makeDirectories(const std::wstring& path) {
    if (path.empty()) return false;
    if (isDirectoryPath(path)) return true;

    std::string p = wideToUtf8(path);
    if (p.empty()) return false;
    std::string current;
    size_t start = 0;
    if (p[0] == '/') {
        current = "/";
        start = 1;
    }
    while (start <= p.size()) {
        size_t slash = p.find('/', start);
        std::string part = p.substr(start, slash == std::string::npos ? std::string::npos
                                                                       : slash - start);
        if (!part.empty()) {
            if (current.empty())
                current = part;
            else if (current == "/")
                current += part;
            else
                current += "/" + part;
            if (::mkdir(current.c_str(), 0755) != 0 && errno != EEXIST) return false;
        }
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    return isDirectoryPath(path);
}

bool removeFile(const std::wstring& path) {
    return ::unlink(wideToUtf8(path).c_str()) == 0;
}

bool renamePath(const std::wstring& from, const std::wstring& to) {
    return ::rename(wideToUtf8(from).c_str(), wideToUtf8(to).c_str()) == 0;
}

bool isRegularFile(const std::wstring& path) {
    struct stat st;
    if (::stat(wideToUtf8(path).c_str(), &st) != 0) return false;
    return S_ISREG(st.st_mode);
}

bool isDirectoryPath(const std::wstring& path) {
    struct stat st;
    if (::stat(wideToUtf8(path).c_str(), &st) != 0) return false;
    return S_ISDIR(st.st_mode);
}

void sleepMs(int ms) {
    if (ms <= 0) return;
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = static_cast<long>(ms % 1000) * 1000000L;
    while (::nanosleep(&ts, &ts) != 0 && errno == EINTR) {
    }
}

unsigned int tickCount() {
    using namespace std::chrono;
    return static_cast<unsigned int>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void localClock(int* hour, int* minute) {
    std::time_t now = std::time(NULL);
    struct tm tmNow;
    if (!::localtime_r(&now, &tmNow)) {
        if (hour) *hour = 0;
        if (minute) *minute = 0;
        return;
    }
    if (hour) *hour = tmNow.tm_hour;
    if (minute) *minute = tmNow.tm_min;
}

long processId() {
    return static_cast<long>(::getpid());
}

bool pathEquals(const std::wstring& a, const std::wstring& b) {
    return a == b;
}

#endif

}  // namespace mt
