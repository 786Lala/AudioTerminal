// track.h - library scanning and lightweight tag reading.
#pragma once

#include <string>
#include <vector>

#include "common.h"

namespace mt {

struct Track {
    std::wstring path;
    std::wstring title;
    std::wstring artist;
    std::wstring album;
    std::wstring year;
    std::wstring ext;
    double duration;

    // Session-independent listening history, filled from the listening store.
    double listened;      // total seconds actually played
    int playCount;        // number of times playback started
    double lastPlayed;    // Unix time of the last play, 0 if never

    Track() : duration(0.0), listened(0.0), playCount(0), lastPlayed(0.0) {}

    std::wstring displayTitle() const;
    std::wstring displayArtist() const;
};

// One record in the persistent listening store. `path` is the absolute path
// that identifies the track across scans and sessions.
struct ListenStat {
    std::wstring path;
    double seconds;
    int plays;
    double lastPlayed;

    ListenStat() : seconds(0.0), plays(0), lastPlayed(0.0) {}
};

// A downloaded playlist is a folder containing a marker file. `name` comes
// from the folder name (yt-dlp names it after the playlist title).
struct Playlist {
    std::wstring path;
    std::wstring name;

    Playlist() {}
};

bool isSupportedAudio(const std::wstring& extension);

// Recursively scans `root` for supported files. Returns the number of tracks
// found; on failure `error` describes why (usually: folder not found). When
// `playlists` is given, folders marked as playlist downloads are collected too.
size_t scanMusic(const std::wstring& root, std::vector<Track>& out, std::wstring* error,
                 std::vector<Playlist>* playlists = NULL);

// Builds one track (tags + duration) or returns false if unreadable.
bool loadTrack(const std::wstring& path, Track* out);

std::wstring fileNameOf(const std::wstring& path);
std::wstring directoryOf(const std::wstring& path);
std::wstring extensionOf(const std::wstring& path);
bool pathExists(const std::wstring& path);
bool isDirectory(const std::wstring& path);

// Listening-history persistence. The file is a small UTF-8 text file, so the
// same code works on Windows and Linux. Returns false if it cannot be read or
// written; an unreadable file is not an error the player needs to report.
bool loadListenStats(const std::wstring& file, std::vector<ListenStat>& out);
bool saveListenStats(const std::wstring& file, const std::vector<ListenStat>& stats);

}  // namespace mt
