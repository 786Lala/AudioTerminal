#include "download.h"

#include <cstdio>
#include <vector>

#include "track.h"

#ifdef _WIN32

namespace mt {

namespace {

const size_t kTailBytes = 16384;

bool isFile(const std::wstring& path) {
    DWORD a = ::GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring moduleDirectory() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = ::GetModuleFileNameW(NULL, buf, MAX_PATH * 2);
    if (n == 0 || n >= MAX_PATH * 2) return std::wstring();
    return directoryOf(std::wstring(buf, n));
}

std::wstring environment(const wchar_t* name) {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = ::GetEnvironmentVariableW(name, buf, MAX_PATH * 2);
    if (n == 0 || n >= MAX_PATH * 2) return std::wstring();
    return std::wstring(buf, n);
}

std::wstring findNearPlayer(const wchar_t* exe) {
    std::wstring dir = moduleDirectory();
    if (dir.empty()) return std::wstring();

    std::wstring candidates[4] = {
        dir + L"\\" + exe, dir + L"\\tools\\" + exe, dir + L"\\bin\\" + exe,
        dir + L"\\vendor\\" + exe,
    };
    for (int i = 0; i < 4; ++i)
        if (isFile(candidates[i])) return candidates[i];
    return std::wstring();
}

std::wstring searchPath(const wchar_t* exe) {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = ::SearchPathW(NULL, exe, NULL, MAX_PATH * 2, buf, NULL);
    if (n == 0 || n >= MAX_PATH * 2) return std::wstring();
    return std::wstring(buf, n);
}

std::wstring findFfmpeg() {
    std::wstring exe = findNearPlayer(L"ffmpeg.exe");
    if (!exe.empty()) return exe;
    std::wstring data = environment(L"LOCALAPPDATA");
    if (!data.empty()) {
        std::wstring p = data + L"\\MiniTune\\bin\\ffmpeg.exe";
        if (isFile(p)) return p;
    }
    return searchPath(L"ffmpeg.exe");
}

// Everything after "MiniTune" lives under LOCALAPPDATA (or TEMP when that is
// unset), matching where the config file already goes.
std::wstring cacheDirectory() {
    std::wstring dir = environment(L"LOCALAPPDATA");
    if (dir.empty()) {
        wchar_t tmp[MAX_PATH * 2];
        DWORD n = ::GetTempPathW(MAX_PATH * 2, tmp);
        if (n > 0 && n < MAX_PATH * 2) dir.assign(tmp, n);
        if (!dir.empty() && dir[dir.size() - 1] == L'\\') dir.erase(dir.size() - 1);
    }
    if (dir.empty()) dir = L".";
    dir += L"\\MiniTune";
    ::CreateDirectoryW(dir.c_str(), NULL);
    dir += L"\\cache";
    ::CreateDirectoryW(dir.c_str(), NULL);
    if (!isDirectory(dir)) return std::wstring();
    return dir;
}

// Quotes an argument using the standard CommandLineToArgvW rules.
std::wstring quoteArg(const std::wstring& arg) {
    std::wstring out = L"\"";
    size_t backslashes = 0;
    for (size_t i = 0; i < arg.size(); ++i) {
        wchar_t c = arg[i];
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out += L'"';
            backslashes = 0;
        } else {
            if (backslashes) {
                out.append(backslashes, L'\\');
                backslashes = 0;
            }
            out += c;
        }
    }
    if (backslashes) out.append(backslashes * 2, L'\\');
    out += L'"';
    return out;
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

