#include "app.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <cwchar>

namespace mt {

namespace {

double secondsSince(const Clock::time_point& tp) {
    return std::chrono::duration<double>(Clock::now() - tp).count();
}

double nowEpoch() { return static_cast<double>(std::time(NULL)); }

// Small one-value state files (currently the cooldown deadline).
bool readEpochFile(const std::wstring& path, double* value) {
    FILE* f = wfopenW(path, L"rb");
    if (!f) return false;
    char buf[64];
    bool ok = std::fgets(buf, sizeof(buf), f) != NULL;
    std::fclose(f);
    if (!ok) return false;
    char* end = NULL;
    double v = std::strtod(buf, &end);
    if (end == buf) return false;
    *value = v;
    return true;
}

bool writeEpochFile(const std::wstring& path, double value) {
    FILE* f = wfopenW(path, L"wb");
    if (!f) return false;
    bool ok = std::fprintf(f, "%.0f\n", value) > 0;
    std::fclose(f);
    return ok;
}

// Marks a folder as a downloaded playlist so the scanner can expose it in the
// playlist section. The folder name (the sanitised playlist title) is enough
// for display, so the file content is only a hint.
void writePlaylistMarker(const std::wstring& dir, const std::wstring& name) {
    if (dir.empty()) return;
    FILE* f = wfopenW(joinPath(dir, L".minitune-playlist"), L"wb");
    if (!f) return;
    std::wstring display = name.empty() ? fileNameOf(dir) : name;
    std::string text = wideToUtf8(display);
    if (!text.empty()) std::fwrite(text.data(), 1, text.size(), f);
    std::fwrite("\n", 1, 1, f);
    std::fclose(f);
}

// Natural, case-insensitive comparison returning -1/0/1.
int compareText(const std::wstring& a, const std::wstring& b) {
    if (naturalLess(a, b)) return -1;
    if (naturalLess(b, a)) return 1;
    return 0;
}

int compareNumber(double a, double b) { return a < b ? -1 : (a > b ? 1 : 0); }

// Sensible initial direction for each sort mode.
bool defaultSortAscending(SortMode mode) {
    return mode != kSortListened && mode != kSortPlays && mode != kSortRecent;
}

// Accepts plain seconds ("90"), mm:ss ("1:30") or hh:mm:ss ("1:02:03").
bool parseTimestamp(const std::wstring& text, double* seconds) {
    std::wstring value = trimW(text);
    if (value.empty()) return false;

    std::vector<std::wstring> parts;
    size_t start = 0;
    for (;;) {
        size_t colon = value.find(L':', start);
        parts.push_back(value.substr(start, colon == std::wstring::npos
                                                ? std::wstring::npos
                                                : colon - start));
        if (colon == std::wstring::npos) break;
        if (parts.size() == 3) return false;  // more than hh:mm:ss
        start = colon + 1;
    }

    double total = 0.0;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].empty()) return false;
        wchar_t* end = NULL;
        double part = wcstod(parts[i].c_str(), &end);
        if (end == parts[i].c_str() || end == NULL || *end != 0) return false;
        if (!(part >= 0.0) || part != part) return false;

        bool last = (i + 1 == parts.size());
        if (!last && part != std::floor(part)) return false;
        if (i > 0 && part >= 60.0) return false;
        total = total * 60.0 + part;
    }

    *seconds = total;
    return true;
}

// A rename stays inside the current folder: path separators and characters
// Windows cannot store would either fail or silently move the file elsewhere.
bool validRenameName(const std::wstring& name) {
    if (name.empty() || name == L"." || name == L"..") return false;
    for (size_t i = 0; i < name.size(); ++i) {
        wchar_t c = name[i];
        if (c < 32 || c == L'/' || c == L'\\' || c == L':' || c == L'*' || c == L'?'
            || c == L'"' || c == L'<' || c == L'>' || c == L'|')
            return false;
    }
    return true;
}

std::wstring clipboardText() {
#ifdef _WIN32
    if (!::IsClipboardFormatAvailable(CF_UNICODETEXT)) return std::wstring();
    if (!::OpenClipboard(NULL)) return std::wstring();
    std::wstring text;
    HANDLE h = ::GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t* p = static_cast<const wchar_t*>(::GlobalLock(h));
        if (p) {
            text = p;
            ::GlobalUnlock(h);
        }
    }
    ::CloseClipboard();

    // A pasted link is usually one line; do not let a trailing newline or
    // stray whitespace break the command line.
    std::wstring cleaned;
    for (size_t i = 0; i < text.size(); ++i) {
        wchar_t c = text[i];
        if (c == L'\r' || c == L'\n') break;
        cleaned += c;
    }
    return trimW(cleaned);
#else
    // On Unix the terminal itself injects pasted bytes; no clipboard round-trip
    // is needed (and X11/Wayland would add a toolkit dependency).
    return std::wstring();
#endif
}

}  // namespace

std::wstring sortModeLabel(SortMode mode, bool ascending) {
    switch (mode) {
        case kSortTitle:
            return ascending ? L"Title A-Z" : L"Title Z-A";
        case kSortArtist:
            return ascending ? L"Artist A-Z" : L"Artist Z-A";
        case kSortDuration:
            return ascending ? L"Shortest first" : L"Longest first";
        case kSortListened:
            return ascending ? L"Least listened" : L"Most listened";
        case kSortPlays:
            return ascending ? L"Fewest played" : L"Most played";
        case kSortRecent:
            return ascending ? L"Oldest played" : L"Recently played";
        default:
            return ascending ? L"Default order" : L"Default reversed";
    }
}

App::App()
    : selected(0),
      current(-1),
      scroll(0),
      shuffle(false),
      repeat(kRepeatAll),
      sortMode(kSortDefault),
      sortAscending(true),
      activePlaylist(-1),
      volume(0.72f),
      muted(false),
      searching(false),
      enteringUrl(false),
      enteringSegment(false),
      segmentStage(0),
      segmentActive(false),
      segmentStart(0.0),
      segmentEnd(0.0),
      showHelp(false),
      confirmDelete(false),
      renaming(false),
      statusTtl(0.0),
      silentMode(false),
      persistConfig(true),
      cooldownBlocked(false),
      timeLimitHit(false),
      quit_(false),
      endHandled_(false),
      colorEnabled_(true),
      rngState_(1),
      listenTrack_(-1),
      listenPos_(0.0),
      statsDirty_(false),
      lastStatsSave_(Clock::now()),
      pendingSegmentStart_(0.0),
      timerSeconds_(0),
      cooldownSeconds_(0),
      sessionStart_(Clock::now()),
      warnedMinute_(false),
      warnedTenSeconds_(false),
      ddPending_(false),
      ddAt_(Clock::now()),
      renamePending_(false),
      renameAt_(Clock::now()),
      renameArmed_(false),
      renameSavedRepeat_(kRepeatAll),
      renamePlaylist_(false) {
    levels.assign(40, 0.0f);
}

App::~App() {}

bool App::init(const Options& options) {
    folder = options.folder;
    downloadDir_ = options.downloadDir.empty() ? folder : options.downloadDir;
    ytDlp_ = options.ytDlp;
    download.setTool(ytDlp_);
    download.setSpotdl(options.spotdl);
    colorEnabled_ = options.color;
    persistConfig = options.saveConfig;
    rngState_ = (tickCount() * 2654435761u) | 1u;

    if (options.loadConfig) loadConfig();
    if (options.volume >= 0.0f) volume = static_cast<float>(clampd(options.volume, 0.0, 1.0));

    if (options.timerSeconds >= 0) timerSeconds_ = options.timerSeconds;
    if (options.cooldownSeconds >= 0) cooldownSeconds_ = options.cooldownSeconds;
    timerSeconds_ = clampi(timerSeconds_, 0, 7 * 24 * 3600);
    cooldownSeconds_ = clampi(cooldownSeconds_, 0, 7 * 24 * 3600);

    // A previous session may have hit its limit; do not start until the break
    // has elapsed.
    if (!options.ignoreCooldown && checkCooldown()) {
        quit_ = true;
        return true;
    }
    sessionStart_ = Clock::now();
    warnedMinute_ = false;
    warnedTenSeconds_ = false;

    if (options.loadConfig) loadStats();

    audio.init(options.audio);
    silentMode = !audio.hasDevice();
    audio.setVolume(muted ? 0.0f : volume);
    rescan();
    levels.assign(40, 0.0f);
    if (!silentMode) setStatus(L"Ready", 1.5);
    return true;
}

