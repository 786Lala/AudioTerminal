// make_demo.cpp - offline generator for the bundled demo tunes.
// Build: g++ -std=c++14 -O2 tools/make_demo.cpp -o build/make_demo.exe
// Usage: build/make_demo.exe music
//
// Renders short, original ambient loops (pad + plucked arpeggio + bass) so the
// player has something pleasant to play out of the box.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

const int kRate = 22050;
const double kPi = 3.14159265358979323846;

struct Note {
    double start;
    double dur;
    double freq;
    double amp;
    int kind;  // 0 pad, 1 pluck, 2 bass
};

struct TrackDef {
    const char* file;
    int bpm;
    int bars;
    const char* keyText;
    std::vector<std::vector<int> > chords;  // midi notes, 4 per chord
    int arpOctave;
    double brightness;
};

double midiToFreq(int m) { return 440.0 * std::pow(2.0, (m - 69) / 12.0); }

double envelope(double t, double dur, int kind) {
    if (t < 0) return 0.0;
    if (t > dur) return 0.0;
    if (kind == 0) {  // pad: slow swell, gentle release
        double a = 0.9;
        double r = 1.1;
        double e = 1.0;
        if (t < a) e = 0.5 - 0.5 * std::cos(kPi * t / a);
        if (t > dur - r) {
            double rt = (t - (dur - r)) / r;
            e *= 0.5 + 0.5 * std::cos(kPi * rt);
        }
        return e;
    }
    if (kind == 1) {  // pluck: fast attack, exponential decay
        double a = 0.004;
        double e = t < a ? t / a : 1.0;
        return e * std::exp(-t * 3.4);
    }
    // bass
    double a = 0.012;
    double e = t < a ? t / a : 1.0;
    return e * std::exp(-t * 2.2);
}

double voice(double t, double freq, int kind, double bright) {
    double w = 2.0 * kPi * freq * t;
    if (kind == 0) {
        double s = std::sin(w);
        s += 0.22 * std::sin(2.0 * w + 0.3);
        s += 0.08 * std::sin(3.0 * w);
        s += 0.06 * std::sin(w * 1.003);  // gentle chorus detune
        s += 0.05 * std::sin(w * 0.997);
        return s * 0.5;
    }
    if (kind == 1) {
        double s = std::sin(w);
        s += bright * 0.30 * std::sin(2.0 * w);
        s += bright * 0.12 * std::sin(3.0 * w);
        s += bright * 0.05 * std::sin(5.0 * w);
        return s * 0.55;
    }
    double s = std::sin(w);
    s += 0.15 * std::sin(2.0 * w);
    return s * 0.7;
}

// One-pole low pass to keep the top end soft on a 22 kHz file.
double lowpass(double in, double& state, double cutoff) {
    double dt = 1.0 / kRate;
    double rc = 1.0 / (2.0 * kPi * cutoff);
    double a = dt / (rc + dt);
    state += a * (in - state);
    return state;
}

std::vector<short> render(const TrackDef& td) {
    const double beat = 60.0 / td.bpm;
    const double bar = beat * 4.0;
    const double total = td.bars * bar + 2.6;
    const size_t n = static_cast<size_t>(total * kRate);
    std::vector<float> mix(n, 0.0f);
    std::vector<Note> notes;

    double bright = td.brightness;

    for (int b = 0; b < td.bars; ++b) {
        const std::vector<int>& chord = td.chords[static_cast<size_t>(b) % td.chords.size()];
        double t0 = b * bar;

        // pad: the whole bar, voiced an octave below the arp
        for (size_t i = 0; i < chord.size(); ++i) {
            Note nn;
            nn.start = t0;
            nn.dur = bar + 0.35;
            nn.freq = midiToFreq(chord[i]);
            nn.amp = 0.085;
            nn.kind = 0;
            notes.push_back(nn);
        }

        // bass: root on beat 1 and 3
        for (int hit = 0; hit < 2; ++hit) {
            Note nn;
            nn.start = t0 + hit * 2.0 * beat;
            nn.dur = 1.6;
            nn.freq = midiToFreq(chord[0] - 24);
            nn.amp = 0.30;
            nn.kind = 2;
            notes.push_back(nn);
        }

        // arpeggio: eight 8th notes
        static const int pattern[8] = {0, 2, 1, 3, 2, 0, 3, 1};
        for (int s = 0; s < 8; ++s) {
            int note = chord[pattern[s]];
            int octaveShift = (s == 3 || s == 7) ? 12 : 0;
            Note nn;
            nn.start = t0 + s * beat * 0.5;
            nn.dur = beat * 1.4;
            nn.freq = midiToFreq(note + td.arpOctave + octaveShift);
            nn.amp = (s % 4 == 0 ? 0.115 : 0.085) * (0.9 + 0.1 * std::sin(b * 1.7 + s));
            nn.kind = 1;
            notes.push_back(nn);
        }
    }

    // Render notes additively.
    for (size_t i = 0; i < notes.size(); ++i) {
        const Note& nn = notes[i];
        size_t start = static_cast<size_t>(nn.start * kRate);
        if (start >= n) continue;
        size_t len = static_cast<size_t>(nn.dur * kRate);
        for (size_t k = 0; k < len && start + k < n; ++k) {
            double t = static_cast<double>(k) / kRate;
            double e = envelope(t, nn.dur, nn.kind);
            if (e <= 0.0) continue;
            mix[start + k] += static_cast<float>(voice(t, nn.freq, nn.kind, bright) *
                                                 nn.amp * e);
        }
    }

    // Soften, fade, normalise.
    double lp = 0.0;
    double peak = 0.0;
    double fadeIn = 0.45;
    double fadeOut = 1.6;
    for (size_t i = 0; i < n; ++i) {
        double t = static_cast<double>(i) / kRate;
        double v = lowpass(mix[i], lp, 5200.0);
        if (t < fadeIn) v *= t / fadeIn;
        double remain = total - t;
        if (remain < fadeOut) v *= remain > 0 ? remain / fadeOut : 0.0;
        mix[i] = static_cast<float>(v);
        double a = std::fabs(v);
        if (a > peak) peak = a;
    }

    double gain = peak > 1e-6 ? 0.86 / peak : 1.0;
    std::vector<short> pcm(n);
    for (size_t i = 0; i < n; ++i) {
        double v = mix[i] * gain;
        v = std::tanh(v * 1.05);
        long s = static_cast<long>(v * 32767.0);
        if (s > 32767) s = 32767;
        if (s < -32768) s = -32768;
        pcm[i] = static_cast<short>(s);
    }
    return pcm;
}

