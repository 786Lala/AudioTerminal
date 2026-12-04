#include "download.h"

#include <cstdio>
#include <vector>

#include "track.h"

#ifdef _WIN32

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

// Runs a command with stdin from NUL and stdout/stderr appended to the given
// log files. Returns the process handle, or NULL when it could not start.
HANDLE spawnLogged(const std::wstring& exe, const std::wstring& cmd,
                   const std::wstring& workingDir, const std::wstring& outLog,
                   const std::wstring& errLog) {
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;

    HANDLE hOut = ::CreateFileW(outLog.c_str(), GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, NULL);
    HANDLE hErr = ::CreateFileW(errLog.c_str(), GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_NORMAL, NULL);
    HANDLE hIn = ::CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                               OPEN_EXISTING, 0, NULL);
    if (hOut == INVALID_HANDLE_VALUE || hErr == INVALID_HANDLE_VALUE ||
        hIn == INVALID_HANDLE_VALUE) {
        if (hOut != INVALID_HANDLE_VALUE) ::CloseHandle(hOut);
        if (hErr != INVALID_HANDLE_VALUE) ::CloseHandle(hErr);
        if (hIn != INVALID_HANDLE_VALUE) ::CloseHandle(hIn);
        return NULL;
    }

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

    BOOL ok = ::CreateProcessW(exe.c_str(), &mutableCmd[0], NULL, NULL, TRUE,
                               CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
                               NULL, workingDir.empty() ? NULL : workingDir.c_str(), &si, &pi);
    ::CloseHandle(hOut);
    ::CloseHandle(hErr);
    ::CloseHandle(hIn);

    if (!ok) return NULL;
    ::CloseHandle(pi.hThread);
    return pi.hProcess;
}

}  // namespace

YouTubeDownload::YouTubeDownload()
    : phase_(kDownloadIdle),
      playlist_(false),
      spotify_(false),
      aux_(kAuxNone),
      retried_(false),
      process_(NULL) {}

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

    // A copy fetched by launchBootstrap() lives in the MiniTune cache and is
    // preferable to an older copy on PATH.
    std::wstring managed = cacheDirectory() + L"\\yt-dlp.exe";
    if (isFile(managed)) return managed;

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