void App::shutdown() {
    download.stop();
    if (!cooldownBlocked) {
        if (persistConfig) saveConfig();
        saveStats();
    }
    audio.shutdown();
}

void App::tick() {
    download.poll();
    if (download.finished()) onDownloadFinished();
    updateSpectrum();
    accumulateListening();
    if (segmentApplies() && !audio.isPaused()) {
        double pos = audio.position();
        if (audio.ended() || pos + 0.015 >= segmentEnd) {
            audio.seek(segmentStart);
            listenPos_ = audio.position();
            endHandled_ = false;
        }
    }
    if (audio.isLoaded() && !audio.isPaused() && audio.ended() && !endHandled_) {
        endHandled_ = true;
        onTrackEnd();
    }
    // Keep the history on disk close to current without writing every frame.
    if (statsDirty_ && secondsSince(lastStatsSave_) >= 20.0) saveStats();

    if (timerActive() && !timeLimitHit) {
        double left = limitRemaining();
        if (timerSeconds_ > 60 && !warnedMinute_ && left <= 60.0) {
            warnedMinute_ = true;
            setStatus(L"1 minute left", 4.0);
        }
        if (timerSeconds_ > 10 && !warnedTenSeconds_ && left <= 10.0) {
            warnedTenSeconds_ = true;
            setStatus(L"10 seconds left", 4.0);
        }
        if (left <= 0.0) beginCooldown();
    }
}

void App::draw(Canvas& canvas) {
    canvas.setMono(!colorEnabled_);
    computeLayout(layout, canvas.width(), canvas.height(),
                  searching || !query.empty() || enteringUrl || enteringSegment || renaming ||
                      download.busy());
    ensureVisible();
    renderApp(canvas, *this);
}

// ---------------------------------------------------------------- library ---

void App::rescan() {
    // Keep pointing at the same files across a rescan: indices shift when
    // tracks are added or removed.
    std::wstring keepCurrent;
    std::wstring keepSelected;
    std::wstring keepPlaylist;
    if (current >= 0 && current < static_cast<int>(tracks.size()))
        keepCurrent = tracks[static_cast<size_t>(current)].path;
    if (selected >= 0 && selected < static_cast<int>(view.size()) &&
        view[static_cast<size_t>(selected)] < tracks.size())
        keepSelected = tracks[view[static_cast<size_t>(selected)]].path;
    if (activePlaylist >= 0 && activePlaylist < static_cast<int>(playlists.size()))
        keepPlaylist = playlists[static_cast<size_t>(activePlaylist)].path;

    scanError.clear();
    scanMusic(folder, tracks, &scanError, &playlists);
    applyStats();

    activePlaylist = -1;
    if (!keepPlaylist.empty()) {
        for (size_t i = 0; i < playlists.size(); ++i) {
            if (pathEquals(playlists[i].path, keepPlaylist)) {
                activePlaylist = static_cast<int>(i);
                break;
            }
        }
    }

    current = -1;
    int preferred = keepSelected.empty() ? -1 : -2;
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (!keepCurrent.empty() && tracks[i].path == keepCurrent) current = static_cast<int>(i);
        if (!keepSelected.empty() && tracks[i].path == keepSelected)
            preferred = static_cast<int>(i);
    }
    rebuildView(preferred);
}

void App::rebuildView(int keepTrack) {
    if (keepTrack == -1) {
        if (selected >= 0 && selected < static_cast<int>(view.size()))
            keepTrack = static_cast<int>(view[static_cast<size_t>(selected)]);
        else if (current >= 0)
            keepTrack = current;
    }

    const std::wstring* playlistRoot = NULL;
    if (activePlaylist >= 0 && activePlaylist < static_cast<int>(playlists.size()))
        playlistRoot = &playlists[static_cast<size_t>(activePlaylist)].path;

    view.clear();
    for (size_t i = 0; i < tracks.size(); ++i) {
        const Track& t = tracks[i];
        if (!query.empty() && !containsNoCase(t.displayTitle(), query) &&
            !containsNoCase(t.displayArtist(), query) && !containsNoCase(t.album, query))
            continue;
        if (playlistRoot && !pathIsInside(t.path, *playlistRoot)) continue;
        view.push_back(i);
    }

    if (sortMode == kSortDefault) {
        if (!sortAscending) std::reverse(view.begin(), view.end());
    } else {
        std::stable_sort(view.begin(), view.end(), [this](size_t a, size_t b) {
            const Track& ta = tracks[a];
            const Track& tb = tracks[b];
            int c = 0;
            switch (sortMode) {
                case kSortTitle:
                    c = compareText(ta.displayTitle(), tb.displayTitle());
                    break;
                case kSortArtist:
                    c = compareText(ta.displayArtist(), tb.displayArtist());
                    if (c == 0) c = compareText(ta.displayTitle(), tb.displayTitle());
                    break;
                case kSortDuration:
                    c = compareNumber(ta.duration, tb.duration);
                    break;
                case kSortListened:
                    c = compareNumber(ta.listened, tb.listened);
                    break;
                case kSortPlays:
                    c = compareNumber(ta.playCount, tb.playCount);
                    break;
                case kSortRecent:
                    c = compareNumber(ta.lastPlayed, tb.lastPlayed);
                    break;
                default:
                    break;
            }
            // Equal values keep the natural path order regardless of direction.
            if (c == 0) return naturalLess(ta.path, tb.path);
            return sortAscending ? c < 0 : c > 0;
        });
    }

    selected = 0;
    if (keepTrack >= 0) {
        for (size_t j = 0; j < view.size(); ++j) {
            if (static_cast<int>(view[j]) == keepTrack) {
                selected = static_cast<int>(j);
                break;
            }
        }
    }
    scroll = 0;
    ensureVisible();
}

int App::viewPositionOf(int trackIndex) const {
    for (size_t i = 0; i < view.size(); ++i)
        if (static_cast<int>(view[i]) == trackIndex) return static_cast<int>(i);
    return -1;
}

void App::ensureVisible() {
    if (view.empty()) {
        scroll = 0;
        return;
    }
    if (selected < 0) selected = 0;
    if (selected >= static_cast<int>(view.size())) selected = static_cast<int>(view.size()) - 1;

    int rows = layout.listRows > 0 ? layout.listRows : 20;
    if (selected < scroll) scroll = selected;
    if (selected >= scroll + rows) scroll = selected - rows + 1;

    int maxScroll = static_cast<int>(view.size()) - rows;
    if (maxScroll < 0) maxScroll = 0;
    if (scroll > maxScroll) scroll = maxScroll;
    if (scroll < 0) scroll = 0;
}

// ------------------------------------------------------------- transport ---

void App::playSelected() {
    if (view.empty()) return;
    playIndex(static_cast<int>(view[selected]));
}

