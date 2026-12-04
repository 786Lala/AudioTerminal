# MiniTune

A music player for the terminal on Windows and Linux: a full-screen playlist, a
live spectrum visualizer, mouse support and real audio playback, all in one
small C++ executable. Paste a YouTube link and MiniTune fetches the audio, adds
it to the playlist and starts playing it. Paste a YouTube or Spotify playlist
link instead and it downloads every track into its own playlist section.
MiniTune also remembers
how long you have listened to each track and how many times it was played, and
can sort the playlist by listening time, play count, title, artist, duration
or recency.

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
 SPACE play/pause  ←→ seek  ↑↓ select  ENTER play  N/P track  +/- volume  / filter  U YouTube  ? help  Q quit
```

## Requirements

### Windows

- Windows 10 or newer (the UI uses VT escape sequences, so it needs a console
  that supports them - Windows Terminal, PowerShell or cmd).
- To build: a MinGW GCC with C++14 support. Tested with **MinGW.org GCC 6.3.0
  (32-bit)**. MSVC is not supported by the Makefile, but the sources only use
  Win32 plus standard C++14.

### Linux

- A UTF-8 terminal with ANSI escape sequences and SGR mouse support (xterm,
  GNOME Terminal, Konsole, Alacritty, kitty, etc.).
- To build: `make` and a C++14 compiler (`g++` or `clang++`). The link needs
  `-ldl -pthread -lm`; audio is handled by miniaudio's ALSA/PulseAudio/JACK
  backends at runtime. No audio development packages are required.

Local file playback needs no external runtime dependencies: decoding is handled
by the vendored `vendor/miniaudio.h`. On Windows the executable is linked with
static libgcc/libstdc++.

The optional YouTube downloader shells out to two well-known tools:

- [`yt-dlp`](https://github.com/yt-dlp/yt-dlp) (`yt-dlp.exe` or
  `yt-dlp_x86.exe` on Windows, `yt-dlp` on Linux) does the download.
- `ffmpeg` (`ffmpeg.exe` on Windows, `ffmpeg` on Linux) converts the stream to
  MP3 so miniaudio can play it.

Put both on `PATH`, next to the executable, or in a `tools/` folder beside it.
On Linux the player also looks in `~/.local/bin`. `--yt-dlp PATH` and the
`MINITUNE_YTDLP` environment variable override the yt-dlp location. If YouTube
rejects an outdated downloader (HTTP 403), MiniTune asks yt-dlp to update itself
and, when that is not possible (for example a package-manager install), fetches
a current standalone build into its cache folder and retries once.

Spotify playlist and album links use
[`spotdl`](https://github.com/spotDL/spotify-downloader) (`spotdl` /
`spotdl.exe`). `spotdl` still uses yt-dlp and ffmpeg underneath to fetch the
matching audio from YouTube. Put it on `PATH`, next to the player, in a
`tools/` folder, or in `~/.local/bin`; `--spotdl PATH` and
`MINITUNE_SPOTDL` override the location. Install it with
`pipx install spotdl` (or `pip install spotdl`), or use a standalone release.

## Build

On Windows:

```bat
build.bat
```

or, with MinGW make:

```bat
mingw32-make
```

Both produce `build\minitune.exe`.

On Linux:

```sh
make
```

This produces `build/minitune`. Use `make -j$(nproc)` for a parallel build, or
run `./build.sh` for the same thing.

A clean build takes about a minute; the 4 MB miniaudio header is compiled once
into `build/obj/miniaudio_impl.o` and reused.

## Run

On Windows:

```bat
build\minitune.exe
```

On Linux:

```sh
./build/minitune
```

With no arguments it scans `./music` if that folder exists, otherwise the
current directory (recursively, up to 7 levels). You can also point it at any
folder:

```bat
build\minitune.exe "D:\Music"
```

or on Linux:

```sh
./build/minitune "$HOME/Music"
```

### Options

| Option | Meaning |
| --- | --- |
| `folder` | Music folder to scan |
| `--volume N` | Start volume: `0`-`100` percent or `0.0`-`1.0` |
| `--download-dir DIR` | Folder for YouTube/Spotify downloads (default: music folder) |
| `--yt-dlp PATH` | Use a specific `yt-dlp` executable |
| `--spotdl PATH` | Use a specific `spotdl` executable for Spotify playlists/albums |
| `--no-color` | Monochrome rendering |
| `--no-audio` | Silent mode: the player runs on a clock without a device |
| `--no-config` | Do not read or write saved settings or listening history |
| `--timer MIN` | Close after MIN minutes of use (`90s`, `5m`, `1h` also work; 0 disables) |
| `--cooldown MIN` | After the timer fires, refuse to start for MIN minutes |
| `--snapshot [WxH]` | Render one frame to `build/frame.txt` and exit |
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
| `T` | Cycle playlist order (title, artist, duration, listened, plays, recent) |
| `Shift+T` | Reverse the current sort direction |
| `B` | Cycle the library and downloaded playlist sections |
| `Shift+B` | Cycle playlist sections backwards |
| `dd` / `Delete` | Delete the selected track file (asks for confirmation) |
| `re` | Rename the selected track file, or the active playlist in a playlist section |
| `C` | Set a start/end timestamp segment and loop it |
| `X` | Clear the active segment loop |
| `/` | Filter by title, artist or album |
| `U` | Download a YouTube link/playlist or Spotify playlist/album |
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

## Segment loop (A-B repeat)

Select a track and press `C`, then enter a start and end timestamp. For example:

```
START 1:10    ->    END 1:45
```

Accepted forms:

- `90` — 90 seconds
- `1:30` — 1 minute 30 seconds
- `1:02:03` — 1 hour, 2 minutes, 3 seconds
- Decimals such as `1:30.5` work in the seconds field

Press `ENTER` after each value. When both are valid, MiniTune starts playback at
the start point and repeats that segment until `X` is pressed. The now-playing
panel shows `LOOP 1:10-1:45` while it is active.

The segment belongs to the selected track. It is cleared automatically when a
different track starts or when the track is deleted. Seeking with `←`/`→` or
the progress bar stays inside the active segment.

## YouTube and Spotify downloads

Press `U`, paste a link, and press `ENTER`:

1. MiniTune runs the downloader in the background, so the player stays
   responsive.
2. A single YouTube video is converted to MP3 with `ffmpeg` and written to the
   music folder as `<title> [<video id>].mp3`.
3. A YouTube playlist link (`.../playlist?list=...`, or any URL containing
   `list=`) is downloaded in full. Each item is written under a folder named
   after the playlist: `<playlist title>/<index> - <title> [<video id>].mp3`.
4. A Spotify playlist or album link (`open.spotify.com/playlist/...`,
   `open.spotify.com/album/...`, or `spotify:playlist:...`) is handed to
   `spotdl`, which matches each track on YouTube. The audio is written under
   `Spotify - <playlist name>/` and MiniTune reads spotdl's M3U result to import
   exactly the downloaded tracks. Individual Spotify *track* links are not
   accepted; paste a playlist or album instead.
5. The library is rescanned, the new tracks are selected, and playback starts.

YouTube playlist downloads use `--ignore-errors`, so one private or deleted
item does not stop the rest. The completed tracks are still imported.

`Ctrl+V` pastes the clipboard into the URL bar on Windows. On Linux use your
terminal's paste shortcut (usually `Ctrl+Shift+V` or right-click) after pressing
`U`. Use `--download-dir` to send downloads somewhere other than the scanned
music folder, `--yt-dlp` if yt-dlp is not on `PATH`, and `--spotdl` for spotdl.
A download outside the music folder is still added to the current playlist, but
later rescans will not find it. Download failures are reported in the status
bar; the full output is kept in `%LOCALAPPDATA%\MiniTune\cache\` on Windows and
in `$XDG_CACHE_HOME/MiniTune` (or `~/.cache/MiniTune`) on Linux.

YouTube regularly changes the player API, so old yt-dlp builds start returning
HTTP 403 ("YouTube denied the request"). When that happens MiniTune updates
yt-dlp and retries the download once, without asking. The refreshed copy is
kept in the cache folder (`yt-dlp` / `yt-dlp.exe`) and is preferred on later
runs.

Downloading from third-party sites is subject to those sites' terms of service.

## Playlists

A downloaded YouTube or Spotify playlist becomes its own section. Press `B` to
cycle through the library and the downloaded playlists:

```
Library (all tracks) -> Playlist 1 -> Playlist 2 -> ... -> Library
```

`Shift+B` cycles backwards. The playlist panel title shows the active playlist
name, and the track count, filter and sort apply only to that section. Playlist
downloads are named with their index prefix, so the default order matches the
original playlist order.

A playlist section is a folder containing a `.minitune-playlist` marker.
MiniTune creates the marker when a playlist download finishes. Deleting the
folder removes the section on the next scan. Press `re` while a playlist is
active to rename its folder and marker; from the library view, `re` renames the
selected track file instead. Playlist folders are discovered
under the scanned music folder; a custom `--download-dir` outside the library
is still played, but may not appear as a section.

## Formats and metadata

`mp3`, `wav`, `flac`, `ogg` and `oga` are decoded through miniaudio, which
resamples everything to 48 kHz stereo. Durations come from the decoder.

Tags are read from ID3v2 (2.2/2.3/2.4) and ID3v1 for MP3 files. For other
formats, and for files without tags, the title is taken from the file name;
`Artist - Title.ext` and a leading track number such as `03. ` are recognised.

## Listening history

MiniTune keeps a per-track history: total time actually played, play count and
the last time the track was started. The playlist shows the total listening
time in its own column when the window is wide enough, and the now-playing
panel shows `LISTENED 12:34 · 5 PLAYS` under the artist. Seeks and pauses are
not counted; only real playback progress is.

Press `T` to cycle the playlist order:

```
Default order -> Title A-Z -> Artist A-Z -> Shortest first ->
Most listened -> Most played -> Recently played -> Default order
```

`Shift+T` reverses the current direction (for example `Most listened` becomes
`Least listened`). The active order is shown in the playlist header.

History is flushed every 20 seconds and again when the player exits, so an
unexpected crash loses at most a few seconds.

## Session timer and cooldown

`--timer MIN` limits how long the player may stay open. A bare number is
minutes; suffixes also work (`--timer 90s`, `--timer 45m`, `--timer 1h`). The
status bar shows `LIMIT mm:ss`, turns amber under five minutes and red under
one minute, and shows one-minute / ten-second warnings.

When the limit is reached, MiniTune saves settings and listening history, exits,
and writes a cooldown marker. If `--cooldown MIN` is set (also accepting
suffixes), the next launch during that period exits immediately with:

```
MiniTune is cooling down. Try again in 04:32.
```

After the cooldown expires the player starts normally. `--timer 0` or
`--cooldown 0` disables that part. Both values are saved in `config.ini`; a
command-line value overrides the saved one for that run.

The timer counts wall-clock time while MiniTune is open, not just playback. The
cooldown marker is checked even with `--no-config`, so the break cannot be
skipped by ignoring settings.

## Saved settings

Volume, repeat mode, shuffle, the current sort order and the timer/cooldown
settings are saved to:

```
Windows:  %APPDATA%\MiniTune\config.ini
Linux:    $XDG_CONFIG_HOME/MiniTune/config.ini  (usually ~/.config/MiniTune/config.ini)
```

Listening history and the active cooldown marker are stored beside it:

```
Windows:  %APPDATA%\MiniTune\listening.dat
          %APPDATA%\MiniTune\cooldown.dat
