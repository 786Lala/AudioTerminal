#include "app.h"

#include <cstdio>
#include <cwchar>
#include <cstdlib>

namespace mt {

namespace {

double secondsSince(const Clock::time_point& tp) {
    return std::chrono::duration<double>(Clock::now() - tp).count();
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

App::App()
    : selected(0),
      current(-1),
      scroll(0),
      shuffle(false),
      repeat(kRepeatAll),
      volume(0.72f),
      muted(false),
      searching(false),
      enteringUrl(false),
      showHelp(false),
      statusTtl(0.0),
      silentMode(false),
      persistConfig(true),
      quit_(false),
      endHandled_(false),
      colorEnabled_(true),
      rngState_(1) {
    levels.assign(40, 0.0f);
}

App::~App() {}

bool App::init(const Options& options) {
    folder = options.folder;
    downloadDir_ = options.downloadDir.empty() ? folder : options.downloadDir;
    ytDlp_ = options.ytDlp;
    download.setTool(ytDlp_);
    colorEnabled_ = options.color;
    persistConfig = options.saveConfig;
    rngState_ = (tickCount() * 2654435761u) | 1u;

    if (options.loadConfig) loadConfig();
    if (options.volume >= 0.0f) volume = static_cast<float>(clampd(options.volume, 0.0, 1.0));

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
    if (persistConfig) saveConfig();
    audio.shutdown();
}

void App::tick() {
    download.poll();
    if (download.finished()) onDownloadFinished();
    updateSpectrum();
    if (audio.isLoaded() && !audio.isPaused() && audio.ended() && !endHandled_) {
        endHandled_ = true;
        onTrackEnd();
    }
}

void App::draw(Canvas& canvas) {
    canvas.setMono(!colorEnabled_);
    computeLayout(layout, canvas.width(), canvas.height(),
                  searching || !query.empty() || enteringUrl || download.busy());
    ensureVisible();
    renderApp(canvas, *this);
}

// ---------------------------------------------------------------- library ---

void App::rescan() {
    // Keep pointing at the same files across a rescan: indices shift when
    // tracks are added or removed.
    std::wstring keepCurrent;
    std::wstring keepSelected;
    if (current >= 0 && current < static_cast<int>(tracks.size()))
        keepCurrent = tracks[static_cast<size_t>(current)].path;
    if (selected >= 0 && selected < static_cast<int>(view.size()) &&
        view[static_cast<size_t>(selected)] < tracks.size())
        keepSelected = tracks[view[static_cast<size_t>(selected)]].path;

    scanError.clear();
    scanMusic(folder, tracks, &scanError);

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

    view.clear();
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (query.empty()) {
            view.push_back(i);
            continue;
        }
        const Track& t = tracks[i];
        if (containsNoCase(t.displayTitle(), query) || containsNoCase(t.displayArtist(), query) ||
            containsNoCase(t.album, query))
            view.push_back(i);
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

    current = trackIndex;
    endHandled_ = false;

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

void App::togglePlay() {
    if (current < 0 || !audio.isLoaded()) {
        playSelected();
        return;
    }
    if (audio.isPlaying()) {
        audio.pause();
    } else {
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
    setStatus(L"Playlist finished", 3.0);
}

void App::seekBy(double delta) {
    if (!audio.isLoaded()) return;
    audio.seekBy(delta);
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
        setStatus(L"Paste a YouTube link first", 3.0);
        return;
    }
    bool looksLikeLink = url.find(L"://") != std::wstring::npos ||
                         containsNoCase(url, L"youtu.be/") ||
                         containsNoCase(url, L"youtube.com/");
    if (!looksLikeLink) {
        setStatus(L"Paste a full YouTube link", 4.0);
        return;
    }
    if (download.busy()) {
        setStatus(L"A download is already running", 3.0);
        return;
    }

    if (!download.start(url, downloadDir_)) {
        std::wstring err = download.errorText();
        download.reset();
        setStatus(err.empty() ? L"Could not start the download" : err, 8.0);
        return;
    }
    enteringUrl = false;
    urlInput.clear();
    setStatus(L"Downloading audio from YouTube ...", 2.5);
}

void App::onDownloadFinished() {
    bool failed = download.phase() == kDownloadFailed;
    std::wstring file = download.resultPath();
    std::wstring err = download.errorText();
    download.reset();

    if (failed) {
        setStatus(L"Download failed: " + (err.empty() ? L"unknown error" : err), 8.0);
        return;
    }

    rescan();

    int index = -1;
    for (size_t i = 0; i < tracks.size(); ++i) {
        if (pathEquals(tracks[i].path, file)) {
            index = static_cast<int>(i);
            break;
        }
    }
    if (index < 0 && !file.empty()) {
        std::wstring name = fileNameOf(file);
        for (size_t i = 0; i < tracks.size(); ++i) {
            if (pathEquals(fileNameOf(tracks[i].path), name)) {
                index = static_cast<int>(i);
                break;
            }
        }
    }
    // A custom --download-dir can live outside the scanned library, so add
    // the finished file directly when the rescan did not pick it up.
    if (index < 0 && pathExists(file)) {
        Track t;
        if (loadTrack(file, &t)) {
            tracks.push_back(t);
            index = static_cast<int>(tracks.size()) - 1;
            rebuildView(index);
        }
    }
    if (index < 0) {
        setStatus(L"Downloaded, but the file could not be added to the playlist", 8.0);
        return;
    }

    playIndex(index);
    if (current == index)
        setStatus(L"Playing " + tracks[static_cast<size_t>(index)].displayTitle() +
                      L" (downloaded)",
                  5.0);
}

bool App::statusVisible() const {
    if (status.empty() || statusTtl <= 0.0) return false;
    return secondsSince(statusAt) < statusTtl;
}

const Track* App::currentTrack() const {
    if (current < 0 || current >= static_cast<int>(tracks.size())) return NULL;
    return &tracks[static_cast<size_t>(current)];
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

// ------------------------------------------------------------------ input ---

void App::handleInput(const InputEvent& ev) {
    if (ev.type == InputEvent::Resize) return;
    if (ev.type == InputEvent::Mouse) {
        handleMouse(ev);
        return;
    }
    handleKey(ev);
}

void App::handleKey(const InputEvent& ev) {
    int vk = ev.key;
    wchar_t ch = ev.ch;
    bool ctrl = ev.ctrl;

    if (ctrl && (ch == 3 || vk == L'C')) {
        quit_ = true;
        return;
    }

    if (showHelp) {
        showHelp = false;
        return;
    }

    if (enteringUrl) {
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

    if (vk == VK_ESCAPE) {
        if (!query.empty()) {
            query.clear();
            rebuildView();
        }
        return;
    }

    wchar_t lower = static_cast<wchar_t>(towlower(static_cast<wint_t>(ch)));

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
        cycleRepeat();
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
        audio.seek(frac * audio.duration());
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

std::wstring App::configPath() const {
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
    return joinPath(dir, L"config.ini");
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
    }
    std::fclose(f);
}

void App::saveConfig() {
    FILE* f = wfopenW(configPath().c_str(), L"w");
    if (!f) return;
    int pct = static_cast<int>(volume * 100.0f + 0.5f);
    fwprintf(f, L"volume=%d\nrepeat=%d\nshuffle=%d\n", pct, static_cast<int>(repeat),
             shuffle ? 1 : 0);
    std::fclose(f);
}

}  // namespace mt



