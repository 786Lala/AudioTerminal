// app.h - player state and controller.
#pragma once

#include <map>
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

// Playlist ordering. Default keeps the natural scan (path) order.
enum SortMode {
    kSortDefault = 0,
    kSortTitle = 1,
    kSortArtist = 2,
    kSortDuration = 3,
    kSortListened = 4,
    kSortPlays = 5,
    kSortRecent = 6,
    kSortCount = 7
};

std::wstring sortModeLabel(SortMode mode, bool ascending);

struct Options {
    std::wstring folder;
    std::wstring downloadDir;
    std::wstring ytDlp;
    std::wstring spotdl;
    bool color;
    bool audio;
    float volume;          // < 0 means "use saved setting"
    int timerSeconds;      // < 0 means "use saved setting"; 0 disables
    int cooldownSeconds;   // < 0 means "use saved setting"; 0 disables
    bool ignoreCooldown;   // snapshot/self-test bypass
    bool loadConfig;
    bool saveConfig;

    Options()
        : color(true),
          audio(true),
          volume(-1.0f),
          timerSeconds(-1),
          cooldownSeconds(-1),
          ignoreCooldown(false),
          loadConfig(true),
          saveConfig(true) {}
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
    SortMode sortMode;
    bool sortAscending;
    std::vector<Playlist> playlists;
    int activePlaylist;
    Audio audio;
    float volume;
    bool muted;
    bool searching;
    std::wstring query;
    bool enteringUrl;
    std::wstring urlInput;
    bool enteringSegment;
    int segmentStage;
    std::wstring segmentInput;
    bool segmentActive;
    double segmentStart;
    double segmentEnd;
    YouTubeDownload download;
    bool showHelp;
    bool confirmDelete;
    std::wstring deletePath;
    bool renaming;
    std::wstring renameInput;
    std::wstring status;
    Clock::time_point statusAt;
    double statusTtl;
    std::wstring folder;
    std::wstring scanError;
    std::vector<float> levels;
    Layout layout;
    bool silentMode;
    bool persistConfig;
    bool cooldownBlocked;
    bool timeLimitHit;
    std::wstring exitMessage;

    bool statusVisible() const;
    const Track* currentTrack() const;
    const Track* deleteTarget() const;
    std::wstring clockText() const;
    double totalDuration() const;

    bool timerActive() const { return timerSeconds_ > 0; }
    double limitRemaining() const;
    bool blockedByCooldown() const { return cooldownBlocked; }
    bool timeLimitReached() const { return timeLimitHit; }

private:
    bool quit_;
    bool endHandled_;
    bool colorEnabled_;
    std::wstring downloadDir_;
    std::wstring ytDlp_;
    std::vector<int> history_;
    unsigned int rngState_;

    // Listening history, keyed by pathKey(track.path). Kept separate from the
    // scanned tracks so entries survive files temporarily disappearing.
    std::map<std::wstring, ListenStat> stats_;
    int listenTrack_;
    double listenPos_;
    bool statsDirty_;
    Clock::time_point lastStatsSave_;
    std::wstring segmentPath_;
    std::wstring segmentTargetPath_;
    double pendingSegmentStart_;

    // Session usage limit and enforced cooldown.
    int timerSeconds_;
    int cooldownSeconds_;
    Clock::time_point sessionStart_;
    bool warnedMinute_;
    bool warnedTenSeconds_;

    bool ddPending_;
    Clock::time_point ddAt_;
    bool renamePending_;
    Clock::time_point renameAt_;
    bool renameArmed_;
    RepeatMode renameSavedRepeat_;
    bool renamePlaylist_;
    std::wstring renameTarget_;

    void rescan();
    void rebuildView(int keepTrack = -1);
    void ensureVisible();
    int viewPositionOf(int trackIndex) const;

    void moveSelection(int delta);
    void playSelected();
    void playIndex(int trackIndex);
    void openDeleteConfirm();
    void deleteConfirmedTrack();
    void openRenameEntry();
    void submitRenameInput();
    void openSegmentEntry();
    void submitSegmentInput();
    void clearSegment();
    bool segmentApplies() const;
    int trackIndexForPath(const std::wstring& path) const;
    void togglePlay();
    void nextTrack(bool autoAdvance);
    void prevTrack();
    void onTrackEnd();
    void seekBy(double delta);
    void changeVolume(float delta);
    void toggleMute();
    void toggleShuffle();
    void cycleRepeat();
    void cycleSort(bool reverse);
    void cyclePlaylist(bool reverse);
    void openUrlEntry();
    void submitUrl();
    void onDownloadFinished();
    void setStatus(const std::wstring& text, double ttl);
    void handleKey(const InputEvent& ev);
    void handleMouse(const InputEvent& ev);
    void updateSpectrum();
    int randomTrack();

    void accumulateListening();
    void notePlay(int trackIndex);
    void applyStats();
    void loadStats();
    void saveStats();
    std::wstring dataDirectory() const;
    std::wstring configPath() const;
    std::wstring statsPath() const;
    std::wstring cooldownPath() const;

    bool checkCooldown();
    void beginCooldown();

    void loadConfig();
    void saveConfig();

    App(const App&);
    App& operator=(const App&);
};

}  // namespace mt

