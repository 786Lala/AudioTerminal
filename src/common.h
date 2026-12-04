// common.h - shared types, palette, small string/time helpers.
#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#ifndef MAX_PATH
#define MAX_PATH 4096
#endif
#include <mutex>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>

namespace mt {

using Clock = std::chrono::steady_clock;

#ifndef _WIN32
// The player uses the Win32 names for navigation keys on every platform.
enum {
    VK_BACK = 0x08,
    VK_TAB = 0x09,
    VK_RETURN = 0x0D,
    VK_ESCAPE = 0x1B,
    VK_SPACE = 0x20,
    VK_PRIOR = 0x21,
    VK_NEXT = 0x22,
    VK_END = 0x23,
    VK_HOME = 0x24,
    VK_LEFT = 0x25,
    VK_UP = 0x26,
    VK_RIGHT = 0x27,
    VK_DOWN = 0x28,
    VK_DELETE = 0x2E,
    VK_F1 = 0x70,
    VK_F2 = 0x71,
    VK_F3 = 0x72,
    VK_F4 = 0x73,
    VK_F5 = 0x74,
    VK_MEDIA_NEXT_TRACK = 0xB0,
    VK_MEDIA_PREV_TRACK = 0xB1,
    VK_MEDIA_PLAY_PAUSE = 0xB3
};
#endif

// ---- small cross-platform runtime -----------------------------------------

FILE* wfopenW(const std::wstring& path, const wchar_t* mode);
std::wstring utf8ToWide(const std::string& s);
std::string wideToUtf8(const std::wstring& s);

std::wstring executablePath();
std::wstring currentDirectory();
std::wstring environmentVariable(const wchar_t* name);
std::wstring tempDirectory();
std::wstring absolutePath(const std::wstring& path);
bool makeDirectory(const std::wstring& path);
bool makeDirectories(const std::wstring& path);
bool removeFile(const std::wstring& path);
bool renamePath(const std::wstring& from, const std::wstring& to);
bool isRegularFile(const std::wstring& path);
bool isDirectoryPath(const std::wstring& path);
void sleepMs(int ms);
unsigned int tickCount();
void localClock(int* hour, int* minute);
long processId();
bool pathEquals(const std::wstring& a, const std::wstring& b);

inline wchar_t pathSeparator() {
#ifdef _WIN32
    return L'\\';
#else
    return L'/';
#endif
}

inline std::wstring joinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    wchar_t last = a[a.size() - 1];
    if (last == L'\\' || last == L'/') return a + b;
    return a + pathSeparator() + b;
}

constexpr uint32_t rgb(uint32_t r, uint32_t g, uint32_t b) {
    return ((r & 0xFF) << 16) | ((g & 0xFF) << 8) | (b & 0xFF);
}

inline uint32_t lerpColor(uint32_t a, uint32_t b, double t) {
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    int ar = (a >> 16) & 0xFF, ag = (a >> 8) & 0xFF, ab = a & 0xFF;
    int br = (b >> 16) & 0xFF, bg = (b >> 8) & 0xFF, bb = b & 0xFF;
    return rgb(static_cast<uint32_t>(ar + (br - ar) * t),
               static_cast<uint32_t>(ag + (bg - ag) * t),
               static_cast<uint32_t>(ab + (bb - ab) * t));
}

namespace theme {
constexpr uint32_t bg       = rgb(0x0a, 0x0d, 0x12);
constexpr uint32_t panel    = rgb(0x0e, 0x13, 0x1a);
constexpr uint32_t panelAlt = rgb(0x12, 0x18, 0x21);
constexpr uint32_t border   = rgb(0x22, 0x2d, 0x3a);
constexpr uint32_t borderHi = rgb(0x35, 0x47, 0x5c);
constexpr uint32_t text     = rgb(0xd5, 0xde, 0xea);
constexpr uint32_t textDim  = rgb(0x88, 0x98, 0xac);
constexpr uint32_t textFaint= rgb(0x51, 0x61, 0x74);
constexpr uint32_t accent   = rgb(0x5e, 0xe6, 0xc8);
constexpr uint32_t accent2  = rgb(0xf2, 0xb0, 0x55);
constexpr uint32_t accent3  = rgb(0x7f, 0x9d, 0xf8);
constexpr uint32_t selBg    = rgb(0x12, 0x22, 0x2a);
constexpr uint32_t barBg    = rgb(0x1a, 0x24, 0x30);
constexpr uint32_t danger   = rgb(0xf8, 0x71, 0x71);
}  // namespace theme