    // Drop a partial first line when we started in the middle of the log.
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

std::wstring friendlyError(const std::wstring& raw) {
    if (raw.empty()) return L"yt-dlp failed";
    if (containsNoCase(raw, L"ffmpeg"))
        return L"ffmpeg not found - install it to convert audio to MP3";
    if (containsNoCase(raw, L"no space left")) return L"not enough disk space";
    if (containsNoCase(raw, L"HTTP Error 403")) return L"YouTube denied the request (HTTP 403)";
    if (raw.size() > 7 && raw.compare(0, 7, L"ERROR: ") == 0) return trimW(raw.substr(7));
    return raw;
}

}  // namespace

YouTubeDownload::YouTubeDownload() : phase_(kDownloadIdle), process_(NULL) {}

YouTubeDownload::~YouTubeDownload() { stop(); }

std::wstring YouTubeDownload::findTool() {
    std::wstring env = environment(L"MINITUNE_YTDLP");
    if (!env.empty() && isFile(env)) return env;

    // 32-bit Windows needs the x86 build; both names are common.
    const wchar_t* names[2] = {L"yt-dlp.exe", L"yt-dlp_x86.exe"};
    for (int i = 0; i < 2; ++i) {
        std::wstring exe = findNearPlayer(names[i]);
        if (!exe.empty()) return exe;
    }

    std::wstring data = environment(L"LOCALAPPDATA");
    if (!data.empty()) {
        for (int i = 0; i < 2; ++i) {
            std::wstring p = data + L"\\MiniTune\\bin\\" + names[i];
            if (isFile(p)) return p;
        }
    }
    for (int i = 0; i < 2; ++i) {
        std::wstring path = searchPath(names[i]);
        if (!path.empty()) return path;
    }
    return std::wstring();
}

bool YouTubeDownload::start(const std::wstring& url, const std::wstring& outputDir) {
    reset();

    if (tool_.empty()) tool_ = findTool();
    if (!tool_.empty() && !isFile(tool_)) {
        std::wstring found = searchPath(tool_.c_str());
        if (!found.empty()) tool_ = found;
    }
    if (tool_.empty() || !isFile(tool_)) {
        phase_ = kDownloadFailed;
        error_ = L"yt-dlp not found - install it or use --yt-dlp PATH";
        return false;
    }
    {
        wchar_t full[MAX_PATH * 2];
        DWORD n = ::GetFullPathNameW(tool_.c_str(), MAX_PATH * 2, full, NULL);
        if (n > 0 && n < MAX_PATH * 2) tool_.assign(full, n);
    }

    if (!isDirectory(outputDir)) {
        if (!outputDir.empty()) ::CreateDirectoryW(outputDir.c_str(), NULL);
        if (!isDirectory(outputDir)) {
            phase_ = kDownloadFailed;
            error_ = L"download folder not found: " + outputDir;
            return false;
        }
    }

    std::wstring cache = cacheDirectory();
    if (cache.empty()) {
        phase_ = kDownloadFailed;
        error_ = L"cannot create the download cache folder";
        return false;
    }

    std::wstring suffix = L"-" + intToW(static_cast<long long>(::GetCurrentProcessId()));
    resultFile_ = cache + L"\\result" + suffix + L".txt";
    outLog_ = cache + L"\\last-download.out";
    errLog_ = cache + L"\\last-download.err";
    ::DeleteFileW(resultFile_.c_str());
    ::DeleteFileW(outLog_.c_str());
    ::DeleteFileW(errLog_.c_str());

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;

    HANDLE hOut = ::CreateFileW(outLog_.c_str(), GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, NULL);
    HANDLE hErr = ::CreateFileW(errLog_.c_str(), GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, NULL);
    HANDLE hIn = ::CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                               OPEN_EXISTING, 0, NULL);
    if (hOut == INVALID_HANDLE_VALUE || hErr == INVALID_HANDLE_VALUE ||
        hIn == INVALID_HANDLE_VALUE) {
        if (hOut != INVALID_HANDLE_VALUE) ::CloseHandle(hOut);
        if (hErr != INVALID_HANDLE_VALUE) ::CloseHandle(hErr);
        if (hIn != INVALID_HANDLE_VALUE) ::CloseHandle(hIn);
        phase_ = kDownloadFailed;
        error_ = L"cannot create the download log files";
        return false;
    }