void App::playIndex(int trackIndex) {
    if (trackIndex < 0 || trackIndex >= static_cast<int>(tracks.size())) return;

    std::string error;
    if (!audio.open(tracks[trackIndex].path, &error)) {
        setStatus(L"Cannot play " + tracks[trackIndex].displayTitle() + L" \u2014 " +
                      utf8ToWide(error),
                  5.0);
        return;
    }
    audio.setVolume(muted ? 0.0f : volume);
    audio.play();

    if (segmentActive && !pathEquals(tracks[trackIndex].path, segmentPath_)) {
        segmentActive = false;
        segmentPath_.clear();
        segmentStart = 0.0;
        segmentEnd = 0.0;
    }

    current = trackIndex;
    endHandled_ = false;
    notePlay(trackIndex);
    listenTrack_ = trackIndex;
    listenPos_ = audio.position();

    if (history_.empty() || history_.back() != trackIndex) {
        history_.push_back(trackIndex);
        if (history_.size() > 250) history_.erase(history_.begin());
    }

    int vp = viewPositionOf(trackIndex);
    if (vp >= 0) {
        selected = vp;
        ensureVisible();
    }
}

void App::openDeleteConfirm() {
    confirmDelete = false;
    deletePath.clear();

    if (view.empty() || selected < 0 || selected >= static_cast<int>(view.size())) {
        setStatus(L"No track selected", 2.0);
        return;
    }
    size_t ti = view[static_cast<size_t>(selected)];
    if (ti >= tracks.size()) return;

    deletePath = tracks[ti].path;
    confirmDelete = true;
    ddPending_ = false;
    status.clear();
    statusTtl = 0.0;
}

void App::deleteConfirmedTrack() {
    std::wstring path = deletePath;
    confirmDelete = false;
    deletePath.clear();
    if (path.empty()) return;

    int ti = -1;
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (pathEquals(tracks[i].path, path)) {
            ti = static_cast<int>(i);
            break;
        }
    }
    if (ti < 0) {
        setStatus(L"Track is no longer available", 3.0);
        return;
    }

    std::wstring title = tracks[ti].displayTitle();
    std::wstring fileName = fileNameOf(path);

    bool wasCurrent = (current == ti);
    bool wasLoaded = wasCurrent && audio.isLoaded();
    bool wasPlaying = wasLoaded && audio.isPlaying();
    double wasPosition = wasLoaded ? audio.position() : 0.0;

    // Windows cannot remove a file while the decoder still has it open.
    if (wasCurrent) {
        audio.close();
        current = -1;
    }

    if (!removeFile(path)) {
        // Put the track back if another process/permission blocked deletion.
        if (wasLoaded) {
            std::string error;
            if (audio.open(path, &error)) {
                audio.seek(wasPosition);
                audio.setVolume(muted ? 0.0f : volume);
                if (wasPlaying) audio.play();
                current = ti;
                listenTrack_ = ti;
                listenPos_ = audio.position();
            }
        } else if (wasCurrent) {
            current = ti;
        }
        setStatus(L"Could not delete " + (fileName.empty() ? title : fileName), 5.0);
        return;
    }

    stats_.erase(pathKey(path));
    statsDirty_ = true;

    if (segmentActive && pathEquals(path, segmentPath_)) {
        segmentActive = false;
        segmentPath_.clear();
        segmentStart = 0.0;
        segmentEnd = 0.0;
    }

    if (!wasCurrent && current > ti) current--;
    history_.clear();
    listenTrack_ = -1;
    listenPos_ = 0.0;

    // Keep the selection near the deleted row instead of jumping to the top.
    std::wstring keepPath;
    if (!view.empty() && selected >= 0 && selected < static_cast<int>(view.size())) {
        if (selected + 1 < static_cast<int>(view.size()))
            keepPath = tracks[view[static_cast<size_t>(selected + 1)]].path;
        else if (selected > 0)
            keepPath = tracks[view[static_cast<size_t>(selected - 1)]].path;
    }

    tracks.erase(tracks.begin() + ti);
    rebuildView(-2);
    if (!keepPath.empty()) {
        for (size_t i = 0; i < view.size(); ++i) {
            if (pathEquals(tracks[view[i]].path, keepPath)) {
                selected = static_cast<int>(i);
                break;
            }
        }
    }
    ensureVisible();
    setStatus(L"Deleted " + (fileName.empty() ? title : fileName), 3.0);
}

void App::openRenameEntry() {
    renaming = false;
    renameInput.clear();
    renamePlaylist_ = false;
    renameTarget_.clear();

    if (activePlaylist >= 0 && activePlaylist < static_cast<int>(playlists.size())) {
        // Inside a playlist section the shortcut renames the playlist folder.
        renamePlaylist_ = true;
        renameTarget_ = playlists[static_cast<size_t>(activePlaylist)].path;
        renameInput = playlists[static_cast<size_t>(activePlaylist)].name;
    } else {
        if (view.empty() || selected < 0 || selected >= static_cast<int>(view.size())) {
            setStatus(L"No track selected", 2.0);
            return;
        }
        size_t ti = view[static_cast<size_t>(selected)];
        if (ti >= tracks.size()) return;

        renameTarget_ = tracks[ti].path;
        std::wstring name = fileNameOf(renameTarget_);
        size_t dot = name.find_last_of(L'.');
        if (dot != std::wstring::npos && dot > 0) name = name.substr(0, dot);
        renameInput = name;
    }

    searching = false;
    enteringUrl = false;
    enteringSegment = false;
    showHelp = false;
    confirmDelete = false;
    ddPending_ = false;
    renaming = true;
    status.clear();
    statusTtl = 0.0;
}

