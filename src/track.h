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

    Track() : duration(0.0) {}

    std::wstring displayTitle() const;
    std::wstring displayArtist() const;
};

bool isSupportedAudio(const std::wstring& extension);

// Recursively scans `root` for supported files. Returns the number of tracks
// found; on failure `error` describes why (usually: folder not found).
size_t scanMusic(const std::wstring& root, std::vector<Track>& out, std::wstring* error);

// Builds one track (tags + duration) or returns false if unreadable.
bool loadTrack(const std::wstring& path, Track* out);

std::wstring fileNameOf(const std::wstring& path);
std::wstring directoryOf(const std::wstring& path);
std::wstring extensionOf(const std::wstring& path);
bool pathExists(const std::wstring& path);
bool isDirectory(const std::wstring& path);

}  // namespace mt