void writeWav(const std::string& path, const std::vector<short>& pcm) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
        std::fprintf(stderr, "cannot write %s\n", path.c_str());
        return;
    }
    uint32_t dataBytes = static_cast<uint32_t>(pcm.size() * sizeof(short));
    uint32_t riff = 36 + dataBytes;
    uint32_t fmtLen = 16;
    uint16_t pcmTag = 1, channels = 1;
    uint32_t rate = kRate;
    uint32_t byteRate = kRate * 2;
    uint16_t blockAlign = 2, bits = 16;
    uint32_t dataTag = 0x61746164, riffTag = 0x46464952, waveTag = 0x45564157,
             fmtTag = 0x20746d66;

    std::fwrite(&riffTag, 4, 1, f);
    std::fwrite(&riff, 4, 1, f);
    std::fwrite(&waveTag, 4, 1, f);
    std::fwrite(&fmtTag, 4, 1, f);
    std::fwrite(&fmtLen, 4, 1, f);
    std::fwrite(&pcmTag, 2, 1, f);
    std::fwrite(&channels, 2, 1, f);
    std::fwrite(&rate, 4, 1, f);
    std::fwrite(&byteRate, 4, 1, f);
    std::fwrite(&blockAlign, 2, 1, f);
    std::fwrite(&bits, 2, 1, f);
    std::fwrite(&dataTag, 4, 1, f);
    std::fwrite(&dataBytes, 4, 1, f);
    std::fwrite(&pcm[0], 1, dataBytes, f);
    std::fclose(f);
    std::printf("wrote %s  (%u KB, %.1f s)\n", path.c_str(), dataBytes / 1024,
                static_cast<double>(pcm.size()) / kRate);
}

}  // namespace

int main(int argc, char** argv) {
    std::string outDir = argc > 1 ? argv[1] : "music";

    // A minor 9 / F major 9 / C major 7 / G6
    std::vector<std::vector<int> > prog1;
    prog1.push_back(std::vector<int>{57, 60, 64, 67});
    prog1.push_back(std::vector<int>{53, 57, 60, 64});
    prog1.push_back(std::vector<int>{48, 52, 55, 59});
    prog1.push_back(std::vector<int>{55, 59, 62, 64});

    // D minor 9 / Bb major 7 / F major 7 / C add9
    std::vector<std::vector<int> > prog2;
    prog2.push_back(std::vector<int>{50, 53, 57, 60});
    prog2.push_back(std::vector<int>{58, 62, 65, 69});
    prog2.push_back(std::vector<int>{53, 57, 60, 64});
    prog2.push_back(std::vector<int>{48, 52, 55, 62});

    // E minor 9 / C major 7 / G6 / D sus2
    std::vector<std::vector<int> > prog3;
    prog3.push_back(std::vector<int>{52, 55, 59, 62});
    prog3.push_back(std::vector<int>{48, 52, 55, 59});
    prog3.push_back(std::vector<int>{55, 59, 62, 64});
    prog3.push_back(std::vector<int>{50, 57, 62, 64});

    // A minor 9 / F major 9 / D minor 9 / E sus4
    std::vector<std::vector<int> > prog4;
    prog4.push_back(std::vector<int>{57, 60, 64, 71});
    prog4.push_back(std::vector<int>{53, 57, 60, 67});
    prog4.push_back(std::vector<int>{50, 53, 57, 64});
    prog4.push_back(std::vector<int>{52, 57, 59, 64});

    TrackDef defs[4] = {
        {"Aurora Field - Neon Drift.wav", 96, 8, "A minor", prog1, 12, 0.85},
        {"Kite Machine - Paper Sky.wav", 104, 8, "D minor", prog2, 12, 1.0},
        {"Velvet Static - Amber Hours.wav", 84, 8, "E minor", prog3, 12, 0.7},
        {"Night Transit - Slow Signals.wav", 78, 10, "A minor", prog4, 12, 0.55},
    };

    for (int i = 0; i < 4; ++i) {
        std::vector<short> pcm = render(defs[i]);
        writeWav(outDir + "/" + defs[i].file, pcm);
    }
    return 0;
}
