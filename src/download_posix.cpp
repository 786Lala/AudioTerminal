// download_posix.cpp - Linux/Unix YouTube audio download through yt-dlp.
#include "download.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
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

YouTubeDownload::YouTubeDownload() : phase_(kDownloadIdle), process_(0) {}

YouTubeDownload::~YouTubeDownload() { stop(); }

std::wstring YouTubeDownload::findTool() {
    std::wstring env = environmentVariable(L"MINITUNE_YTDLP");
    if (!env.empty() && isRegularFile(env)) return env;

    const wchar_t* names[3] = {L"yt-dlp", L"yt-dlp_x86", L"yt-dlp_linux"};
    for (int i = 0; i < 3; ++i) {
        std::wstring exe = findNearPlayer(names[i]);
        if (!exe.empty()) return exe;
    }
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

bool YouTubeDownload::start(const std::wstring& url, const std::wstring& outputDir) {
    reset();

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

    if (!isDirectoryPath(outputDir)) {
        makeDirectories(outputDir);
        if (!isDirectoryPath(outputDir)) {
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

    std::wstring suffix = L"-" + intToW(processId());
    resultFile_ = joinPath(cache, L"result" + suffix + L".txt");
    outLog_ = joinPath(cache, L"last-download.out");
    errLog_ = joinPath(cache, L"last-download.err");
    removeFile(resultFile_);
    removeFile(outLog_);
    removeFile(errLog_);

    std::wstring outputTemplate = joinPath(outputDir, L"%(title)s [%(id)s].%(ext)s");
    std::wstring ffmpeg = findFfmpeg();

    std::vector<std::string> args;
    args.push_back(wideToUtf8(tool_));
    args.push_back("--no-playlist");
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
    args.push_back(wideToUtf8(url));

    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (size_t i = 0; i < args.size(); ++i) argv.push_back(&args[i][0]);
    argv.push_back(NULL);

    std::string outLog8 = wideToUtf8(outLog_);
    std::string errLog8 = wideToUtf8(errLog_);

    posix_spawn_file_actions_t actions;
    if (::posix_spawn_file_actions_init(&actions) != 0) {
        phase_ = kDownloadFailed;
        error_ = L"cannot prepare the download process";
        return false;
    }
    ::posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    ::posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, outLog8.c_str(),
                                       O_WRONLY | O_CREAT | O_TRUNC, 0644);
    ::posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, errLog8.c_str(),
                                       O_WRONLY | O_CREAT | O_TRUNC, 0644);

    pid_t pid = 0;
    int rc = ::posix_spawn(&pid, argv[0], &actions, NULL, &argv[0], environ);
    ::posix_spawn_file_actions_destroy(&actions);

    if (rc != 0) {
        phase_ = kDownloadFailed;
        error_ = L"could not start yt-dlp: " + utf8ToWide(std::string(std::strerror(rc)));
        return false;
    }

    process_ = static_cast<long>(pid);
    phase_ = kDownloadRunning;
    started_ = Clock::now();
    result_.clear();
    error_.clear();
    return true;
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
    if (phase_ == kDownloadRunning) phase_ = kDownloadIdle;
}

void YouTubeDownload::poll() {
    if (phase_ != kDownloadRunning || process_ <= 0) return;

    int status = 0;
    pid_t r = ::waitpid(static_cast<pid_t>(process_), &status, WNOHANG);
    if (r == 0) return;
    if (r < 0 && errno != ECHILD) return;

    process_ = 0;
    std::wstring path = lastLine(resultFile_);
    removeFile(resultFile_);

    bool exitedOk = (r > 0) && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (exitedOk && !path.empty() && pathExists(path)) {
        result_ = path;
        error_.clear();
        phase_ = kDownloadDone;
        return;
    }

    phase_ = kDownloadFailed;
    if (exitedOk) {
        error_ = path.empty() ? L"yt-dlp did not report an output file"
                              : L"downloaded file is missing: " + path;
    } else {
        std::wstring detail = lastLine(errLog_);
        if (detail.empty()) detail = lastLine(outLog_);
        if (detail.empty()) {
            if (r > 0 && WIFSIGNALED(status))
                detail = L"yt-dlp was terminated";
            else if (r > 0 && WIFEXITED(status))
                detail = L"yt-dlp exited with code " + intToW(WEXITSTATUS(status));
        }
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