// Box-drawing / symbol glyphs as escapes so the source stays pure ASCII.
namespace glyph {
constexpr wchar_t H      = L'\u2500';  // horizontal
constexpr wchar_t V      = L'\u2502';  // vertical
constexpr wchar_t TL     = L'\u250C';
constexpr wchar_t TR     = L'\u2510';
constexpr wchar_t BL     = L'\u2514';
constexpr wchar_t BR     = L'\u2518';
constexpr wchar_t LTE    = L'\u251C';  // tee pointing right
constexpr wchar_t RTE    = L'\u2524';  // tee pointing left
constexpr wchar_t BLOCK  = L'\u2588';  // full block
constexpr wchar_t SHADE  = L'\u2591';  // light shade
constexpr wchar_t MEDSH  = L'\u2592';
constexpr wchar_t ELL    = L'\u2026';  // ellipsis
constexpr wchar_t PLAY   = L'\u25B6';  // play triangle
constexpr wchar_t STOP   = L'\u25A0';  // filled square
constexpr wchar_t PAUSE  = L'\u2016';  // double vertical line
constexpr wchar_t NOTE   = L'\u266A';  // eighth note
constexpr wchar_t DOT    = L'\u00B7';  // middle dot
constexpr wchar_t ARROW_U= L'\u2191';
constexpr wchar_t ARROW_D= L'\u2193';
constexpr wchar_t ARROW_L= L'\u2190';
constexpr wchar_t ARROW_R= L'\u2192';
constexpr wchar_t SEL    = L'\u258F';  // left one-eighth block (selection rail)
constexpr wchar_t CURSOR = L'\u2588';
constexpr wchar_t THUMB  = L'\u2588';
constexpr wchar_t BARS[8] = {L'\u2581', L'\u2582', L'\u2583', L'\u2584',
                             L'\u2585', L'\u2586', L'\u2587', L'\u2588'};
}  // namespace glyph

struct Style {
    uint32_t fg;
    uint32_t bg;
    bool bold;

    Style() : fg(theme::text), bg(theme::panel), bold(false) {}
    Style(uint32_t f, uint32_t b, bool bd = false) : fg(f), bg(b), bold(bd) {}
};

// This MinGW build has no pthreads, so std::mutex is unavailable. A CRITICAL_SECTION
// is lighter anyway and is what we need for the audio thread hand-off.
class Mutex {
public:
#ifdef _WIN32
    Mutex() { ::InitializeCriticalSection(&cs_); }
    ~Mutex() { ::DeleteCriticalSection(&cs_); }
    void lock() { ::EnterCriticalSection(&cs_); }
    void unlock() { ::LeaveCriticalSection(&cs_); }
    bool tryLock() { return ::TryEnterCriticalSection(&cs_) != 0; }
#else
    Mutex() {}
    ~Mutex() {}
    void lock() { m_.lock(); }
    void unlock() { m_.unlock(); }
    bool tryLock() { return m_.try_lock(); }
#endif

private:
#ifdef _WIN32
    CRITICAL_SECTION cs_;
#else
    std::mutex m_;
#endif
    Mutex(const Mutex&);
    Mutex& operator=(const Mutex&);
};

class LockGuard {
public:
    explicit LockGuard(Mutex& m) : m_(m) { m_.lock(); }
    ~LockGuard() { m_.unlock(); }

private:
    Mutex& m_;
    LockGuard(const LockGuard&);
    LockGuard& operator=(const LockGuard&);
};

