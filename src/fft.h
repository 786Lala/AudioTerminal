// fft.h - compact radix-2 FFT + logarithmic band folding for the visualizer.
#pragma once

#include <vector>

namespace mt {

class SpectrumAnalyzer {
public:
    explicit SpectrumAnalyzer(int fftSize = 1024);

    // samples: mono float buffer of at least fftSize() samples.
    // Fills `bands` values in [0,1], log-spaced between lowHz and highHz.
    void analyze(const float* samples, int sampleRate, int bands, float* out,
                 double lowHz = 50.0, double highHz = 14000.0);

    int fftSize() const { return n_; }

private:
    void fft();

    int n_;
    int levels_;
    std::vector<double> re_;
    std::vector<double> im_;
    std::vector<double> window_;
    std::vector<int> rev_;
};

}  // namespace mt