void App::submitRenameInput() {
    std::wstring entered = trimW(renameInput);
    renaming = false;
    renameInput.clear();

    if (!validRenameName(entered)) {
        setStatus(L"Invalid name", 3.0);
        return;
    }

    if (renamePlaylist_) {
        std::wstring oldDir = renameTarget_;
        renameTarget_.clear();
        int pi = activePlaylist;
        if (pi < 0 || pi >= static_cast<int>(playlists.size()) ||
            !pathEquals(playlists[static_cast<size_t>(pi)].path, oldDir)) {
            setStatus(L"Playlist is no longer available", 3.0);
            return;
        }

        std::wstring newDir = joinPath(directoryOf(oldDir), entered);
        if (newDir == oldDir) {
            writePlaylistMarker(oldDir, entered);
            playlists[static_cast<size_t>(pi)].name = entered;
            setStatus(L"Playlist renamed to " + entered, 3.0);
            return;
        }
        if (!pathEquals(newDir, oldDir) && pathExists(newDir)) {
            setStatus(L"A folder named \"" + entered + L"\" already exists", 4.0);
            return;
        }

        auto remap = [&](const std::wstring& path) {
            if (!pathIsInside(path, oldDir)) return path;
            return newDir + path.substr(oldDir.size());
        };

        bool currentInside =
            current >= 0 && current < static_cast<int>(tracks.size()) &&
            pathIsInside(tracks[static_cast<size_t>(current)].path, oldDir);
        std::wstring oldCurrentPath =
            currentInside ? tracks[static_cast<size_t>(current)].path : std::wstring();
        bool wasLoaded = currentInside && audio.isLoaded();
        bool wasPlaying = wasLoaded && audio.isPlaying();
        double wasPosition = wasLoaded ? audio.position() : 0.0;
        if (wasLoaded) audio.close();

        if (!renamePath(oldDir, newDir)) {
            if (wasLoaded) {
                std::string error;
                if (audio.open(oldCurrentPath, &error)) {
                    audio.seek(wasPosition);
                    audio.setVolume(muted ? 0.0f : volume);
                    if (wasPlaying) audio.play();
                }
            }
            setStatus(L"Could not rename playlist to " + entered, 5.0);
            return;
        }

        writePlaylistMarker(newDir, entered);
        playlists[static_cast<size_t>(pi)].path = newDir;
        playlists[static_cast<size_t>(pi)].name = entered;

        for (size_t i = 0; i < tracks.size(); ++i) {
            std::wstring oldPath = tracks[i].path;
            std::wstring newPath = remap(oldPath);
            if (newPath == oldPath) continue;
            std::map<std::wstring, ListenStat>::iterator it =
                stats_.find(pathKey(oldPath));
            if (it != stats_.end()) {
                ListenStat stat = it->second;
                stat.path = newPath;
                stats_.erase(it);
                stats_[pathKey(newPath)] = stat;
                statsDirty_ = true;
            }
            tracks[i].path = newPath;
        }

        segmentPath_ = remap(segmentPath_);
        segmentTargetPath_ = remap(segmentTargetPath_);

        std::wstring newCurrentPath = remap(oldCurrentPath);
        if (wasLoaded) {
            std::string error;
            if (audio.open(newCurrentPath, &error)) {
                audio.seek(wasPosition);
                audio.setVolume(muted ? 0.0f : volume);
                if (wasPlaying) audio.play();
                listenPos_ = audio.position();
            } else {
                setStatus(L"Renamed, but playback could not resume", 5.0);
                rebuildView();
                return;
            }
        }

        rebuildView();
        setStatus(L"Playlist renamed to " + entered, 3.0);
        return;
    }

    std::wstring oldPath = renameTarget_;
    renameTarget_.clear();
    int ti = trackIndexForPath(oldPath);
    if (ti < 0) {
        setStatus(L"Track is no longer available", 3.0);
        return;
    }

    std::wstring ext = extensionOf(oldPath);
    std::wstring newName = entered;
    if (!ext.empty() && !endsWithNoCase(newName, L"." + ext)) newName += L"." + ext;
    std::wstring newPath = joinPath(directoryOf(oldPath), newName);

    if (newPath == oldPath) {
        setStatus(L"Name unchanged", 2.0);
        return;
    }
    if (!pathEquals(newPath, oldPath) && pathExists(newPath)) {
        setStatus(L"\"" + newName + L"\" already exists", 4.0);
        return;
    }

    bool wasLoaded = current == ti && audio.isLoaded();
    bool wasPlaying = wasLoaded && audio.isPlaying();
    double wasPosition = wasLoaded ? audio.position() : 0.0;
    if (wasLoaded) audio.close();

    if (!renamePath(oldPath, newPath)) {
        if (wasLoaded) {
            std::string error;
            if (audio.open(oldPath, &error)) {
                audio.seek(wasPosition);
                audio.setVolume(muted ? 0.0f : volume);
                if (wasPlaying) audio.play();
            }
        }
        setStatus(L"Could not rename " + fileNameOf(oldPath), 5.0);
        return;
    }

    std::wstring oldFileName = fileNameOf(oldPath);
    std::wstring newFileName = fileNameOf(newPath);
    std::wstring oldStem = oldFileName;
    std::wstring newStem = newFileName;
    size_t oldDot = oldStem.find_last_of(L'.');
    size_t newDot = newStem.find_last_of(L'.');
    if (oldDot != std::wstring::npos && oldDot > 0) oldStem = oldStem.substr(0, oldDot);
    if (newDot != std::wstring::npos && newDot > 0) newStem = newStem.substr(0, newDot);

    Track original = tracks[static_cast<size_t>(ti)];
    Track reloaded;
    if (loadTrack(newPath, &reloaded)) {
        // Tags are unchanged by the rename; only file-derived titles need the
        // new name. Keep the listening history that scanMusic does not fill in.
        reloaded.listened = original.listened;
        reloaded.playCount = original.playCount;
        reloaded.lastPlayed = original.lastPlayed;
        tracks[static_cast<size_t>(ti)] = reloaded;
    } else {
        Track& track = tracks[static_cast<size_t>(ti)];
        if (track.title == oldStem || track.title == oldFileName) track.title = newStem;
        track.path = newPath;
        track.ext = extensionOf(newPath);
    }

    std::map<std::wstring, ListenStat>::iterator it = stats_.find(pathKey(oldPath));
    if (it != stats_.end()) {
        ListenStat stat = it->second;
        stat.path = newPath;
        stats_.erase(it);
        stats_[pathKey(newPath)] = stat;
        statsDirty_ = true;
    }
    if (pathEquals(segmentPath_, oldPath)) segmentPath_ = newPath;
    if (pathEquals(segmentTargetPath_, oldPath)) segmentTargetPath_ = newPath;

    if (wasLoaded) {
        std::string error;
        if (audio.open(newPath, &error)) {
            audio.seek(wasPosition);
            audio.setVolume(muted ? 0.0f : volume);
            if (wasPlaying) audio.play();
            listenPos_ = audio.position();
        } else {
            setStatus(L"Renamed, but playback could not resume", 5.0);
            rebuildView(ti);
            return;
        }
    }

    rebuildView(ti);
    setStatus(L"Renamed to " + newName, 3.0);
}

bool App::segmentApplies() const {
    return segmentActive && current >= 0 && current < static_cast<int>(tracks.size()) &&
           pathEquals(tracks[static_cast<size_t>(current)].path, segmentPath_);
}

int App::trackIndexForPath(const std::wstring& path) const {
    for (size_t i = 0; i < tracks.size(); ++i)
        if (pathEquals(tracks[i].path, path)) return static_cast<int>(i);
    return -1;
}

void App::openSegmentEntry() {
    if (view.empty() || selected < 0 || selected >= static_cast<int>(view.size())) {
        setStatus(L"Select a track first", 2.5);
        return;
    }
    size_t ti = view[static_cast<size_t>(selected)];
    if (ti >= tracks.size()) return;

    segmentTargetPath_ = tracks[ti].path;
    enteringSegment = true;
    segmentStage = 0;
    segmentInput.clear();
    pendingSegmentStart_ = 0.0;
    searching = false;
    enteringUrl = false;
    showHelp = false;
    confirmDelete = false;
    ddPending_ = false;
    status.clear();
    statusTtl = 0.0;
}

void App::submitSegmentInput() {
    double value = 0.0;
    if (!parseTimestamp(segmentInput, &value)) {
        setStatus(L"Invalid timestamp (use ss, mm:ss or hh:mm:ss)", 4.0);
        return;
    }

    int ti = trackIndexForPath(segmentTargetPath_);
    if (ti < 0) {
        enteringSegment = false;
        segmentInput.clear();
        setStatus(L"Track is no longer available", 3.0);
        return;
    }
    double duration = tracks[static_cast<size_t>(ti)].duration;

    if (segmentStage == 0) {
        if (duration > 0.0 && value >= duration) {
            setStatus(L"Start is past the track length (" + formatTime(duration) + L")",
                      4.0);
            return;
        }
        pendingSegmentStart_ = value;
        segmentStage = 1;
        segmentInput.clear();
        return;
    }

    if (value <= pendingSegmentStart_) {
        setStatus(L"End must be after start", 3.0);
        return;
    }
    if (duration > 0.0 && value > duration) {
        setStatus(L"End is past the track length (" + formatTime(duration) + L")", 4.0);
        return;
    }

    enteringSegment = false;
    segmentInput.clear();

    if (current != ti || !audio.isLoaded()) playIndex(ti);
    if (current != ti) {
        segmentActive = false;
        segmentPath_.clear();
        return;
    }

    if (duration <= 0.0) duration = audio.duration();
    if (duration > 0.0 && value > duration) value = duration;
    if (duration > 0.0 && pendingSegmentStart_ >= duration) {
        segmentActive = false;
        segmentPath_.clear();
        setStatus(L"Start is past the end of the track", 3.0);
        return;
    }
    if (value <= pendingSegmentStart_) {
        segmentActive = false;
        segmentPath_.clear();
        setStatus(L"Segment is too short for this track", 3.0);
        return;
    }

    segmentActive = true;
    segmentPath_ = tracks[static_cast<size_t>(ti)].path;
    segmentStart = pendingSegmentStart_;
    segmentEnd = value;
    audio.seek(segmentStart);
    listenPos_ = audio.position();
    endHandled_ = false;
    audio.play();
    setStatus(L"Looping " + formatTime(segmentStart) + L" \u2192 " +
                  formatTime(segmentEnd) + L" (X clears)",
              5.0);
}