class TryLockGuard {
public:
    explicit TryLockGuard(Mutex& m) : m_(m), locked_(m.tryLock()) {}
    ~TryLockGuard() {
        if (locked_) m_.unlock();
    }
    bool ownsLock() const { return locked_; }

private:
    Mutex& m_;
    bool locked_;
    TryLockGuard(const TryLockGuard&);
    TryLockGuard& operator=(const TryLockGuard&);
};

inline Style styleFg(uint32_t fg) { return Style(fg, theme::panel, false); }
inline Style styleBg(uint32_t bg) { return Style(theme::text, bg, false); }

inline int clampi(int v, int lo, int hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline double clampd(double v, double lo, double hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline std::wstring trimW(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n'))
        ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' ||
                     s[b - 1] == L'\n'))
        --b;
    return s.substr(a, b - a);
}

inline std::wstring toLowerW(std::wstring s) {
    for (size_t i = 0; i < s.size(); ++i)
        s[i] = static_cast<wchar_t>(towlower(static_cast<wint_t>(s[i])));
    return s;
}

// Key used to match a track across scans/sessions. Windows paths are
// case-insensitive, so they are folded; POSIX paths are compared exactly.
inline std::wstring pathKey(const std::wstring& path) {
#ifdef _WIN32
    return toLowerW(path);
#else
    return path;
#endif
}

// True when `path` is `dir` itself or lives anywhere below it.
inline bool pathIsInside(const std::wstring& path, const std::wstring& dir) {
    if (dir.empty()) return true;
    std::wstring base = dir;
    while (base.size() > 1 &&
           (base[base.size() - 1] == L'\\' || base[base.size() - 1] == L'/'))
        base.erase(base.size() - 1);
    if (base == L"/") return !path.empty() && path[0] == L'/';
    if (path.size() < base.size()) return false;
    if (pathKey(path.substr(0, base.size())) != pathKey(base)) return false;
    if (path.size() == base.size()) return true;
    wchar_t c = path[base.size()];
    return c == L'\\' || c == L'/';
}

// Case-insensitive substring match.
inline bool containsNoCase(const std::wstring& hay, const std::wstring& needle) {
    if (needle.empty()) return true;
    std::wstring h = toLowerW(hay);
    std::wstring n = toLowerW(needle);
    return h.find(n) != std::wstring::npos;
}

inline bool endsWithNoCase(const std::wstring& s, const std::wstring& suffix) {
    if (suffix.size() > s.size()) return false;
    return toLowerW(s.substr(s.size() - suffix.size())) == toLowerW(suffix);
}

inline std::wstring intToW(long long v) {
    if (v == 0) return L"0";
    bool neg = v < 0;
    unsigned long long u =
        neg ? static_cast<unsigned long long>(-(v + 1)) + 1ULL : static_cast<unsigned long long>(v);
    wchar_t buf[24];
    int i = 24;
    while (u > 0) {
        buf[--i] = static_cast<wchar_t>(L'0' + (u % 10ULL));
        u /= 10ULL;
    }
    std::wstring s(buf + i, static_cast<size_t>(24 - i));
    if (neg) s = L"-" + s;
    return s;
}

inline std::wstring pad2(long long v) {
    std::wstring s = intToW(v);
    while (s.size() < 2) s = L"0" + s;
    return s;
}

inline std::wstring padLeft(const std::wstring& s, int width, wchar_t pad = L' ') {
    if (static_cast<int>(s.size()) >= width) return s;
    return std::wstring(static_cast<size_t>(width) - s.size(), pad) + s;
}

inline std::wstring padRight(const std::wstring& s, int width, wchar_t pad = L' ') {
    if (static_cast<int>(s.size()) >= width) return s;
    return s + std::wstring(static_cast<size_t>(width) - s.size(), pad);
}

