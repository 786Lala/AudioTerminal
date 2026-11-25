// audio.h - streaming decoder + output device, volume, seeking, spectrum taps.
#pragma once

#include <memory>
#include <string>

#include "common.h"

namespace mt {

class Audio {
public:
    Audio();
    ~Audio();

    // allowDevice=false (or no sound card) runs a silent, clock-driven fallback
    // so the interface stays usable and testable.
    bool init(bool allowDevice);
    void shutdown();

    bool open(const std::wstring& path, std::string* error);
    void close();

    void play();
    void pause();
    void togglePause();
    bool isLoaded() const;
    bool isPlaying() const;
    bool isPaused() const;
    bool ended() const;
    bool hasDevice() const;

    double position() const;
    double duration() const;
    void seek(double seconds);
    void seekBy(double delta);

    void setVolume(float v);
    float volume() const;

    // Fills `bands` log-spaced magnitude values in [0,1] from the latest audio.
    void spectrum(float* bands, int n);

    int sampleRate() const;

    // Test helper: number of decoded frames so far.
    unsigned long long decodedFrames() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    Audio(const Audio&);
    Audio& operator=(const Audio&);
};

// Reads just enough of a file to learn its duration. Returns -1 when the file
// is missing or its format is unsupported.
double probeDuration(const std::wstring& path);

}  // namespace mt