void App::clearSegment() {
    if (!segmentActive) {
        setStatus(L"No segment set", 2.0);
        return;
    }
    segmentActive = false;
    segmentPath_.clear();
    segmentStart = 0.0;
    segmentEnd = 0.0;
    setStatus(L"Segment loop cleared", 2.0);
}

void App::togglePlay() {
    if (current < 0 || !audio.isLoaded()) {
        playSelected();
        return;
    }
    if (audio.isPlaying()) {
        audio.pause();
    } else {
        if (segmentApplies()) {
            double pos = audio.position();
            if (audio.ended() || pos < segmentStart || pos >= segmentEnd) {
                audio.seek(segmentStart);
                listenPos_ = audio.position();
            }
        }
        audio.play();
    }
    endHandled_ = false;
}

void App::nextTrack(bool autoAdvance) {
    if (tracks.empty()) return;
    if (shuffle) {
        playIndex(randomTrack());
        return;
    }
    int next = current < 0 ? 0 : current + 1;
    if (next >= static_cast<int>(tracks.size())) {
        if (autoAdvance && repeat == kRepeatOff) {
            audio.pause();
            audio.seek(0.0);
            setStatus(L"End of playlist", 3.0);
            endHandled_ = true;
            return;
        }
        next = 0;
    }
    playIndex(next);
}

void App::prevTrack() {
    if (tracks.empty()) return;
    if (shuffle && history_.size() >= 2) {
        history_.pop_back();
        playIndex(history_.back());
        return;
    }
    int prev = current <= 0 ? static_cast<int>(tracks.size()) - 1 : current - 1;
    playIndex(prev);
}

void App::onTrackEnd() {
    if (repeat == kRepeatOne) {
        audio.seek(0.0);
        listenPos_ = 0.0;
        audio.play();
        endHandled_ = false;
        return;
    }
    if (shuffle) {
        playIndex(randomTrack());
        return;
    }
    if (current + 1 < static_cast<int>(tracks.size())) {
        playIndex(current + 1);
        return;
    }
    if (repeat == kRepeatAll) {
        playIndex(0);
        return;
    }
    audio.pause();
    audio.seek(0.0);
    listenPos_ = 0.0;
    setStatus(L"Playlist finished", 3.0);
}

void App::seekBy(double delta) {
    if (!audio.isLoaded()) return;
    double target = audio.position() + delta;
    if (segmentApplies()) {
        double upper = segmentEnd > segmentStart + 0.05 ? segmentEnd - 0.05 : segmentStart;
        target = clampd(target, segmentStart, upper);
    }
    audio.seek(target);
    listenPos_ = audio.position();
    endHandled_ = false;
    setStatus((delta >= 0 ? L"\u2192 " : L"\u2190 ") + formatTime(audio.position()), 0.9);
}

void App::changeVolume(float delta) {
    volume = static_cast<float>(clampd(volume + delta, 0.0, 1.0));
    muted = false;
    audio.setVolume(volume);
    int pct = static_cast<int>(volume * 100.0f + 0.5f);
    setStatus(L"Volume " + intToW(pct) + L"%", 1.0);
}

void App::toggleMute() {
    muted = !muted;
    audio.setVolume(muted ? 0.0f : volume);
    setStatus(muted ? L"Muted" : L"Unmuted", 1.2);
}

void App::toggleShuffle() {
    shuffle = !shuffle;
    setStatus(shuffle ? L"Shuffle on" : L"Shuffle off", 1.5);
}

void App::cycleRepeat() {
    repeat = static_cast<RepeatMode>((static_cast<int>(repeat) + 1) % 3);
    const wchar_t* names[3] = {L"Repeat off", L"Repeat all", L"Repeat one"};
    setStatus(names[repeat], 1.5);
}

void App::cycleSort(bool reverse) {
    if (reverse) {
        sortAscending = !sortAscending;
    } else {
        sortMode = static_cast<SortMode>((static_cast<int>(sortMode) + 1) % kSortCount);
        sortAscending = defaultSortAscending(sortMode);
    }
    rebuildView();
    setStatus(L"Sort: " + sortModeLabel(sortMode, sortAscending), 2.0);
}

void App::cyclePlaylist(bool reverse) {
    if (playlists.empty()) {
        setStatus(L"No downloaded playlists yet", 3.0);
        return;
    }

    int count = static_cast<int>(playlists.size());
    if (activePlaylist < -1) activePlaylist = -1;
    activePlaylist += reverse ? -1 : 1;
    if (activePlaylist < -1) activePlaylist = count - 1;
    if (activePlaylist >= count) activePlaylist = -1;

    rebuildView();
    if (activePlaylist >= 0)
        setStatus(L"Playlist: " + playlists[static_cast<size_t>(activePlaylist)].name, 3.0);
    else
        setStatus(L"Library: all tracks", 2.5);
}

int App::randomTrack() {
    if (tracks.size() <= 1) return current < 0 ? 0 : current;
    rngState_ ^= rngState_ << 13;
    rngState_ ^= rngState_ >> 17;
    rngState_ ^= rngState_ << 5;
    int idx = static_cast<int>(rngState_ % tracks.size());
    if (idx == current) idx = (idx + 1) % static_cast<int>(tracks.size());
    return idx;
}

void App::moveSelection(int delta) {
    if (view.empty()) return;
    selected += delta;
    if (selected < 0) selected = 0;
    if (selected >= static_cast<int>(view.size())) selected = static_cast<int>(view.size()) - 1;
    ensureVisible();
}

void App::updateSpectrum() {
    if (levels.size() != 40) levels.assign(40, 0.0f);
    float raw[40];
    audio.spectrum(raw, 40);
    for (int i = 0; i < 40; ++i) {
        float v = raw[i];
        if (v > levels[static_cast<size_t>(i)])
            levels[static_cast<size_t>(i)] = v;
        else
            levels[static_cast<size_t>(i)] *= 0.87f;
        if (levels[static_cast<size_t>(i)] < 0.004f) levels[static_cast<size_t>(i)] = 0.0f;
    }
}

// Converts real playback progress into listening time. Seeks and track
// changes reset the baseline instead of being counted as listening.
void App::accumulateListening() {
    if (current < 0 || current >= static_cast<int>(tracks.size()) || !audio.isLoaded()) {
        listenTrack_ = current;
        listenPos_ = 0.0;
        return;
    }

    double pos = audio.position();
    if (listenTrack_ != current || pos + 1.0 < listenPos_) {
        listenTrack_ = current;
        listenPos_ = pos;
        return;
    }

    if (audio.isPlaying()) {
        double delta = pos - listenPos_;
        if (delta > 0.0 && delta <= 5.0) {
            Track& t = tracks[static_cast<size_t>(current)];
            t.listened += delta;
            ListenStat& stat = stats_[pathKey(t.path)];
            stat.path = t.path;
            stat.seconds = t.listened;
            stat.plays = t.playCount;
            stat.lastPlayed = t.lastPlayed;
            statsDirty_ = true;
        }
    }
    listenPos_ = pos;
}

void App::notePlay(int trackIndex) {
    if (trackIndex < 0 || trackIndex >= static_cast<int>(tracks.size())) return;
    Track& t = tracks[static_cast<size_t>(trackIndex)];
    t.playCount += 1;
    t.lastPlayed = nowEpoch();

    ListenStat& stat = stats_[pathKey(t.path)];
    stat.path = t.path;
    stat.seconds = t.listened;
    stat.plays = t.playCount;
    stat.lastPlayed = t.lastPlayed;
    statsDirty_ = true;
}

