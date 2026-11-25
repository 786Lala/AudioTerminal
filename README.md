# MiniTune

A music player for the Windows terminal: a full-screen playlist, a live
spectrum visualizer, mouse support and real audio playback, all in one small
C++ executable with no external runtime dependencies.

```
 ♪ MINITUNE v1.0   · D:\Music                                                                         01:42 TOTAL  03:38
┌─ PLAYLIST ───────────────────────────────────────────── 4 TRACKS ┐ ┌─ NOW PLAYING ──────────────────────────────── WAV ┐
│▏▶ 01 Neon Drift                            Aurora Field    00:23 │ │ ▶ PLAYING                                   1 / 4 │
│   02 Paper Sky                             Kite Machine    00:21 │ │                                                   │
│   03 Slow Signals                          Night Transit   00:33 │ │ Neon Drift                                        │
│   04 Amber Hours                           Velvet Static   00:25 │ │ Aurora Field                                      │
│                                                                  │ │                                                   │
│                                                                  │ │ UP NEXT Paper Sky · Kite Machine                  │
│                                                                  │ │                                                   │
│                                                                  │ │                                                   │
│                                                                  │ │                                                   │
│                                                                  │ │                                                   │
│                                                                  │ │                                                   │
│                                                                  │ │                          ▄                        │
│                                                                  │ │                          █                        │
│                                                                  │ │                          █                        │
│                                                                  │ │                ▆▃        ██                       │
│                                                                  │ │               ▅██ █▄   ▄ ██                       │
│                                                                  │ │              ▃███▃██   █▇██                       │
│                                                                  │ │              ███████   ████                       │
│                                                                  │ │              ███████  ▅████   ▅                   │
│                                                                  │ │              ███████  █████   █                   │
│                                                                  │ │        ▂   ▄▄███████  █████   █                   │
│                                                                  │ │      ▂▆█▆  █████████▁▁█████   █                   │
│                                                                  │ │     ▆████▄█████████████████   █                   │
│                                                                  │ │     ███████████████████████   █                   │
│                                                                  │ │     ███████████████████████   █                   │
│                                                                  │ │     ███████████████████████   █  █                │
│                                                                  │ │     ███████████████████████ ▂ █  █                │
│                                                                  │ │     ███████████████████████ █ █  █                │
│                                                                  │ │     ███████████████████████ █ █  █                │
│                                                                  │ │ ▁▁▁▁███████████████████████▁█▁█▂▁█▁▁▂▂▁▁▁▁▁▁▁▁▁▁▁ │
│                                                                  │ │                                                   │
│                                                                  │ │ 00:03                                       00:23 │
│                                                                  │ │ ██████─────────────────────────────────────────── │
│                                                                  │ │                                                   │
│                                                                  │ │ REPEAT ALL  SHUFFLE OFF                           │
└──────────────────────────────────────────────────────────────────┘ └───────────────────────────────────────────────────┘
 ▶ PLAYING     VOL ███████░░░  72%                                                         REPEAT ALL     4 TRACKS  03:38
 SPACE play/pause  ←→ seek  ↑↓ select  ENTER play  N/P track  +/- volume  S shuffle  R repeat  / filter  ? help  Q quit
```

## Requirements

- Windows 10 or newer (the UI uses VT escape sequences, so it needs a console
  that supports them - Windows Terminal, PowerShell or cmd).
- To build: a MinGW GCC with C++14 support. Tested with **MinGW.org GCC 6.3.0
  (32-bit)**. MSVC is not supported by the Makefile, but the sources only use
  Win32 plus standard C++14.

Nothing else is required at runtime: audio decoding is handled by the vendored
`vendor/miniaudio.h`, and the executable is linked with static libgcc/libstdc++.

## Build

```bat
build.bat
```

or, with MinGW make:

```bat
mingw32-make
```

Both produce `build\minitune.exe`. A clean build takes about a minute; the
4 MB miniaudio header is compiled once into `build\obj\miniaudio_impl.o` and
reused.

## Run

```bat
build\minitune.exe
```

With no arguments it scans `.\music` if that folder exists, otherwise the
current directory (recursively, up to 7 levels). You can also point it at any
folder:

```bat
build\minitune.exe "D:\Music"
```

### Options