// Truncate to maxCols display cells, adding an ellipsis when cut.
inline std::wstring elide(const std::wstring& s, int maxCols) {
    if (maxCols <= 0) return std::wstring();
    if (static_cast<int>(s.size()) <= maxCols) return s;
    if (maxCols == 1) return std::wstring(1, glyph::ELL);
    return s.substr(0, static_cast<size_t>(maxCols - 1)) + glyph::ELL;
}

inline std::wstring formatTime(double seconds) {
    if (!(seconds > 0.0) || seconds > 359999.0) seconds = 0.0;
    long long total = static_cast<long long>(seconds + 0.5);
    long long h = total / 3600;
    long long m = (total % 3600) / 60;
    long long s = total % 60;
    if (h > 0) return intToW(h) + L":" + pad2(m) + L":" + pad2(s);
    return pad2(m) + L":" + pad2(s);
}

// Compact m:ss / mm:ss used in the track list (always fits a 5-cell column).
inline std::wstring formatTimeList(double seconds) {
    if (!(seconds > 0.0) || seconds > 359999.0) seconds = 0.0;
    long long total = static_cast<long long>(seconds + 0.5);
    long long m = total / 60;
    long long s = total % 60;
    std::wstring ms = intToW(m);
    while (ms.size() < 2) ms = L"0" + ms;
    return ms + L":" + pad2(s);
}

// Folder prefix used for Spotify downloads. Kept in one place so the
// downloader and the playlist scanner agree.
inline std::wstring spotifyFolderPrefix() { return L"Spotify - "; }

// Clock-style countdown without the track-length safety cap, for session
// timers and cooldowns. Always h:mm:ss once it reaches an hour.
inline std::wstring formatCountdown(double seconds) {
    if (!(seconds > 0.0)) seconds = 0.0;
    long long total = static_cast<long long>(seconds + 0.5);
    long long h = total / 3600;
    long long m = (total % 3600) / 60;
    long long s = total % 60;
    if (h > 0) return intToW(h) + L":" + pad2(m) + L":" + pad2(s);
    return pad2(m) + L":" + pad2(s);
}

// Compact total listening time for the track list. Under an hour it is
// mm:ss (matching the duration column); longer spans use "1h05".
inline std::wstring formatListened(double seconds) {
    if (!(seconds >= 1.0)) return L"--:--";
    long long total = static_cast<long long>(seconds + 0.5);
    long long h = total / 3600;
    long long m = (total % 3600) / 60;
    long long s = total % 60;
    if (h >= 100) return L"99h+";
    if (h > 0) return intToW(h) + L"h" + pad2(m);
    return pad2(m) + L":" + pad2(s);
}

// Natural, case-insensitive filename comparison ("track 2" < "track 10").
inline bool naturalLess(const std::wstring& a, const std::wstring& b) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        wchar_t ca = a[i], cb = b[j];
        bool da = ca >= L'0' && ca <= L'9';
        bool db = cb >= L'0' && cb <= L'9';
        if (da && db) {
            size_t i2 = i, j2 = j;
            while (i2 < a.size() && a[i2] == L'0') ++i2;
            while (j2 < b.size() && b[j2] == L'0') ++j2;
            size_t ia = i2, jb = j2;
            while (i2 < a.size() && a[i2] >= L'0' && a[i2] <= L'9') ++i2;
            while (j2 < b.size() && b[j2] >= L'0' && b[j2] <= L'9') ++j2;
            size_t la = i2 - ia, lb = j2 - jb;
            if (la != lb) return la < lb;
            std::wstring na = a.substr(ia, la), nb = b.substr(jb, lb);
            if (na != nb) return na < nb;
            i = i2;
            j = j2;
            continue;
        }
        wchar_t la = static_cast<wchar_t>(towlower(static_cast<wint_t>(ca)));
        wchar_t lb = static_cast<wchar_t>(towlower(static_cast<wint_t>(cb)));
        if (la != lb) return la < lb;
        ++i;
        ++j;
    }
    return (a.size() - i) < (b.size() - j);
}

}  // namespace mt