void App::applyStats() {
    for (size_t i = 0; i < tracks.size(); ++i) {
        std::map<std::wstring, ListenStat>::const_iterator it =
            stats_.find(pathKey(tracks[i].path));
        if (it == stats_.end()) continue;
        tracks[i].listened = it->second.seconds;
        tracks[i].playCount = it->second.plays;
        tracks[i].lastPlayed = it->second.lastPlayed;
    }
}

void App::loadStats() {
    std::vector<ListenStat> list;
    if (!loadListenStats(statsPath(), list)) return;
    for (size_t i = 0; i < list.size(); ++i) stats_[pathKey(list[i].path)] = list[i];
}

void App::saveStats() {
    lastStatsSave_ = Clock::now();
    if (!persistConfig || !statsDirty_) {
        statsDirty_ = false;
        return;
    }

    std::vector<ListenStat> list;
    list.reserve(stats_.size());
    for (std::map<std::wstring, ListenStat>::const_iterator it = stats_.begin();
         it != stats_.end(); ++it)
        list.push_back(it->second);
    saveListenStats(statsPath(), list);
    statsDirty_ = false;
}

void App::setStatus(const std::wstring& text, double ttl) {
    status = text;
    statusAt = Clock::now();
    statusTtl = ttl;
}

void App::openUrlEntry() {
    if (download.busy()) {
        setStatus(L"Wait for the current download to finish", 3.0);
        return;
    }
    searching = false;
    enteringSegment = false;
    enteringUrl = true;
    urlInput.clear();
}

void App::submitUrl() {
    std::wstring url = trimW(urlInput);
    // Links copied from chat apps often arrive wrapped in quotes.
    if (url.size() >= 2 && ((url[0] == L'"' && url[url.size() - 1] == L'"') ||
                            (url[0] == L'\'' && url[url.size() - 1] == L'\'')))
        url = trimW(url.substr(1, url.size() - 2));
    if (url.empty()) {
        setStatus(L"Paste a YouTube link or playlist first", 3.0);
        return;
    }
    bool looksLikeLink = url.find(L"://") != std::wstring::npos ||
                         containsNoCase(url, L"youtu.be/") ||
                         containsNoCase(url, L"youtube.com/") ||
                         containsNoCase(url, L"spotify:");
    if (!looksLikeLink) {
        setStatus(L"Paste a full YouTube or Spotify link", 4.0);
        return;
    }
    if (download.busy()) {
        setStatus(L"A download is already running", 3.0);
        return;
    }

    bool spotifyLink = containsNoCase(url, L"open.spotify.com/") ||
                       containsNoCase(url, L"spotify:");
    bool spotifyPlaylist =
        spotifyLink && (containsNoCase(url, L"/playlist") ||
                        containsNoCase(url, L":playlist:") ||
                        containsNoCase(url, L"/album") ||
                        containsNoCase(url, L":album:"));
    if (spotifyLink && !spotifyPlaylist) {
        setStatus(L"Paste a Spotify playlist or album link", 5.0);
        return;
    }

    bool playlist = spotifyPlaylist || containsNoCase(url, L"list=") ||
                    containsNoCase(url, L"/playlist") ||
                    containsNoCase(url, L"/sets/");
    if (!download.start(url, downloadDir_, playlist, spotifyPlaylist)) {
        std::wstring err = download.errorText();
        download.reset();
        setStatus(err.empty() ? L"Could not start the download" : err, 8.0);
        return;
    }
    enteringUrl = false;
    urlInput.clear();
    if (spotifyPlaylist)
        setStatus(L"Downloading Spotify playlist ...", 2.5);
    else if (playlist)
        setStatus(L"Downloading playlist from YouTube ...", 2.5);
    else
        setStatus(L"Downloading audio from YouTube ...", 2.5);
}

void App::onDownloadFinished() {
    bool failed = download.phase() == kDownloadFailed;
    bool playlistDownload = download.isPlaylist();
    bool spotifyDownload = download.isSpotify();
    std::vector<std::wstring> files = download.resultPaths();
    std::wstring err = download.errorText();
    download.reset();

    if (failed) {
        setStatus(L"Download failed: " + (err.empty() ? L"unknown error" : err), 8.0);
        return;
    }
    if (files.empty()) {
        setStatus(L"Download finished but no audio files were reported", 8.0);
        return;
    }

    // All files from one playlist should share a folder. If they do, mark it
    // and remember it for the playlist section.
    std::wstring playlistDir;
    std::wstring playlistName;
    if (playlistDownload) {
        playlistDir = directoryOf(files[0]);
        for (size_t i = 1; i < files.size() && !playlistDir.empty(); ++i) {
            if (!pathEquals(directoryOf(files[i]), playlistDir)) playlistDir.clear();
        }
        // Never mark the library root itself as a playlist.
        if (pathEquals(playlistDir, folder)) playlistDir.clear();
        if (!playlistDir.empty()) {
            playlistName = fileNameOf(playlistDir);
            if (spotifyDownload) {
                std::wstring prefix = spotifyFolderPrefix();
                if (playlistName.compare(0, prefix.size(), prefix) == 0)
                    playlistName = trimW(playlistName.substr(prefix.size()));
            }
            if (playlistName.empty()) playlistName = fileNameOf(playlistDir);
            writePlaylistMarker(playlistDir, playlistName);
        }
    }

    rescan();

    std::vector<int> found;
    bool added = false;
    for (size_t i = 0; i < files.size(); ++i) {
        const std::wstring& file = files[i];
        int index = -1;
        for (size_t j = 0; j < tracks.size(); ++j) {
            if (pathEquals(tracks[j].path, file)) {
                index = static_cast<int>(j);
                break;
            }
        }
        if (index < 0) {
            std::wstring name = fileNameOf(file);
            for (size_t j = 0; j < tracks.size(); ++j) {
                if (pathEquals(fileNameOf(tracks[j].path), name)) {
                    index = static_cast<int>(j);
                    break;
                }
            }
        }
        // A custom --download-dir can live outside the scanned library, so add
        // the finished files directly when the rescan did not pick them up.
        if (index < 0 && pathExists(file)) {
            Track t;
            if (loadTrack(file, &t)) {
                std::map<std::wstring, ListenStat>::const_iterator it =
                    stats_.find(pathKey(t.path));
                if (it != stats_.end()) {
                    t.listened = it->second.seconds;
                    t.playCount = it->second.plays;
                    t.lastPlayed = it->second.lastPlayed;
                }
                tracks.push_back(t);
                index = static_cast<int>(tracks.size()) - 1;
                added = true;
            }
        }
        if (index < 0) continue;

        bool duplicate = false;
        for (size_t j = 0; j < found.size(); ++j)
            if (found[j] == index) duplicate = true;
        if (!duplicate) found.push_back(index);
    }

    if (playlistDownload) {
        activePlaylist = -1;
        if (!playlistDir.empty()) {
            for (size_t i = 0; i < playlists.size(); ++i) {
                if (pathEquals(playlists[i].path, playlistDir)) {
                    activePlaylist = static_cast<int>(i);
                    break;
                }
            }
        }
    }
    if (added || playlistDownload) rebuildView();

    if (found.empty()) {
        setStatus(playlistDownload
                      ? L"Playlist downloaded, but the files could not be added"
                      : L"Downloaded, but the file could not be added to the playlist",
                  8.0);
        return;
    }

    int first = found[0];
    playIndex(first);
    if (current != first) return;
    if (playlistDownload) {
        std::wstring name = activePlaylist >= 0
                                ? playlists[static_cast<size_t>(activePlaylist)].name
                                : playlistName;
        if (name.empty()) name = L"playlist";
        setStatus((spotifyDownload ? L"Imported Spotify playlist "
                                   : L"Imported playlist ") +
                      name + L" \u2014 " +
                      intToW(static_cast<long long>(found.size())) + L" tracks",
                  6.0);
    } else {
        setStatus(L"Playing " + tracks[static_cast<size_t>(first)].displayTitle() +
                      L" (downloaded)",
                  5.0);
    }
}