| Option | Meaning |
| --- | --- |
| `folder` | Music folder to scan |
| `--volume N` | Start volume: `0`-`100` percent or `0.0`-`1.0` |
| `--no-color` | Monochrome rendering |
| `--no-audio` | Silent mode: the player runs on a clock without a device |
| `--no-config` | Do not read or write the saved settings file |
| `--snapshot [WxH]` | Render one frame to `build\frame.txt` and exit |
| `--size WxH` | Frame size for `--snapshot` (default `122x40`) |
| `--self-test` | Scan, play, seek, filter, auto-advance; writes sample frames |
| `-h`, `--help` | Usage |
| `--version` | Version |

## Keys

| Key | Action |
| --- | --- |
| `SPACE` | Play / pause |
| `ENTER` | Play the selected track (or pause it if it is current) |
| `↑` `↓` / `k` `j` | Move selection |
| `PgUp` `PgDn`, `Home` `End` | Page / jump |
| `←` `→` / `h` `l` | Seek 5 s (hold `Shift` for 30 s) |
| `N` `]`, `P` `[` | Next / previous track |
| Media keys | Play-pause, next, previous |
| `+` `-` | Volume up / down |
| `M` | Mute |
| `S` | Shuffle |
| `R` | Repeat off → all → one |
| `/` | Filter by title, artist or album |
| `ESC` | Clear the filter |
| `F5` | Rescan the music folder |
| `?` or `F1` | Help overlay |
| `Q` / `Ctrl+C` | Quit |

In the filter bar, `ENTER` keeps the filter active, `ESC` clears it, `Backspace`
deletes, and `↑` `↓` still browse the results.

### Mouse

- Click a row to select it; double-click to play it.
- Mouse wheel scrolls the playlist.
- Click the progress bar to seek.
- Click the volume gauge in the status bar to set the level.

## Formats and metadata

`mp3`, `wav`, `flac`, `ogg` and `oga` are decoded through miniaudio, which
resamples everything to 48 kHz stereo. Durations come from the decoder.

Tags are read from ID3v2 (2.2/2.3/2.4) and ID3v1 for MP3 files. For other
formats, and for files without tags, the title is taken from the file name;
`Artist - Title.ext` and a leading track number such as `03. ` are recognised.

## Saved settings

Volume, repeat mode and shuffle are saved to:

```
%APPDATA%\MiniTune\config.ini
```

Use `--no-config` to start from defaults and leave the file untouched.

## Layout

```
src/main.cpp        argument parsing, frame loop, self-test / snapshot modes
src/app.cpp/.h      player state, scanning, transport, input, config
src/ui.cpp/.h       layout, panels, progress bar, visualizer, help overlay
src/audio.cpp/.h    miniaudio device + decoder, silent clock fallback
src/fft.cpp/.h      1024-point FFT and 40-band spectrum analyser
src/track.cpp/.h    recursive scan, ID3 tags, filename parsing
src/term.cpp/.h     console mode, VT output, key/mouse/mouse-wheel input
src/canvas.cpp/.h   cell grid, box drawing, true-color ANSI rows, diffing
src/common.h        palette, glyphs, Win32 mutex, string/time helpers
tools/make_demo.cpp synthesises the demo tracks
vendor/miniaudio.h  audio backend (miniaudio 0.11.26)
```

## Demo tracks

`music\` contains four short synthesised pieces that are safe to redistribute.
Regenerate them at any time with:

```bat
mingw32-make demo
```

or `build\make_demo.exe music`.

## Tests

```bat
build\minitune.exe --self-test
```

The self-test scans the folder, checks that playback advances, that the
visualizer sees signal, that seeking and pausing work, that filtering finds
matches, that tracks auto-advance and that repeat-one loops. It writes
`build\frame1.txt` … `frame6.txt` in plain text at several terminal sizes.

`--snapshot 80x24` renders the current state without opening an audio device or
taking over the console, which is handy for checking layout changes.

## Known limitations

- Dragging the volume or progress bar is not supported; click to set.
- ID3 tags are read for MP3 only; FLAC/OGG metadata is ignored.
- Very long file names and wide (CJK) glyphs are truncated by code unit, not by
  display cell, so they can overflow by a column.
- The spectrum is computed from the mixed output buffer, so in silent mode
  (`--no-audio`) there are no bars.
