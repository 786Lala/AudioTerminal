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
    // Same search order for spotdl (used for Spotify playlists/albums).
    static std::wstring findSpotdl();

    void setTool(const std::wstring& path) { tool_ = path; }
    const std::wstring& tool() const { return tool_; }
    void setSpotdl(const std::wstring& path) { spotdl_ = path; }
    const std::wstring& spotdl() const { return spotdl_; }

    // Starts the download. With playlist=true yt-dlp fetches every item and
    // writes it under a folder named after the playlist. With spotify=true
    // spotdl fetches a Spotify playlist/album instead. Returns false if the
    // process could not be started; errorText() then explains why.
    bool start(const std::wstring& url, const std::wstring& outputDir,
               bool playlist = false, bool spotify = false);
    void stop();

    // Call once per frame: promotes Running to Done/Failed when yt-dlp exits.
    void poll();
    void reset();

    DownloadPhase phase() const { return phase_; }
    bool busy() const { return phase_ == kDownloadRunning; }
    bool finished() const { return phase_ == kDownloadDone || phase_ == kDownloadFailed; }
    const std::wstring& resultPath() const { return result_; }
    const std::vector<std::wstring>& resultPaths() const { return results_; }
    const std::wstring& errorText() const { return error_; }
    bool isPlaylist() const { return playlist_; }
    bool isSpotify() const { return spotify_; }
    double elapsed() const;

private:
    enum AuxTask { kAuxNone, kAuxUpdate, kAuxBootstrap };

    bool launchDownload();
    bool launchSpotify();
    bool launchUpdate();
    bool launchBootstrap();
    void failAfterRecovery();

    DownloadPhase phase_;
    std::wstring tool_;
    std::wstring spotdl_;
    std::wstring result_;
    std::vector<std::wstring> results_;
    std::wstring error_;
    std::wstring resultFile_;
    std::wstring m3uFile_;
    std::wstring outLog_;
    std::wstring errLog_;
    std::wstring url_;
    std::wstring outputDir_;
    bool playlist_;
    bool spotify_;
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