bool App::statusVisible() const {
    if (status.empty() || statusTtl <= 0.0) return false;
    return secondsSince(statusAt) < statusTtl;
}

const Track* App::currentTrack() const {
    if (current < 0 || current >= static_cast<int>(tracks.size())) return NULL;
    return &tracks[static_cast<size_t>(current)];
}

const Track* App::deleteTarget() const {
    if (deletePath.empty()) return NULL;
    for (size_t i = 0; i < tracks.size(); ++i)
        if (pathEquals(tracks[i].path, deletePath)) return &tracks[i];
    return NULL;
}

std::wstring App::clockText() const {
    int hour = 0;
    int minute = 0;
    localClock(&hour, &minute);
    return pad2(hour) + L":" + pad2(minute);
}

double App::totalDuration() const {
    double total = 0.0;
    for (size_t i = 0; i < tracks.size(); ++i) total += tracks[i].duration;
    return total;
}

double App::limitRemaining() const {
    if (timerSeconds_ <= 0) return -1.0;
    double left = static_cast<double>(timerSeconds_) - secondsSince(sessionStart_);
    return left > 0.0 ? left : 0.0;
}

// ------------------------------------------------------------------ input ---

void App::handleInput(const InputEvent& ev) {
    if (ev.type == InputEvent::Resize) {
        ddPending_ = false;
        return;
    }
    if (ev.type == InputEvent::Mouse) {
        ddPending_ = false;
        handleMouse(ev);
        return;
    }
    handleKey(ev);
}

void App::handleKey(const InputEvent& ev) {
    int vk = ev.key;
    wchar_t ch = ev.ch;
    bool ctrl = ev.ctrl;
    wchar_t lower = static_cast<wchar_t>(towlower(static_cast<wint_t>(ch)));

    if (ctrl && (ch == 3 || vk == L'C')) {
        quit_ = true;
        return;
    }

    // "re" is a two-key shortcut, like "dd" for delete. Any other key ends the
    // sequence; the R key still cycles repeat when it is not followed by E.
    if (!ctrl && lower != L'r' && lower != L'e') {
        renamePending_ = false;
        renameArmed_ = false;
    }

    bool ddKey = !ctrl && lower == L'd';
    if (!ddKey) ddPending_ = false;

    if (confirmDelete) {
        if (lower == L'y' || vk == L'Y' || vk == L'y')
            deleteConfirmedTrack();
        else if (lower == L'n' || vk == L'N' || vk == L'n' || vk == VK_ESCAPE) {
            confirmDelete = false;
            deletePath.clear();
            setStatus(L"Delete cancelled", 1.5);
        }
        return;
    }

    if (renaming) {
        ddPending_ = false;
        if (vk == VK_ESCAPE) {
            renaming = false;
            renameInput.clear();
            setStatus(L"Rename cancelled", 1.5);
            return;
        }
        if (vk == VK_RETURN) {
            submitRenameInput();
            return;
        }
        if (vk == VK_BACK) {
            if (!renameInput.empty()) renameInput.erase(renameInput.size() - 1);
            return;
        }
        if (ctrl && (ch == 22 || vk == L'V')) {
            std::wstring paste = clipboardText();
            if (!paste.empty() && renameInput.size() + paste.size() < 260)
                renameInput += paste;
            return;
        }
        if (ch >= 32 && ch != 127 && renameInput.size() < 255) renameInput += ch;
        return;
    }

    if (enteringSegment) {
        ddPending_ = false;
        if (vk == VK_ESCAPE) {
            enteringSegment = false;
            segmentInput.clear();
            setStatus(L"Segment entry cancelled", 1.5);
            return;
        }
        if (vk == VK_RETURN) {
            submitSegmentInput();
            return;
        }
        if (vk == VK_BACK) {
            if (!segmentInput.empty()) segmentInput.erase(segmentInput.size() - 1);
            return;
        }
        if ((ch >= L'0' && ch <= L'9') || ch == L':' || ch == L'.') {
            if (segmentInput.size() < 20) segmentInput += ch;
        }
        return;
    }

    if (showHelp) {
        ddPending_ = false;
        showHelp = false;
        return;
    }

    if (enteringUrl) {
        ddPending_ = false;
        if (vk == VK_ESCAPE) {
            enteringUrl = false;
            urlInput.clear();
            return;
        }
        if (vk == VK_RETURN) {
            submitUrl();
            return;
        }
        if (vk == VK_BACK) {
            if (!urlInput.empty()) urlInput.erase(urlInput.size() - 1);
            return;
        }
        if (ctrl && (ch == 22 || vk == L'V')) {
            std::wstring paste = clipboardText();
            if (!paste.empty() && urlInput.find(paste) == std::wstring::npos &&
                urlInput.size() + paste.size() < 2048)
                urlInput += paste;
            return;
        }
        if (ch >= 32 && ch != 127 && urlInput.size() < 2048) urlInput += ch;
        return;
    }

    if (searching) {
        ddPending_ = false;
        if (vk == VK_ESCAPE) {
            searching = false;
            query.clear();
            rebuildView();
            return;
        }
        if (vk == VK_RETURN) {
            searching = false;
            return;
        }
        if (vk == VK_BACK) {
            if (!query.empty()) query.erase(query.size() - 1);
            rebuildView();
            return;
        }
        if (vk == VK_UP) {
            moveSelection(-1);
            return;
        }
        if (vk == VK_DOWN) {
            moveSelection(1);
            return;
        }
        if (vk == VK_PRIOR) {
            moveSelection(-8);
            return;
        }
        if (vk == VK_NEXT) {
            moveSelection(8);
            return;
        }
        if (ch >= 32 && ch != 127) {
            query += ch;
            rebuildView();
        }
        return;
    }

    if (renamePending_ && !ctrl && lower == L'e' &&
        secondsSince(renameAt_) <= 1.5) {
        renamePending_ = false;
        if (renameArmed_) repeat = renameSavedRepeat_;
        renameArmed_ = false;
        openRenameEntry();
        return;
    }

    if (vk == VK_ESCAPE) {
        if (!query.empty()) {
            query.clear();
            rebuildView();
        }
        return;
    }

    if (ddKey) {
        if (view.empty() || selected < 0 || selected >= static_cast<int>(view.size())) {
            ddPending_ = false;
            setStatus(L"No track selected", 2.0);
            return;
        }
        if (ddPending_ && secondsSince(ddAt_) <= 1.5) {
            ddPending_ = false;
            openDeleteConfirm();
        } else {
            ddPending_ = true;
            ddAt_ = Clock::now();
            setStatus(L"Press d again to delete selected track", 1.5);
        }
        return;
    }
    if (vk == VK_DELETE) {
        openDeleteConfirm();
        return;
    }

    if (lower == L'q') {
        quit_ = true;
        return;
    }
    if (lower == L'?' || vk == VK_F1) {
        showHelp = true;
        return;
    }
    if (lower == L'/') {
        searching = true;
        return;
    }
    if (lower == L'u') {
        openUrlEntry();
        return;
    }
    if (lower == L'c') {
        openSegmentEntry();
        return;
    }
    if (lower == L'x') {
        clearSegment();
        return;
    }
    if (ch == L' ') {
        togglePlay();
        return;
    }
    if (vk == VK_RETURN) {
        if (view.empty()) return;
        if (current >= 0 && static_cast<int>(view[selected]) == current)
            togglePlay();
        else
            playSelected();
        return;
    }

    if (vk == VK_UP || lower == L'k') {
        moveSelection(-1);
        return;
    }
    if (vk == VK_DOWN || lower == L'j') {
        moveSelection(1);
        return;
    }
    if (vk == VK_PRIOR) {
        moveSelection(-8);
        return;
    }
    if (vk == VK_NEXT) {
        moveSelection(8);
        return;
    }
    if (vk == VK_HOME) {
        selected = 0;
        ensureVisible();
        return;
    }
    if (vk == VK_END) {
        if (!view.empty()) selected = static_cast<int>(view.size()) - 1;
        ensureVisible();
        return;
    }

    if (vk == VK_LEFT || lower == L'h') {
        seekBy(ev.shift ? -30.0 : -5.0);
        return;
    }
    if (vk == VK_RIGHT || lower == L'l') {
        seekBy(ev.shift ? 30.0 : 5.0);
        return;
    }

    if (lower == L'n' || ch == L']' || vk == VK_MEDIA_NEXT_TRACK) {
        nextTrack(false);
        return;
    }
    if (lower == L'p' || ch == L'[' || vk == VK_MEDIA_PREV_TRACK) {
        prevTrack();
        return;
    }
    if (vk == VK_MEDIA_PLAY_PAUSE) {
        togglePlay();
        return;
    }

    if (lower == L's') {
        toggleShuffle();
        return;
    }
    if (lower == L'r') {
        if (!renamePending_ || secondsSince(renameAt_) > 1.5) {
            renameSavedRepeat_ = repeat;
            renameArmed_ = true;
        }
        renamePending_ = true;
        renameAt_ = Clock::now();
        cycleRepeat();
        return;
    }
    if (lower == L't') {
        cycleSort(ev.shift || ch == L'T');
        return;
    }
    if (lower == L'b') {
        cyclePlaylist(ev.shift || ch == L'B');
        return;
    }
    if (lower == L'm') {
        toggleMute();
        return;
    }
    if (ch == L'+' || ch == L'=') {
        changeVolume(0.05f);
        return;
    }
    if (ch == L'-' || ch == L'_') {
        changeVolume(-0.05f);
        return;
    }
    if (vk == VK_F5) {
        rescan();
        setStatus(L"Rescanned \u2014 " + intToW(static_cast<long long>(tracks.size())) +
                      L" tracks",
                  2.5);
        return;
    }
}