std::wstring YouTubeDownload::findSpotdl() {
    std::wstring env = environment(L"MINITUNE_SPOTDL");
    if (!env.empty() && isFile(env)) return env;

    const wchar_t* names[2] = {L"spotdl.exe", L"spotdl"};
    for (int i = 0; i < 2; ++i) {
        std::wstring exe = findNearPlayer(names[i]);
        if (!exe.empty()) return exe;
    }

    std::wstring managed = cacheDirectory() + L"\\spotdl.exe";
    if (isFile(managed)) return managed;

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
        if (!spotdl_.empty() && !isFile(spotdl_)) {
            std::wstring found = searchPath(spotdl_.c_str());
            if (!found.empty()) spotdl_ = found;
        }
        if (spotdl_.empty() || !isFile(spotdl_)) {
            phase_ = kDownloadFailed;
            error_ = L"spotdl not found - install it or use --spotdl PATH";
            return false;
        }
        {
            wchar_t full[MAX_PATH * 2];
            DWORD n = ::GetFullPathNameW(spotdl_.c_str(), MAX_PATH * 2, full, NULL);
            if (n > 0 && n < MAX_PATH * 2) spotdl_.assign(full, n);
        }
    } else {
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
    }

    if (!isDirectory(outputDir_)) {
        if (!outputDir_.empty()) ::CreateDirectoryW(outputDir_.c_str(), NULL);
        if (!isDirectory(outputDir_)) {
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

    std::wstring suffix = L"-" + intToW(static_cast<long long>(::GetCurrentProcessId()));
    resultFile_ = cacheDir_ + L"\\result" + suffix + L".txt";
    m3uFile_ = cacheDir_ + L"\\spotify" + suffix + L".m3u8";
    outLog_ = cacheDir_ + L"\\last-download.out";
    errLog_ = cacheDir_ + L"\\last-download.err";

    return launchDownload();
}

bool YouTubeDownload::launchDownload() {
    if (spotify_) return launchSpotify();

    ::DeleteFileW(resultFile_.c_str());
    ::DeleteFileW(outLog_.c_str());
    ::DeleteFileW(errLog_.c_str());

    std::wstring outputTemplate;
    if (playlist_) {
        outputTemplate = joinPath(outputDir_, L"%(playlist_title)s");
        outputTemplate += pathSeparator();
        outputTemplate += L"%(playlist_index)02d - %(title)s [%(id)s].%(ext)s";
    } else {
        outputTemplate = joinPath(outputDir_, L"%(title)s [%(id)s].%(ext)s");
    }

    std::wstring cmd = quoteArg(tool_);
    if (playlist_)
        cmd += L" --yes-playlist --ignore-errors";
    else
        cmd += L" --no-playlist";
    cmd += L" --no-warnings --newline";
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
    cmd += quoteArg(url_);

    HANDLE process = spawnLogged(tool_, cmd, outputDir_, outLog_, errLog_);
    if (!process) {
        phase_ = kDownloadFailed;
        error_ = L"could not start yt-dlp (error " + intToW(::GetLastError()) + L")";
        return false;
    }

    process_ = process;
    phase_ = kDownloadRunning;
    started_ = Clock::now();
    result_.clear();
    error_.clear();
    return true;
}

bool YouTubeDownload::launchSpotify() {
    ::DeleteFileW(m3uFile_.c_str());
    ::DeleteFileW(outLog_.c_str());
    ::DeleteFileW(errLog_.c_str());

    std::wstring outputTemplate =
        joinPath(outputDir_, spotifyFolderPrefix() + L"{list-name}");
    outputTemplate += pathSeparator();
    outputTemplate += L"{list-position} - {artists} - {title}.{output-ext}";

    std::wstring cmd = quoteArg(spotdl_);
    cmd += L" download --format mp3";
    cmd += L" --output ";
    cmd += quoteArg(outputTemplate);
    cmd += L" --m3u ";
    cmd += quoteArg(m3uFile_);
    cmd += L" -- ";
    cmd += quoteArg(url_);

    HANDLE process = spawnLogged(spotdl_, cmd, outputDir_, outLog_, errLog_);
    if (!process) {
        phase_ = kDownloadFailed;
        error_ = L"could not start spotdl (error " + intToW(::GetLastError()) + L")";
        return false;
    }

    process_ = process;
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
    std::wstring cmd = quoteArg(tool_) + L" -U";
    HANDLE process = spawnLogged(tool_, cmd, std::wstring(), outLog_, errLog_);
    if (!process) return false;

    process_ = process;
    aux_ = kAuxUpdate;
    phase_ = kDownloadRunning;
    return true;
}

bool YouTubeDownload::launchBootstrap() {
    std::wstring downloader = searchPath(L"curl.exe");
    if (downloader.empty()) return false;

    bootstrapTool_ = cacheDir_ + L"\\yt-dlp.exe";
    ::DeleteFileW(bootstrapTool_.c_str());

    std::wstring cmd = quoteArg(downloader);
    cmd += L" -fL --retry 2 -o ";
    cmd += quoteArg(bootstrapTool_);
    cmd += L" https://github.com/yt-dlp/yt-dlp/releases/latest/download/yt-dlp.exe";

    HANDLE process = spawnLogged(downloader, cmd, std::wstring(), outLog_, errLog_);
    if (!process) return false;

    process_ = process;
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
    if (!m3uFile_.empty()) {
        ::DeleteFileW(m3uFile_.c_str());
        m3uFile_.clear();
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
    bool exitedOk = code == 0;

    if (aux_ == kAuxUpdate) {
        aux_ = kAuxNone;
        if (exitedOk && launchDownload()) return;
        if (launchBootstrap()) return;
        failAfterRecovery();
        return;
    }

    if (aux_ == kAuxBootstrap) {
        aux_ = kAuxNone;
        if (exitedOk && isFile(bootstrapTool_)) {
            tool_ = bootstrapTool_;
            if (launchDownload()) return;
        }
        failAfterRecovery();
        return;
    }

    if (spotify_) {
        std::vector<std::wstring> lines;
        readFileLines(m3uFile_, lines);
        std::wstring m3uDir = directoryOf(m3uFile_);
        ::DeleteFileW(m3uFile_.c_str());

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
        if (detail.empty() && code != 0)
            detail = L"spotdl exited with code " + intToW(code);
        phase_ = kDownloadFailed;
        error_ = friendlyError(detail);
        return;
    }

    std::vector<std::wstring> paths;
    readFileLines(resultFile_, paths);
    ::DeleteFileW(resultFile_.c_str());

    std::vector<std::wstring> good;
    for (size_t i = 0; i < paths.size(); ++i)
        if (pathExists(paths[i])) good.push_back(paths[i]);

    // A playlist may be considered successful even when yt-dlp reported an
    // error for one deleted/private item, as long as files were produced.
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
