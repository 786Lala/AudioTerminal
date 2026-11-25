#include "fft.h"

#include <cmath>
#include <cstddef>

namespace mt {

SpectrumAnalyzer::SpectrumAnalyzer(int fftSize) : n_(fftSize) {
    if (n_ < 64) n_ = 64;
    // round up to a power of two
    int p = 1, lv = 0;
    while (p < n_) {
        p <<= 1;
        ++lv;
    }
    n_ = p;
    levels_ = lv;
    re_.assign(static_cast<size_t>(n_), 0.0);
    im_.assign(static_cast<size_t>(n_), 0.0);
    window_.assign(static_cast<size_t>(n_), 1.0);
    rev_.assign(static_cast<size_t>(n_), 0);
    for (int i = 0; i < n_; ++i) {
        // Hann window
        window_[static_cast<size_t>(i)] =
            0.5 - 0.5 * std::cos(2.0 * 3.14159265358979323846 * i / (n_ - 1));
    }
    for (int i = 0; i < n_; ++i) {
        int r = 0;
        for (int b = 0; b < levels_; ++b)
            if (i & (1 << b)) r |= 1 << (levels_ - 1 - b);
        rev_[static_cast<size_t>(i)] = r;
    }
}

void SpectrumAnalyzer::fft() {
    for (int i = 0; i < n_; ++i) {
        int j = rev_[static_cast<size_t>(i)];
        if (j > i) {
            std::swap(re_[static_cast<size_t>(i)], re_[static_cast<size_t>(j)]);
            std::swap(im_[static_cast<size_t>(i)], im_[static_cast<size_t>(j)]);
        }
    }
    const double pi = 3.14159265358979323846;
    for (int len = 2; len <= n_; len <<= 1) {
        double ang = -2.0 * pi / len;
        double wr = std::cos(ang), wi = std::sin(ang);
        for (int i = 0; i < n_; i += len) {
            double cr = 1.0, ci = 0.0;
            int half = len >> 1;
            for (int k = 0; k < half; ++k) {
                size_t a = static_cast<size_t>(i + k);
                size_t b = static_cast<size_t>(i + k + half);
                double tr = re_[b] * cr - im_[b] * ci;
                double ti = re_[b] * ci + im_[b] * cr;
                re_[b] = re_[a] - tr;
                im_[b] = im_[a] - ti;
                re_[a] += tr;
                im_[a] += ti;
                double nr = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = nr;
            }
        }
    }
}

void SpectrumAnalyzer::analyze(const float* samples, int sampleRate, int bands, float* out,
                               double lowHz, double highHz) {
    if (bands <= 0) return;
    for (int i = 0; i < n_; ++i) {
        re_[static_cast<size_t>(i)] = samples[i] * window_[static_cast<size_t>(i)];
        im_[static_cast<size_t>(i)] = 0.0;
    }
    fft();

    double binHz = static_cast<double>(sampleRate) / n_;
    int maxBin = n_ / 2 - 1;
    double ratio = highHz / lowHz;

    for (int b = 0; b < bands; ++b) {
        double f0 = lowHz * std::pow(ratio, static_cast<double>(b) / bands);
        double f1 = lowHz * std::pow(ratio, static_cast<double>(b + 1) / bands);
        int i0 = static_cast<int>(std::floor(f0 / binHz));
        int i1 = static_cast<int>(std::ceil(f1 / binHz));
        if (i0 < 1) i0 = 1;
        if (i1 <= i0) i1 = i0;
        if (i1 > maxBin) i1 = maxBin;
        double power = 0.0;
        int count = 0;
        for (int i = i0; i <= i1 && i <= maxBin; ++i) {
            double r = re_[static_cast<size_t>(i)];
            double im = im_[static_cast<size_t>(i)];
            power += r * r + im * im;
            ++count;
        }
        double mag = count > 0 ? std::sqrt(power / count) * 2.0 / n_ : 0.0;
        double db = 20.0 * std::log10(mag + 1e-9);
        // Gentle spectral tilt: music has far less energy up high, and flat
        // bars are boring. +4 dB/octave around 1 kHz evens the display out.
        double centre = std::sqrt(f0 * f1);
        db += 4.0 * std::log2(centre / 1000.0);
        // map roughly -64 dB .. -10 dB onto 0..1, then soften
        double v = (db + 64.0) / 54.0;
        v = v < 0.0 ? 0.0 : (v > 1.0 ? 1.0 : v);
        v = std::pow(v, 0.78);
        // Most material sits well below full scale; lift it so the bars use
        // the panel instead of hugging the baseline.
        v *= 1.65;
        if (v > 1.0) v = 1.0;
        out[b] = static_cast<float>(v);
    }
}

}  // namespace mt
