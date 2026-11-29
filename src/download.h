// download.h - background YouTube audio download through yt-dlp.
#pragma once

#include <string>

#include "common.h"

namespace mt {

enum DownloadPhase { kDownloadIdle, kDownloadRunning, kDownloadDone, kDownloadFailed };

// Runs yt-dlp as a hidden child process, so the player keeps rendering while
// the audio is fetched. The child converts to MP3 (via ffmpeg) so miniaudio
// can decode the result.
class YouTubeDownload {
public:
    YouTubeDownload();
    ~YouTubeDownload();

    // Looks for yt-dlp.exe next to the player, in tools\, in the MiniTune
    // data folder, then on PATH.
    static std::wstring findTool();

    void setTool(const std::wstring& path) { tool_ = path; }
    const std::wstring& tool() const { return tool_; }

    // Starts the download. Returns false if the process could not be started;
    // errorText() then explains why.
    bool start(const std::wstring& url, const std::wstring& outputDir);
    void stop();

    // Call once per frame: promotes Running to Done/Failed when yt-dlp exits.
    void poll();
    void reset();

    DownloadPhase phase() const { return phase_; }
    bool busy() const { return phase_ == kDownloadRunning; }
    bool finished() const { return phase_ == kDownloadDone || phase_ == kDownloadFailed; }
    const std::wstring& resultPath() const { return result_; }
    const std::wstring& errorText() const { return error_; }
    double elapsed() const;

private:
    enum AuxTask { kAuxNone, kAuxUpdate, kAuxBootstrap };

    bool launchDownload();
    bool launchUpdate();
    bool launchBootstrap();
    void failAfterRecovery();

    DownloadPhase phase_;
    std::wstring tool_;
    std::wstring result_;
    std::wstring error_;
    std::wstring resultFile_;
    std::wstring outLog_;
    std::wstring errLog_;
    std::wstring url_;
    std::wstring outputDir_;
    std::wstring cacheDir_;
    std::wstring bootstrapTool_;
    std::wstring detail_;
    AuxTask aux_;
    bool retried_;
#ifdef _WIN32
    HANDLE process_;
#else
    long process_;
#endif
    Clock::time_point started_;

    YouTubeDownload(const YouTubeDownload&);
    YouTubeDownload& operator=(const YouTubeDownload&);
};

}  // namespace mt
