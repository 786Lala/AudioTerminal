// main.cpp - entry point, argument handling and the render loop.
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

#include "app.h"
#include "canvas.h"
#include "common.h"
#include "term.h"
#ifdef _WIN32
#include <shellapi.h>
#endif

using namespace mt;

namespace {

std::vector<std::wstring> commandLineArgs(int argc, char** argv) {
    std::vector<std::wstring> out;
    (void)argc;
    (void)argv;
#ifdef _WIN32
    int n = 0;
    LPWSTR* wide = ::CommandLineToArgvW(::GetCommandLineW(), &n);
    if (!wide) return out;
    for (int i = 0; i < n; ++i) out.push_back(std::wstring(wide[i]));
    ::LocalFree(wide);
#else
    for (int i = 0; argv && argv[i]; ++i) out.push_back(utf8ToWide(std::string(argv[i])));
#endif
    return out;
}

void printUsage() {
    const char* usage =
        "MiniTune - a terminal music player\n"
        "\n"
        "Usage: minitune [folder] [options]\n"
        "\n"
        "  folder            music folder to scan (default: ./music, else current dir)\n"
        "  --volume N        startup volume, 0-100 (percent) or 0.0-1.0\n"
        "  --download-dir D  folder for downloads (default: music folder)\n"
        "  --yt-dlp PATH     yt-dlp executable for YouTube downloads\n"
        "  --spotdl PATH     spotdl executable for Spotify playlists/albums\n"
        "  --no-color        monochrome output\n"
        "  --no-audio        silent mode (interface + clock, no sound device)\n"
        "  --no-config       ignore saved settings and listening history\n"
        "  --timer MIN       close after MIN minutes of use (0 disables)\n"
        "  --cooldown MIN    block startup for MIN minutes after the timer ends\n"
        "  --self-test       run the built-in smoke test and render sample frames\n"
        "  --snapshot [WxH]  render one frame to build/frame.txt and exit\n"
        "  --size WxH        frame size for --snapshot (default 122x40)\n"
        "  -h, --help        show this help\n"
        "  --version         show version\n"
        "\n"
        "Keys: SPACE play/pause, ENTER play, UP/DOWN select, N/P next/prev,\n"
        "      LEFT/RIGHT seek, +/- volume, S shuffle, R repeat, T sort,\n"
        "      B playlists, / filter, dd delete, re rename, U download\n"
        "      YouTube/Spotify link or playlist, ? help, Q quit.\n"
        "      The mouse works too.\n"
        "\n"
        "Supported formats: mp3, flac, wav, ogg.\n"
        "YouTube downloads need yt-dlp and ffmpeg (on PATH, next to the\n"
        "player, or in a tools/ folder).\n";
    std::fputs(usage, stdout);
}

bool parseVolume(const std::wstring& s, float* out) {
    wchar_t* end = NULL;
    double v = wcstod(s.c_str(), &end);
    if (end == s.c_str() || v != v) return false;
    if (v > 1.0) v /= 100.0;
    if (v < 0.0) v = 0.0;
    if (v > 1.0) v = 1.0;
    *out = static_cast<float>(v);
    return true;
}

// Duration for --timer/--cooldown. A bare number means minutes; `s`, `m` and
// `h` suffixes select seconds, minutes and hours.
bool parseDuration(const std::wstring& s, int* out) {
    std::wstring t = trimW(s);
    if (t.empty()) return false;

    double multiplier = 60.0;
    wchar_t last = t[t.size() - 1];
    if (last == L's' || last == L'S') {
        multiplier = 1.0;
        t.erase(t.size() - 1);
    } else if (last == L'm' || last == L'M') {
        multiplier = 60.0;
        t.erase(t.size() - 1);
    } else if (last == L'h' || last == L'H') {
        multiplier = 3600.0;
        t.erase(t.size() - 1);
    }

    t = trimW(t);
    if (t.empty()) return false;
    wchar_t* end = NULL;
    double value = wcstod(t.c_str(), &end);
    if (end == t.c_str() || end == NULL || *end != 0) return false;
    if (value != value || value < 0.0) return false;

    double seconds = value * multiplier;
    double cap = 7.0 * 24.0 * 3600.0;
    if (seconds > cap) seconds = cap;
    *out = static_cast<int>(seconds + 0.5);
    return true;
}

bool parseSize(const std::wstring& s, int* w, int* h) {
    std::wstring::size_type x = s.find_first_of(L"xX");
    if (x == std::wstring::npos || x == 0 || x + 1 >= s.size()) return false;
    long a = wcstol(s.substr(0, x).c_str(), NULL, 10);
    long b = wcstol(s.substr(x + 1).c_str(), NULL, 10);
    if (a < 1 || b < 1 || a > 1000 || b > 500) return false;
    *w = static_cast<int>(a);
    *h = static_cast<int>(b);
    return true;
}

void drawSplash(Canvas& c, const std::wstring& folder) {
    c.clear(Style(theme::text, theme::bg));
    int w = c.width();
    int h = c.height();
    if (w < 20 || h < 6) return;

    std::wstring brand = L"MINITUNE";
    int x = (w - static_cast<int>(brand.size())) / 2;
    for (size_t i = 0; i < brand.size(); ++i) {
        double t = brand.size() > 1 ? static_cast<double>(i) / (brand.size() - 1) : 0.0;
        c.set(x + static_cast<int>(i), h / 2 - 2, brand[i],
              Style(lerpColor(theme::accent, theme::accent3, t), theme::bg, true));
    }
    std::wstring sub = L"indexing your music";
    c.text((w - static_cast<int>(sub.size())) / 2, h / 2, sub,
           Style(theme::textDim, theme::bg));
    std::wstring path = elide(folder, w - 8);
    c.text((w - static_cast<int>(path.size())) / 2, h / 2 + 2, path,
           Style(theme::textFaint, theme::bg));
}

InputEvent makeKey(int vk, wchar_t ch) {
    InputEvent ev;
    ev.type = InputEvent::Key;
    ev.key = vk;
    if (ch == 0 && vk >= 32 && vk < 127) ch = static_cast<wchar_t>(vk);
    ev.ch = ch;
    return ev;
}

// ------------------------------------------------------------------ modes ---

std::wstring buildFile(const wchar_t* name) { return joinPath(L"build", name); }

void printFrame(const Canvas& canvas, const std::wstring& path) {
    std::wstring out;
    for (int y = 0; y < canvas.height(); ++y) {
        out += canvas.rowPlain(y);
        out += L"\n";
    }
    FILE* f = wfopenW(path.c_str(), L"wb");
    if (!f) return;
    std::string utf8 = wideToUtf8(out);
    std::fwrite(utf8.data(), 1, utf8.size(), f);
    std::fclose(f);
}

int runSnapshot(const Options& opt, int width, int height) {
    if (!isDirectory(opt.folder)) {
        std::fprintf(stderr, "folder not found\n");
        return 1;
    }
    makeDirectory(L"build");
    Options o = opt;
    o.loadConfig = false;
    o.saveConfig = false;
    o.ignoreCooldown = true;
    o.timerSeconds = 0;
    o.cooldownSeconds = 0;
    o.audio = false;  // a still frame never needs the sound device
    App app;
    app.init(o);
    Canvas canvas;
    canvas.resize(width, height);
    app.draw(canvas);
    printFrame(canvas, buildFile(L"frame.txt"));
    std::printf("tracks=%d snapshot=build/frame.txt size=%dx%d\n",
                static_cast<int>(app.tracks.size()), width, height);
    app.shutdown();
    return 0;
}

int runSelfTest(const Options& opt) {
#ifdef _WIN32
    ::SetConsoleOutputCP(CP_UTF8);
#endif
    makeDirectory(L"build");

    Options o = opt;
    o.loadConfig = false;
    o.saveConfig = false;
    o.color = false;
    o.ignoreCooldown = true;
    o.timerSeconds = 0;
    o.cooldownSeconds = 0;

    App app;
    app.init(o);

    std::printf("tracks: %d\n", static_cast<int>(app.tracks.size()));
    {
        std::wstring tool = YouTubeDownload::findTool();
        std::printf("yt-dlp: %s\n", tool.empty() ? "not found" : wideToUtf8(tool).c_str());
        std::wstring spotdl = YouTubeDownload::findSpotdl();
        std::printf("spotdl: %s\n",
                    spotdl.empty() ? "not found" : wideToUtf8(spotdl).c_str());
    }
    for (size_t i = 0; i < app.tracks.size() && i < 12; ++i) {
        const Track& t = app.tracks[i];
        std::printf("  %02d  %-32s  %-24s  %6.1fs\n", static_cast<int>(i + 1),
                    wideToUtf8(t.displayTitle()).c_str(),
                    wideToUtf8(t.displayArtist()).c_str(), t.duration);
    }
    bool ok = !app.tracks.empty();
    if (app.tracks.empty()) {
        std::printf("FAIL: no tracks found in %s\n", wideToUtf8(opt.folder).c_str());
        app.shutdown();
        return 1;
    }

    int parsed = 0;
    bool timerParse = parseDuration(L"5m", &parsed) && parsed == 300 &&
                      parseDuration(L"90s", &parsed) && parsed == 90 &&
                      parseDuration(L"1.5", &parsed) && parsed == 90 &&
                      parseDuration(L"2h", &parsed) && parsed == 7200 &&
                      !parseDuration(L"nope", &parsed);
    std::printf("timer parse: %s\n", timerParse ? "ok" : "FAILED");
    if (!timerParse) ok = false;

    // A marker file in a folder must be discovered as a downloadable playlist.
    {
        std::wstring root = buildFile(L"playlist-test");
        std::wstring dir = joinPath(root, L"My Playlist");
        makeDirectories(dir);
        std::wstring marker = joinPath(dir, L".minitune-playlist");
        FILE* f = wfopenW(marker.c_str(), L"wb");
        if (f) {
            std::fputs("My Playlist\n", f);
            std::fclose(f);
        }
        std::vector<Track> playlistTracks;
        std::vector<Playlist> foundPlaylists;
        std::wstring playlistError;
        scanMusic(root, playlistTracks, &playlistError, &foundPlaylists);
        bool playlistScan =
            foundPlaylists.size() == 1 && foundPlaylists[0].name == L"My Playlist";
        std::printf("playlist scan: %s\n", playlistScan ? "ok" : "FAILED");
        if (!playlistScan) ok = false;
        removeFile(marker);
    }

    Canvas canvas;
    canvas.resize(122, 40);

    // Frame 1: idle view.
    app.draw(canvas);
    printFrame(canvas, buildFile(L"frame1.txt"));

    // Play the first track and let it run for 1.6 s.
    InputEvent enter;
    enter.type = InputEvent::Key;
    enter.key = VK_RETURN;
    app.handleInput(enter);
    for (int i = 0; i < 160; ++i) {
        app.tick();
        sleepMs(10);
    }
    double pos = app.audio.position();
    std::printf("playing=%d position=%.2fs device=%d\n", app.audio.isPlaying() ? 1 : 0, pos,
                app.audio.hasDevice() ? 1 : 0);
    if (app.audio.hasDevice() && pos < 1.2) {
        std::printf("FAIL: playback did not advance\n");
        ok = false;
    }
    double peak = 0.0;
    for (size_t i = 0; i < app.levels.size(); ++i)
        if (app.levels[i] > peak) peak = app.levels[i];
    std::printf("spectrum peak=%.2f\n", peak);
    if (app.audio.hasDevice() && peak < 0.05) {
        std::printf("FAIL: visualizer has no signal\n");
        ok = false;
    }

    // Listening history should have accumulated while the track was playing.
    std::printf("listened=%.2fs plays=%d\n", app.tracks[0].listened,
                app.tracks[0].playCount);
    if (app.tracks[0].listened < 0.5 || app.tracks[0].playCount < 1) {
        std::printf("FAIL: listening time was not tracked\n");
        ok = false;
    }

    // The listening store must round-trip paths containing separators and tabs.
    {
        std::vector<ListenStat> written;
        ListenStat sample;
        sample.path = L"music\\track\tone\nname.mp3";
        sample.seconds = 125.0;
        sample.plays = 7;
        sample.lastPlayed = 1700000000.0;
        written.push_back(sample);

        std::wstring storeFile = buildFile(L"listen-test.dat");
        std::vector<ListenStat> read;
        bool saved = saveListenStats(storeFile, written);
        bool loaded = saved && loadListenStats(storeFile, read);
        bool same = loaded && read.size() == 1 && read[0].path == sample.path &&
                    read[0].seconds == sample.seconds && read[0].plays == sample.plays;
        std::printf("listen store: %s\n", same ? "ok" : "FAILED");
        if (!same) ok = false;
        removeFile(storeFile);
    }

    // T cycles the playlist ordering; four presses reach "most listened".
    for (int i = 0; i < 4; ++i) app.handleInput(makeKey(L't', 0));
    std::printf("sort: %s\n",
                wideToUtf8(sortModeLabel(app.sortMode, app.sortAscending)).c_str());
    if (app.sortMode != kSortListened) {
        std::printf("FAIL: sort mode did not cycle\n");
        ok = false;
    } else if (app.view.empty() || app.view[0] != 0) {
        std::printf("FAIL: most-listened order is wrong\n");
        ok = false;
    }

    // Frame 2: playing, with a live spectrum.
    {
        Canvas playingCanvas;
        playingCanvas.resize(122, 40);
        app.draw(playingCanvas);
        printFrame(playingCanvas, buildFile(L"frame2.txt"));
    }

    // Frames 5/6: the same state at a stacked and a small terminal size.
    for (int i = 0; i < 2; ++i) {
        Canvas small;
        small.resize(i == 0 ? 100 : 60, i == 0 ? 30 : 20);
        app.draw(small);
        printFrame(small, i == 0 ? buildFile(L"frame5.txt") : buildFile(L"frame6.txt"));
    }

    // Seek, pause, filter.
    InputEvent right;
    right.type = InputEvent::Key;
    right.key = VK_RIGHT;
    app.handleInput(right);
    app.tick();
    std::printf("after seek: %.2fs\n", app.audio.position());

    InputEvent space;
    space.type = InputEvent::Key;
    space.key = VK_SPACE;
    space.ch = L' ';
    app.handleInput(space);
    std::printf("paused=%d\n", app.audio.isPaused() ? 1 : 0);
    if (!app.audio.isPaused()) ok = false;

    // Search for part of the first title.
    std::wstring needle = app.tracks[0].displayTitle().substr(0, 2);
    app.handleInput(makeKey(L'/', 0));
    app.handleInput(makeKey(0, needle.empty() ? L'a' : needle[0]));
    for (size_t i = 1; i < needle.size(); ++i) app.handleInput(makeKey(0, needle[i]));
    std::printf("filter '%s' -> %d matches\n", wideToUtf8(needle).c_str(),
                static_cast<int>(app.view.size()));
    if (app.view.empty()) {
        std::printf("FAIL: filter returned nothing\n");
        ok = false;
    }

    Canvas searchCanvas;
    searchCanvas.resize(122, 40);
    app.draw(searchCanvas);
    printFrame(searchCanvas, buildFile(L"frame3.txt"));

    // Committed filter + paused state.
    InputEvent enter2;
    enter2.type = InputEvent::Key;
    enter2.key = VK_RETURN;
    app.handleInput(enter2);

    InputEvent esc;
    esc.type = InputEvent::Key;
    esc.key = VK_ESCAPE;
    app.handleInput(esc);
    if (!app.query.empty()) {
        std::printf("FAIL: escape did not clear filter\n");
        ok = false;
    }

    // Help overlay frame.
    app.handleInput(makeKey(L'?', 0));
    Canvas helpCanvas;
    helpCanvas.resize(122, 40);
    app.draw(helpCanvas);
    printFrame(helpCanvas, buildFile(L"frame4.txt"));
    app.handleInput(makeKey(L'?', 0));
    if (app.showHelp) {
        std::printf("FAIL: help did not toggle\n");
        ok = false;
    }

    // dd asks for confirmation; N must cancel without deleting the file.
    app.handleInput(makeKey(L'd', 0));
    app.handleInput(makeKey(L'd', 0));
    bool deleteAsked = app.confirmDelete && !app.deletePath.empty();
    std::wstring deletePath = app.deletePath;
    if (deleteAsked) {
        Canvas confirmCanvas;
        confirmCanvas.resize(122, 40);
        app.draw(confirmCanvas);
        printFrame(confirmCanvas, buildFile(L"frame-delete.txt"));
    }
    app.handleInput(makeKey(L'n', 0));
    bool deleteCancelled = !app.confirmDelete && app.deletePath.empty();
    bool fileStillThere = !deletePath.empty() && pathExists(deletePath);
    std::printf("delete confirm: %s\n",
                deleteAsked && deleteCancelled && fileStillThere ? "ok" : "FAILED");
    if (!deleteAsked || !deleteCancelled || !fileStillThere) ok = false;

    // The YouTube URL bar can be opened, typed into and cancelled offline.
    app.handleInput(makeKey(L'u', 0));
    bool urlEntry = app.enteringUrl;
    app.handleInput(makeKey(0, L'x'));
    app.handleInput(makeKey(VK_ESCAPE, 0));
    bool urlCleared = !app.enteringUrl && app.urlInput.empty();
    std::printf("url entry: %s\n", urlEntry && urlCleared ? "ok" : "FAILED");
    if (!urlEntry || !urlCleared) ok = false;

    // End of track: normal auto-advance, then repeat-one looping.
    if (app.audio.hasDevice()) {
        app.audio.play();
        app.audio.seek(app.audio.duration() - 0.10);
        for (int i = 0; i < 120 && app.current == 0; ++i) {
            app.tick();
        sleepMs(10);
        }
        std::printf("auto-advance: track %d\n", app.current + 1);
        if (app.current != 1) {
            std::printf("FAIL: playback did not advance to the next track\n");
            ok = false;
        }

        app.repeat = kRepeatOne;
        app.audio.seek(app.audio.duration() - 0.10);
        bool looped = false;
        for (int i = 0; i < 120; ++i) {
            app.tick();
        sleepMs(10);
            if (app.current == 1 && app.audio.position() < 0.6) {
                looped = true;
                break;
            }
        }
        std::printf("repeat-one: %s\n", looped ? "looped" : "did not loop");
        if (!looped) ok = false;
        app.repeat = kRepeatAll;
    }

    // Segment entry, timestamp parsing and A-B looping.
    {
        app.audio.pause();
        app.handleInput(makeKey(L'c', 0));
        bool segEntry = app.enteringSegment;
        const wchar_t* startText = L"0";
        for (const wchar_t* p = startText; *p; ++p) app.handleInput(makeKey(0, *p));
        app.handleInput(makeKey(VK_RETURN, 0));
        const wchar_t* endText = L"0.2";
        for (const wchar_t* p = endText; *p; ++p) app.handleInput(makeKey(0, *p));
        app.handleInput(makeKey(VK_RETURN, 0));

        bool segSet = app.segmentActive && app.segmentStart == 0.0 &&
                      app.segmentEnd > 0.19 && app.segmentEnd < 0.21;
        if (segSet) {
            double minPos = 999.0;
            double maxPos = 0.0;
            for (int i = 0; i < 40; ++i) {
                app.tick();
                sleepMs(20);
                double pos = app.audio.position();
                if (pos < minPos) minPos = pos;
                if (pos > maxPos) maxPos = pos;
            }
            bool looped = app.segmentActive && maxPos < 0.5 && minPos < 0.15;
            std::printf("segment loop: %s (%.2f-%.2f)\n", looped ? "ok" : "FAILED",
                        minPos, maxPos);
            if (!looped) ok = false;
        } else {
            std::printf("FAIL: segment entry did not set the loop\n");
            ok = false;
        }

        app.handleInput(makeKey(L'x', 0));
        if (app.segmentActive) {
            std::printf("FAIL: segment did not clear\n");
            ok = false;
        }
        app.audio.pause();
        if (!segEntry) {
            std::printf("FAIL: C did not open segment entry\n");
            ok = false;
        }
    }

    // Silent fallback sanity: no device still reports a duration and clock.
    if (!app.audio.hasDevice()) {
        std::printf("note: running without an audio device (silent mode)\n");
    }

    std::printf(ok ? "SELF-TEST PASSED\n" : "SELF-TEST FAILED\n");
    app.shutdown();
    return ok ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::wstring> args = commandLineArgs(argc, argv);

    Options opt;
    std::wstring folderArg;
    bool selfTest = false;
    bool snapshot = false;
    bool smoke = false;
    int snapW = 122, snapH = 40;
    bool badVolume = false;
    bool badTimer = false;
    bool badCooldown = false;

    for (size_t i = 1; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        if (a == L"-h" || a == L"--help") {
            printUsage();
            return 0;
        } else if (a == L"--version") {
            std::printf("MiniTune 1.0\n");
            return 0;
        } else if (a == L"--no-color") {
            opt.color = false;
        } else if (a == L"--no-audio") {
            opt.audio = false;
        } else if (a == L"--no-config") {
            opt.loadConfig = false;
            opt.saveConfig = false;
        } else if (a == L"--self-test") {
            selfTest = true;
        } else if (a == L"--smoke") {
            smoke = true;
        } else if (a == L"--snapshot") {
            snapshot = true;
            if (i + 1 < args.size() && parseSize(args[i + 1], &snapW, &snapH)) ++i;
        } else if (a == L"--size" && i + 1 < args.size()) {
            if (!parseSize(args[++i], &snapW, &snapH)) {
                std::fprintf(stderr, "invalid size (expected WxH)\n");
                return 2;
            }
        } else if (a == L"--volume" && i + 1 < args.size()) {
            badVolume = !parseVolume(args[++i], &opt.volume);
        } else if (a == L"--timer" || a == L"--limit") {
            if (i + 1 >= args.size() || !parseDuration(args[++i], &opt.timerSeconds))
                badTimer = true;
        } else if (a == L"--cooldown") {
            if (i + 1 >= args.size() || !parseDuration(args[++i], &opt.cooldownSeconds))
                badCooldown = true;
        } else if (a == L"--download-dir" && i + 1 < args.size()) {
            opt.downloadDir = args[++i];
        } else if (a == L"--yt-dlp" && i + 1 < args.size()) {
            opt.ytDlp = args[++i];
        } else if (a == L"--spotdl" && i + 1 < args.size()) {
            opt.spotdl = args[++i];
        } else if (!a.empty() && a[0] == L'-') {
            std::fprintf(stderr, "unknown option: %s\n", wideToUtf8(a).c_str());
            printUsage();
            return 2;
        } else {
            folderArg = a;
        }
    }
    if (badVolume) {
        std::fprintf(stderr, "invalid volume\n");
        return 2;
    }
    if (badTimer) {
        std::fprintf(stderr,
                     "invalid timer (use minutes, or a suffix such as 90s, 5m, 1h)\n");
        return 2;
    }
    if (badCooldown) {
        std::fprintf(stderr,
                     "invalid cooldown (use minutes, or a suffix such as 90s, 5m, 1h)\n");
        return 2;
    }

    if (folderArg.empty()) {
        if (isDirectory(L"music"))
            folderArg = L"music";
        else
            folderArg = currentDirectory();
    }
    opt.folder = absolutePath(folderArg);
    if (!opt.downloadDir.empty()) opt.downloadDir = absolutePath(opt.downloadDir);
    if (!opt.ytDlp.empty() && isRegularFile(opt.ytDlp)) opt.ytDlp = absolutePath(opt.ytDlp);
    if (!opt.spotdl.empty() && isRegularFile(opt.spotdl))
        opt.spotdl = absolutePath(opt.spotdl);

    if (selfTest) return runSelfTest(opt);
    if (snapshot) return runSnapshot(opt, snapW, snapH);

    Terminal term;
    if (!term.init(opt.color)) {
        std::fprintf(stderr,
                     "MiniTune needs an interactive terminal with ANSI support.\n"
                     "Run it directly in a terminal, not redirected or piped.\n");
        return 1;
    }

    // Show something while the library is indexed.
    {
        Canvas splash;
        splash.resize(term.cols(), term.rows());
        drawSplash(splash, opt.folder);
        term.present(splash);
    }

    App app;
    app.init(opt);

    if (app.blockedByCooldown()) {
        app.shutdown();
        term.shutdown();
        std::printf("%s\n", wideToUtf8(app.exitMessage).c_str());
        return 1;
    }

    Canvas canvas;
    canvas.resize(term.cols(), term.rows());
    std::vector<InputEvent> events;

    if (smoke) {
        // Drive the real console loop briefly: input polling, audio callback,
        // VT output and terminal restore all get exercised.
        InputEvent enter;
        enter.type = InputEvent::Key;
        enter.key = VK_RETURN;
        app.handleInput(enter);
        for (int i = 0; i < 80; ++i) {
            events.clear();
            term.poll(events);
            for (size_t j = 0; j < events.size(); ++j) app.handleInput(events[j]);
            app.tick();
            app.draw(canvas);
            term.present(canvas);
            sleepMs(16);
        }
        double pos = app.audio.position();
        bool hadDevice = app.audio.hasDevice();
        bool ok = !app.tracks.empty() && hadDevice && pos > 0.3;
        app.shutdown();
        term.shutdown();
        std::printf("SMOKE %s tracks=%d device=%d pos=%.2f\n", ok ? "OK" : "FAILED",
                    static_cast<int>(app.tracks.size()), hadDevice ? 1 : 0, pos);
        return ok ? 0 : 1;
    }

    auto nextFrame = Clock::now();

    while (!app.shouldQuit() && term.alive()) {
        events.clear();
        term.poll(events);
        for (size_t i = 0; i < events.size(); ++i) app.handleInput(events[i]);

        if (canvas.width() != term.cols() || canvas.height() != term.rows()) {
            canvas.resize(term.cols(), term.rows());
            term.invalidate();
        }

        app.tick();
        app.draw(canvas);
        term.present(canvas);

        nextFrame += std::chrono::milliseconds(33);
        Clock::time_point now = Clock::now();
        if (nextFrame > now) {
            long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(nextFrame - now)
                               .count();
            if (ms > 0) sleepMs(static_cast<int>(ms));
        } else {
            nextFrame = now;
        }
    }

    app.shutdown();
    term.shutdown();
    if (app.timeLimitReached() && !app.exitMessage.empty())
        std::printf("%s\n", wideToUtf8(app.exitMessage).c_str());
    return 0;
}






