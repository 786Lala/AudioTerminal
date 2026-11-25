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
#include <shellapi.h>

using namespace mt;

namespace {

std::vector<std::wstring> commandLineArgs() {
    std::vector<std::wstring> out;
    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (!argv) return out;
    for (int i = 0; i < argc; ++i) out.push_back(std::wstring(argv[i]));
    ::LocalFree(argv);
    return out;
}

std::wstring absolutePath(const std::wstring& p) {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = ::GetFullPathNameW(p.c_str(), MAX_PATH * 2, buf, NULL);
    if (n == 0 || n >= MAX_PATH * 2) return p;
    return std::wstring(buf, n);
}

void printUsage() {
    const char* usage =
        "MiniTune - a terminal music player\n"
        "\n"
        "Usage: minitune [folder] [options]\n"
        "\n"
        "  folder            music folder to scan (default: .\\music, else current dir)\n"
        "  --volume N        startup volume, 0-100 (percent) or 0.0-1.0\n"
        "  --no-color        monochrome output\n"
        "  --no-audio        silent mode (interface + clock, no sound device)\n"
        "  --no-config       ignore the saved settings file\n"
        "  --self-test       run the built-in smoke test and render sample frames\n"
        "  --snapshot [WxH]  render one frame to build/frame.txt and exit\n"
        "  --size WxH        frame size for --snapshot (default 122x40)\n"
        "  -h, --help        show this help\n"
        "  --version         show version\n"
        "\n"
        "Keys: SPACE play/pause, ENTER play, UP/DOWN select, N/P next/prev,\n"
        "      LEFT/RIGHT seek, +/- volume, S shuffle, R repeat, / filter,\n"
        "      ? help, Q quit.  The mouse works too.\n"
        "\n"
        "Supported formats: mp3, flac, wav, ogg.\n";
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
    ::CreateDirectoryW(L"build", NULL);
    Options o = opt;
    o.saveConfig = false;
    o.audio = false;  // a still frame never needs the sound device
    App app;
    app.init(o);
    Canvas canvas;
    canvas.resize(width, height);
    app.draw(canvas);
    printFrame(canvas, L"build\\frame.txt");
    std::printf("tracks=%d snapshot=build/frame.txt size=%dx%d\n",
                static_cast<int>(app.tracks.size()), width, height);
    app.shutdown();
    return 0;
}

int runSelfTest(const Options& opt) {
    ::SetConsoleOutputCP(CP_UTF8);
    ::CreateDirectoryW(L"build", NULL);

    Options o = opt;
    o.loadConfig = false;
    o.saveConfig = false;
    o.color = false;

    App app;
    app.init(o);

    std::printf("tracks: %d\n", static_cast<int>(app.tracks.size()));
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

    Canvas canvas;
    canvas.resize(122, 40);

    // Frame 1: idle view.
    app.draw(canvas);
    printFrame(canvas, L"build\\frame1.txt");

    // Play the first track and let it run for 1.6 s.
    InputEvent enter;
    enter.type = InputEvent::Key;
    enter.key = VK_RETURN;
    app.handleInput(enter);
    for (int i = 0; i < 160; ++i) {
        app.tick();
        ::Sleep(10);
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

    // Frame 2: playing, with a live spectrum.
    {
        Canvas playingCanvas;
        playingCanvas.resize(122, 40);
        app.draw(playingCanvas);
        printFrame(playingCanvas, L"build\\frame2.txt");
    }

    // Frames 5/6: the same state at a stacked and a small terminal size.
    for (int i = 0; i < 2; ++i) {
        Canvas small;
        small.resize(i == 0 ? 100 : 60, i == 0 ? 30 : 20);
        app.draw(small);
        printFrame(small, i == 0 ? L"build\\frame5.txt" : L"build\\frame6.txt");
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
    printFrame(searchCanvas, L"build\\frame3.txt");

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
    printFrame(helpCanvas, L"build\\frame4.txt");
    app.handleInput(makeKey(L'?', 0));
    if (app.showHelp) {
        std::printf("FAIL: help did not toggle\n");
        ok = false;
    }

    // End of track: normal auto-advance, then repeat-one looping.
    if (app.audio.hasDevice()) {
        app.audio.play();
        app.audio.seek(app.audio.duration() - 0.10);
        for (int i = 0; i < 120 && app.current == 0; ++i) {
            app.tick();
            ::Sleep(10);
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
            ::Sleep(10);
            if (app.current == 1 && app.audio.position() < 0.6) {
                looped = true;
                break;
            }
        }
        std::printf("repeat-one: %s\n", looped ? "looped" : "did not loop");
        if (!looped) ok = false;
        app.repeat = kRepeatAll;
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

int main() {
    std::vector<std::wstring> args = commandLineArgs();

    Options opt;
    std::wstring folderArg;
    bool selfTest = false;
    bool snapshot = false;
    bool smoke = false;
    int snapW = 122, snapH = 40;
    bool badVolume = false;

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

    if (folderArg.empty()) {
        if (isDirectory(L"music"))
            folderArg = L"music";
        else {
            wchar_t cwd[MAX_PATH];
            DWORD n = ::GetCurrentDirectoryW(MAX_PATH, cwd);
            folderArg = n > 0 ? std::wstring(cwd, n) : std::wstring(L".");
        }
    }
    opt.folder = absolutePath(folderArg);

    if (selfTest) return runSelfTest(opt);
    if (snapshot) return runSnapshot(opt, snapW, snapH);

    Terminal term;
    if (!term.init(opt.color)) {
        std::fprintf(stderr,
                     "MiniTune needs an interactive console with ANSI support.\n"
                     "Run it in Windows Terminal or PowerShell (not redirected/piped).\n");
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
            ::Sleep(16);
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
            if (ms > 0) ::Sleep(static_cast<DWORD>(ms));
        } else {
            nextFrame = now;
        }
    }

    app.shutdown();
    term.shutdown();
    return 0;
}