Linux:    $XDG_CONFIG_HOME/MiniTune/listening.dat
          $XDG_CONFIG_HOME/MiniTune/cooldown.dat
```

The listening file is UTF-8 text and uses the same format on Windows and Linux;
entries are keyed by the track's absolute path, so a library copied to a
different disk or mount point starts a fresh history. `cooldown.dat` only exists
while a cooldown is active or about to be enforced.

Use `--no-config` to start from defaults and leave the settings and listening
files untouched.

## Layout

```
src/main.cpp        argument parsing, frame loop, self-test / snapshot modes
src/app.cpp/.h      player state, scanning, transport, input, config
src/ui.cpp/.h       layout, panels, progress bar, visualizer, help overlay
src/audio.cpp/.h    miniaudio device + decoder, silent clock fallback
src/fft.cpp/.h      1024-point FFT and 40-band spectrum analyser
src/track.cpp/.h    recursive scan, ID3 tags, filename parsing, listening store,
                    playlist discovery
src/platform.cpp    cross-platform paths, UTF-8, files, clock, sleep
src/download.h      shared YouTube downloader interface
src/download.cpp    Windows downloader (yt-dlp/spotdl child process)
src/download_posix.cpp  Linux/Unix downloader (posix_spawn, yt-dlp/spotdl)
src/term.cpp/.h     Windows console backend
src/term_posix.cpp  Linux/Unix terminal backend (termios + SGR mouse)
src/canvas.cpp/.h   cell grid, box drawing, true-color ANSI rows, diffing
src/common.h        palette, glyphs, mutex, string/time helpers
tools/make_demo.cpp synthesises the demo tracks
vendor/miniaudio.h  audio backend (miniaudio 0.11.26)
```

## Demo tracks

`music/` contains four short synthesised pieces that are safe to redistribute.
Regenerate them at any time with:

```bat
mingw32-make demo
```

on Windows, or `make demo` on Linux. The generator is also available directly
as `build\make_demo.exe music` / `build/make_demo music`.

## Tests

```bat
build\minitune.exe --self-test
```

or on Linux:

```sh
./build/minitune --self-test
```

The self-test scans the folder, checks that playback advances, that listening
time is recorded, that sort modes cycle, that timer options parse, that playlist
folders are discovered, that the delete confirmation can be cancelled, that the
segment loop parses timestamps and stays inside its range, that the visualizer
sees signal, that seeking and pausing work, that filtering finds matches, that
tracks auto-advance and that repeat-one loops. It writes
`build/frame1.txt` … `build/frame6.txt` and `build/frame-delete.txt` in plain
text at several terminal sizes.

`--snapshot 80x24` renders the current state without opening an audio device or
taking over the console, which is handy for checking layout changes.

## Known limitations

- Dragging the volume or progress bar is not supported; click to set.
- ID3 tags are read for MP3 only; FLAC/OGG metadata is ignored.
- YouTube downloads need external `yt-dlp` and `ffmpeg`; if either is missing
  the status bar explains what to install. Spotify playlist/album downloads
  additionally need `spotdl`, and the audio is still sourced from YouTube
  matches, so tracks that cannot be matched are skipped.
- A download runs in the background; quitting MiniTune terminates it. Large
  playlists can take a long time and are only reported by a spinner/elapsed
  timer, not per-item progress.
- `dd` / `Delete` removes the actual file permanently; there is no recycle-bin
  or undo. Deleting the currently playing track stops playback.
- On Linux the URL bar relies on the terminal's own paste shortcut; MiniTune
  does not read the X11/Wayland clipboard itself.
- Very long file names and wide (CJK) glyphs are truncated by code unit, not by
  display cell, so they can overflow by a column.
- The spectrum is computed from the mixed output buffer, so in silent mode
  (`--no-audio`) there are no bars.