    std::wstring outputTemplate = outputDir;
    if (!outputTemplate.empty() && outputTemplate[outputTemplate.size() - 1] != L'\\')
        outputTemplate += L'\\';
    outputTemplate += L"%(title)s [%(id)s].%(ext)s";

    std::wstring cmd = quoteArg(tool_);
    cmd += L" --no-playlist --no-warnings --newline";
    cmd += L" --extract-audio --audio-format mp3 --audio-quality 0 --embed-metadata";
    cmd += L" --trim-filenames 120 --force-overwrites";
    cmd += L" --print-to-file after_move:filepath ";
    cmd += quoteArg(resultFile_);
    cmd += L" --output ";
    cmd += quoteArg(outputTemplate);

    std::wstring ffmpeg = findFfmpeg();
    if (!ffmpeg.empty()) {
        cmd += L" --ffmpeg-location ";
        cmd += quoteArg(ffmpeg);
    }
    cmd += L" -- ";
    cmd += quoteArg(url);

    STARTUPINFOW si;
    ::ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = hIn;
    si.hStdOutput = hOut;
    si.hStdError = hErr;

    PROCESS_INFORMATION pi;
    ::ZeroMemory(&pi, sizeof(pi));

    std::vector<wchar_t> mutableCmd(cmd.begin(), cmd.end());
    mutableCmd.push_back(L'\0');

    BOOL ok = ::CreateProcessW(tool_.c_str(), &mutableCmd[0], NULL, NULL, TRUE,
                               CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, NULL,
                               outputDir.c_str(), &si, &pi);
    ::CloseHandle(hOut);
    ::CloseHandle(hErr);
    ::CloseHandle(hIn);

    if (!ok) {
        phase_ = kDownloadFailed;
        error_ = L"could not start yt-dlp (error " + intToW(::GetLastError()) + L")";
        return false;
    }

    ::CloseHandle(pi.hThread);
    process_ = pi.hProcess;
    phase_ = kDownloadRunning;
    started_ = Clock::now();
    result_.clear();
    error_.clear();
    return true;
}

void YouTubeDownload::stop() {
    if (process_) {
        ::TerminateProcess(process_, 1);
        ::WaitForSingleObject(process_, 2000);
        ::CloseHandle(process_);
        process_ = NULL;
    }
    if (!resultFile_.empty()) {
        ::DeleteFileW(resultFile_.c_str());
        resultFile_.clear();
    }
    if (phase_ == kDownloadRunning) phase_ = kDownloadIdle;
}

void YouTubeDownload::poll() {
    if (phase_ != kDownloadRunning || !process_) return;
    if (::WaitForSingleObject(process_, 0) != WAIT_OBJECT_0) return;

    DWORD code = 1;
    ::GetExitCodeProcess(process_, &code);
    ::CloseHandle(process_);
    process_ = NULL;

    std::wstring path = lastLine(resultFile_);
    ::DeleteFileW(resultFile_.c_str());
    if (code == 0 && !path.empty() && pathExists(path)) {
        result_ = path;
        error_.clear();
        phase_ = kDownloadDone;
        return;
    }

    phase_ = kDownloadFailed;
    if (code == 0) {
        error_ = path.empty() ? L"yt-dlp did not report an output file"
                              : L"downloaded file is missing: " + path;
    } else {
        std::wstring detail = lastLine(errLog_);
        if (detail.empty()) detail = lastLine(outLog_);
        error_ = friendlyError(detail);
    }
}

void YouTubeDownload::reset() {
    stop();
    phase_ = kDownloadIdle;
    result_.clear();
    error_.clear();
}

double YouTubeDownload::elapsed() const {
    if (phase_ != kDownloadRunning) return 0.0;
    return std::chrono::duration<double>(Clock::now() - started_).count();
}

}  // namespace mt

#endif  // _WIN32