void App::handleMouse(const InputEvent& ev) {
    if (confirmDelete || enteringSegment || renaming) return;
    if (showHelp) {
        if (ev.button != 0) showHelp = false;
        return;
    }

    if (ev.type != InputEvent::Mouse) return;

    if (ev.wheel != 0) {
        if (layout.list.contains(ev.mx, ev.my) || layout.playlist.contains(ev.mx, ev.my))
            moveSelection(-ev.wheel * 3);
        return;
    }
    if (ev.button != 1) return;

    if (layout.list.contains(ev.mx, ev.my)) {
        int row = ev.my - layout.list.y;
        int vi = scroll + row;
        if (vi >= 0 && vi < static_cast<int>(view.size())) {
            selected = vi;
            ensureVisible();
            if (ev.doubleClick) playSelected();
        }
        return;
    }

    if (layout.progress.contains(ev.mx, ev.my) && audio.isLoaded() &&
        audio.duration() > 0.0) {
        double frac = static_cast<double>(ev.mx - layout.progress.x) /
                      (layout.progress.w > 1 ? layout.progress.w - 1 : 1);
        double target = frac * audio.duration();
        if (segmentApplies()) {
            double upper =
                segmentEnd > segmentStart + 0.05 ? segmentEnd - 0.05 : segmentStart;
            target = clampd(target, segmentStart, upper);
        }
        audio.seek(target);
        listenPos_ = audio.position();
        endHandled_ = false;
        return;
    }

    if (layout.volume.contains(ev.mx, ev.my)) {
        double frac = static_cast<double>(ev.mx - layout.volume.x) /
                      (layout.volume.w > 1 ? layout.volume.w - 1 : 1);
        volume = static_cast<float>(clampd(frac, 0.0, 1.0));
        muted = false;
        audio.setVolume(volume);
        return;
    }
}

// ----------------------------------------------------------------- config ---

std::wstring App::dataDirectory() const {
#ifdef _WIN32
    std::wstring base = environmentVariable(L"APPDATA");
    if (base.empty()) base = currentDirectory();
    std::wstring dir = joinPath(base, L"MiniTune");
#else
    std::wstring base = environmentVariable(L"XDG_CONFIG_HOME");
    if (base.empty()) {
        std::wstring home = environmentVariable(L"HOME");
        if (home.empty()) home = currentDirectory();
        base = joinPath(home, L".config");
    }
    std::wstring dir = joinPath(base, L"MiniTune");
#endif
    makeDirectories(dir);
    return dir;
}

std::wstring App::configPath() const { return joinPath(dataDirectory(), L"config.ini"); }

std::wstring App::statsPath() const { return joinPath(dataDirectory(), L"listening.dat"); }

std::wstring App::cooldownPath() const { return joinPath(dataDirectory(), L"cooldown.dat"); }

bool App::checkCooldown() {
    double deadline = 0.0;
    if (!readEpochFile(cooldownPath(), &deadline)) {
        if (pathExists(cooldownPath())) removeFile(cooldownPath());
        return false;
    }

    double now = nowEpoch();
    if (deadline > now + 0.5) {
        cooldownBlocked = true;
        exitMessage = L"MiniTune is cooling down. Try again in " +
                      formatCountdown(deadline - now) + L".";
        return true;
    }

    removeFile(cooldownPath());
    return false;
}

void App::beginCooldown() {
    timeLimitHit = true;
    if (cooldownSeconds_ > 0) {
        writeEpochFile(cooldownPath(),
                       nowEpoch() + static_cast<double>(cooldownSeconds_));
        exitMessage = L"Time limit reached. Cooling down for " +
                      formatCountdown(cooldownSeconds_) + L".";
    } else {
        removeFile(cooldownPath());
        exitMessage = L"Time limit reached.";
    }
    quit_ = true;
}

void App::loadConfig() {
    FILE* f = wfopenW(configPath().c_str(), L"r");
    if (!f) return;
    wchar_t line[512];
    while (fgetws(line, 512, f)) {
        std::wstring s = trimW(line);
        size_t eq = s.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring key = trimW(s.substr(0, eq));
        std::wstring value = trimW(s.substr(eq + 1));
        long v = wcstol(value.c_str(), NULL, 10);
        if (key == L"volume")
            volume = static_cast<float>(clampd(v / 100.0, 0.0, 1.0));
        else if (key == L"repeat")
            repeat = static_cast<RepeatMode>(clampi(static_cast<int>(v), 0, 2));
        else if (key == L"shuffle")
            shuffle = (v != 0);
        else if (key == L"sort")
            sortMode = static_cast<SortMode>(clampi(static_cast<int>(v), 0, kSortCount - 1));
        else if (key == L"sortasc")
            sortAscending = (v != 0);
        else if (key == L"timer_seconds")
            timerSeconds_ = clampi(static_cast<int>(v), 0, 7 * 24 * 3600);
        else if (key == L"cooldown_seconds")
            cooldownSeconds_ = clampi(static_cast<int>(v), 0, 7 * 24 * 3600);
    }
    std::fclose(f);
}

void App::saveConfig() {
    FILE* f = wfopenW(configPath().c_str(), L"w");
    if (!f) return;
    int pct = static_cast<int>(volume * 100.0f + 0.5f);
    fwprintf(f,
             L"volume=%d\nrepeat=%d\nshuffle=%d\nsort=%d\nsortasc=%d\n"
             L"timer_seconds=%d\ncooldown_seconds=%d\n",
             pct, static_cast<int>(repeat), shuffle ? 1 : 0,
             static_cast<int>(sortMode), sortAscending ? 1 : 0, timerSeconds_,
             cooldownSeconds_);
    std::fclose(f);
}

}  // namespace mt



