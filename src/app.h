// app.h - player state and controller.
#pragma once

#include <string>
#include <vector>

#include "audio.h"
#include "common.h"
#include "download.h"
#include "term.h"
#include "track.h"
#include "ui.h"

namespace mt {

enum RepeatMode { kRepeatOff = 0, kRepeatAll = 1, kRepeatOne = 2 };

struct Options {
    std::wstring folder;
    std::wstring downloadDir;
    std::wstring ytDlp;
    bool color;
    bool audio;
    float volume;    // < 0 means "use saved setting"
    bool loadConfig;
    bool saveConfig;

    Options()
        : color(true), audio(true), volume(-1.0f), loadConfig(true), saveConfig(true) {}
};

class App {
public:
    App();
    ~App();

    bool init(const Options& options);
    void shutdown();

    void handleInput(const InputEvent& ev);
    void tick();
    void draw(Canvas& canvas);

    bool shouldQuit() const { return quit_; }

    // ---- model (read-only for the renderer) ----
    std::vector<Track> tracks;
    std::vector<size_t> view;
    int selected;
    int current;
    int scroll;
    bool shuffle;
    RepeatMode repeat;
    Audio audio;
    float volume;
    bool muted;
    bool searching;
    std::wstring query;
    bool enteringUrl;
    std::wstring urlInput;
    YouTubeDownload download;
    bool showHelp;
    std::wstring status;
    Clock::time_point statusAt;
    double statusTtl;
    std::wstring folder;
    std::wstring scanError;
    std::vector<float> levels;
    Layout layout;
    bool silentMode;
    bool persistConfig;

    bool statusVisible() const;
    const Track* currentTrack() const;
    std::wstring clockText() const;
    double totalDuration() const;

private:
    bool quit_;
    bool endHandled_;
    bool colorEnabled_;
    std::wstring downloadDir_;
    std::wstring ytDlp_;
    std::vector<int> history_;
    unsigned int rngState_;

    void rescan();
    void rebuildView(int keepTrack = -1);
    void ensureVisible();
    int viewPositionOf(int trackIndex) const;

    void moveSelection(int delta);
    void playSelected();
    void playIndex(int trackIndex);
    void togglePlay();
    void nextTrack(bool autoAdvance);
    void prevTrack();
    void onTrackEnd();
    void seekBy(double delta);
    void changeVolume(float delta);
    void toggleMute();
    void toggleShuffle();
    void cycleRepeat();
    void openUrlEntry();
    void submitUrl();
    void onDownloadFinished();
    void setStatus(const std::wstring& text, double ttl);
    void handleKey(const InputEvent& ev);
    void handleMouse(const InputEvent& ev);
    void updateSpectrum();
    int randomTrack();

    void loadConfig();
    void saveConfig();
    std::wstring configPath() const;

    App(const App&);
    App& operator=(const App&);
};

}  // namespace mt

