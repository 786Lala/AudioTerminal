#include "audio.h"

#include <cstring>


#include "fft.h"
#include "../vendor/miniaudio.h"

namespace mt {

namespace {
const int kRate = 48000;
const int kVisSize = 4096;
const uint32_t kSeekNone = 0xFFFFFFFFu;

ma_result openDecoder(const std::wstring& path, ma_decoder_config* cfg, ma_decoder* dec) {
#ifdef _WIN32
    return ma_decoder_init_file_w(path.c_str(), cfg, dec);
#else
    return ma_decoder_init_file(wideToUtf8(path).c_str(), cfg, dec);
#endif
}

}  // namespace

struct Audio::Impl {
    ma_device device;
    bool deviceOpen;
    bool fake;

    ma_decoder decoder;
    bool decoderOpen;
    Mutex decMutex;

    double duration;
    std::atomic<bool> loaded;
    std::atomic<bool> paused;
    std::atomic<bool> ended;
    std::atomic<bool> decReady;
    std::atomic<uint32_t> frames;
    std::atomic<uint32_t> seekTo;
    std::atomic<float> volume;

    float vis[kVisSize];
    std::atomic<uint32_t> visW;

    // silent-mode clock
    Clock::time_point fakeStart;
    double fakeBase;

    SpectrumAnalyzer spec;
    std::vector<float> snapshot;

    Impl()
        : deviceOpen(false),
          fake(true),
          decoderOpen(false),
          duration(0.0),
          loaded(false),
          paused(true),
          ended(false),
          decReady(false),
          frames(0),
          seekTo(kSeekNone),
          volume(0.7f),
          visW(0),
          fakeStart(Clock::now()),
          fakeBase(0.0),
          spec(1024),
          snapshot(1024, 0.0f) {
        std::memset(&device, 0, sizeof(device));
        std::memset(&decoder, 0, sizeof(decoder));
        std::memset(vis, 0, sizeof(vis));
    }

    static void dataCallback(ma_device* dev, void* out, const void* /*in*/, ma_uint32 frames) {
        static_cast<Impl*>(dev->pUserData)->render(static_cast<float*>(out), frames);
    }

    void render(float* out, ma_uint32 frameCount) {
        std::memset(out, 0, sizeof(float) * 2 * frameCount);
        if (!decReady.load(std::memory_order_relaxed)) return;

        // Never block the audio thread behind a file swap or seek.
        TryLockGuard lock(decMutex);
        if (!lock.ownsLock() || !decoderOpen) return;

        uint32_t pending = seekTo.exchange(kSeekNone, std::memory_order_acquire);
        if (pending != kSeekNone) {
            ma_decoder_seek_to_pcm_frame(&decoder, pending);
            frames.store(pending, std::memory_order_relaxed);
            ended.store(false, std::memory_order_relaxed);
        }
        if (paused.load(std::memory_order_relaxed)) return;

        ma_uint64 got = 0;
        ma_result r = ma_decoder_read_pcm_frames(&decoder, out, frameCount, &got);
        if (r != MA_SUCCESS && r != MA_AT_END) {
            ended.store(true, std::memory_order_relaxed);
            return;
        }
        if (got < frameCount) ended.store(true, std::memory_order_relaxed);
        if (got == 0) return;

        pushVis(out, static_cast<ma_uint32>(got));

        float v = volume.load(std::memory_order_relaxed);
        if (v < 0.999f) {
            size_t samples = static_cast<size_t>(got) * 2;
            for (size_t i = 0; i < samples; ++i) out[i] *= v;
        }

        uint32_t f = frames.load(std::memory_order_relaxed);
        frames.store(f + static_cast<uint32_t>(got), std::memory_order_relaxed);
    }

    void pushVis(const float* interleaved, ma_uint32 frameCount) {
        uint32_t w = visW.load(std::memory_order_relaxed);
        for (ma_uint32 i = 0; i < frameCount; ++i) {
            float mono = 0.5f * (interleaved[i * 2] + interleaved[i * 2 + 1]);
            vis[w & (kVisSize - 1)] = mono;
            ++w;
        }
        visW.store(w, std::memory_order_release);
    }

    void snapshotSamples(float* dst, int n) {
        uint32_t w = visW.load(std::memory_order_acquire);
        for (int i = 0; i < n; ++i) {
            uint32_t idx = (w - static_cast<uint32_t>(n) + static_cast<uint32_t>(i)) &
                           (kVisSize - 1);
            dst[i] = vis[idx];
        }
    }

    bool fakeAtEnd() const {
        if (!loaded.load()) return false;
        return fakeBase + (paused.load() ? 0.0
                                        : std::chrono::duration<double>(Clock::now() - fakeStart)
                                              .count()) >= duration - 0.02;
    }
};

Audio::Audio() : impl_(new Impl()) {}

Audio::~Audio() { shutdown(); }

bool Audio::init(bool allowDevice) {
    if (allowDevice) {
        ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
        cfg.playback.format = ma_format_f32;
        cfg.playback.channels = 2;
        cfg.sampleRate = kRate;
        cfg.periodSizeInMilliseconds = 10;
        cfg.dataCallback = &Impl::dataCallback;
        cfg.pUserData = impl_.get();
        if (ma_device_init(NULL, &cfg, &impl_->device) == MA_SUCCESS) {
            if (ma_device_start(&impl_->device) == MA_SUCCESS) {
                impl_->deviceOpen = true;
            } else {
                ma_device_uninit(&impl_->device);
            }
        }
    }
    impl_->fake = !impl_->deviceOpen;
    return true;
}

void Audio::shutdown() {
    if (!impl_) return;
    close();
    if (impl_->deviceOpen) {
        ma_device_stop(&impl_->device);
        ma_device_uninit(&impl_->device);
        impl_->deviceOpen = false;
    }
}

bool Audio::open(const std::wstring& path, std::string* error) {
    // Stop feeding the device, then swap the decoder under the audio lock.
    impl_->decReady.store(false, std::memory_order_release);
    impl_->paused.store(true, std::memory_order_relaxed);
    impl_->loaded.store(false, std::memory_order_release);

    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 2, kRate);
    double duration = 0.0;
    {
        LockGuard lock(impl_->decMutex);
        if (impl_->decoderOpen) {
            ma_decoder_uninit(&impl_->decoder);
            impl_->decoderOpen = false;
        }
        // ma_decoder keeps pointers to itself, so it must be initialised in place.
        ma_result r = openDecoder(path, &cfg, &impl_->decoder);
        if (r != MA_SUCCESS) {
            if (error) *error = std::string("cannot decode: ") + ma_result_description(r);
            return false;
        }
        impl_->decoderOpen = true;
        ma_uint64 length = 0;
        ma_decoder_get_length_in_pcm_frames(&impl_->decoder, &length);
        duration = static_cast<double>(length) / kRate;
        if (impl_->fake) {
            ma_decoder_uninit(&impl_->decoder);
            impl_->decoderOpen = false;
        }
    }

    impl_->duration = duration;
    impl_->fakeBase = 0.0;
    impl_->fakeStart = Clock::now();
    impl_->frames.store(0, std::memory_order_relaxed);
    impl_->seekTo.store(kSeekNone, std::memory_order_relaxed);
    impl_->ended.store(false, std::memory_order_relaxed);
    impl_->visW.store(0, std::memory_order_relaxed);
    impl_->loaded.store(true, std::memory_order_release);
    impl_->decReady.store(!impl_->fake, std::memory_order_release);
    return true;
}

void Audio::close() {
    if (!impl_) return;
    impl_->decReady.store(false, std::memory_order_release);
    {
        LockGuard lock(impl_->decMutex);
        if (impl_->decoderOpen) {
            ma_decoder_uninit(&impl_->decoder);
            impl_->decoderOpen = false;
        }
    }
    impl_->loaded.store(false, std::memory_order_release);
    impl_->paused.store(true, std::memory_order_relaxed);
    impl_->ended.store(false, std::memory_order_relaxed);
    impl_->frames.store(0, std::memory_order_relaxed);
    impl_->duration = 0.0;
    impl_->fakeBase = 0.0;
}

void Audio::play() {
    if (!impl_->loaded.load()) return;
    if (impl_->ended.load(std::memory_order_relaxed) || (impl_->fake && impl_->fakeAtEnd())) {
        seek(0.0);
    }
    if (impl_->fake) {
        impl_->fakeBase = position();
        impl_->fakeStart = Clock::now();
    }
    impl_->ended.store(false, std::memory_order_relaxed);
    impl_->paused.store(false, std::memory_order_release);
}

void Audio::pause() {
    if (!impl_->loaded.load()) return;
    if (impl_->fake) impl_->fakeBase = position();
    impl_->paused.store(true, std::memory_order_release);
}

void Audio::togglePause() {
    if (!isLoaded()) return;
    if (isPlaying())
        pause();
    else
        play();
}

bool Audio::isLoaded() const { return impl_->loaded.load(); }

bool Audio::isPlaying() const {
    if (!impl_->loaded.load() || impl_->paused.load()) return false;
    if (impl_->fake) return !impl_->fakeAtEnd();
    return !impl_->ended.load();
}

bool Audio::isPaused() const {
    return impl_->loaded.load() && impl_->paused.load();
}

bool Audio::ended() const {
    if (!impl_->loaded.load()) return false;
    if (impl_->fake) return impl_->fakeAtEnd();
    return impl_->ended.load();
}

bool Audio::hasDevice() const { return impl_->deviceOpen; }

double Audio::position() const {
    if (!impl_->loaded.load()) return 0.0;
    if (impl_->fake) {
        double p = impl_->fakeBase;
        if (!impl_->paused.load())
            p += std::chrono::duration<double>(Clock::now() - impl_->fakeStart).count();
        return clampd(p, 0.0, impl_->duration);
    }
    double p = static_cast<double>(impl_->frames.load(std::memory_order_relaxed)) / kRate;
    return clampd(p, 0.0, impl_->duration);
}

double Audio::duration() const { return impl_->duration; }

void Audio::seek(double seconds) {
    if (!impl_->loaded.load()) return;
    double d = impl_->duration;
    if (d <= 0.0) return;
    double s = clampd(seconds, 0.0, d > 0.05 ? d - 0.05 : 0.0);
    impl_->ended.store(false, std::memory_order_relaxed);
    if (impl_->fake) {
        impl_->fakeBase = s;
        impl_->fakeStart = Clock::now();
    } else {
        uint32_t frame = static_cast<uint32_t>(s * kRate);
        impl_->frames.store(frame, std::memory_order_relaxed);
        impl_->seekTo.store(frame, std::memory_order_release);
    }
}

void Audio::seekBy(double delta) { seek(position() + delta); }

void Audio::setVolume(float v) {
    impl_->volume.store(clampd(v, 0.0, 1.0), std::memory_order_relaxed);
}

float Audio::volume() const { return impl_->volume.load(std::memory_order_relaxed); }

void Audio::spectrum(float* bands, int n) {
    if (n <= 0) return;
    // A frozen analysis window would keep the bars stuck while paused, so feed
    // silence and let the UI's decay envelope fade them out.
    if (!impl_->deviceOpen || !isPlaying()) {
        for (int i = 0; i < n; ++i) bands[i] = 0.0f;
        return;
    }
    impl_->snapshotSamples(&impl_->snapshot[0], 1024);
    impl_->spec.analyze(&impl_->snapshot[0], kRate, n, bands);
}

int Audio::sampleRate() const { return kRate; }

unsigned long long Audio::decodedFrames() const {
    return impl_->frames.load(std::memory_order_relaxed);
}

double probeDuration(const std::wstring& path) {
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 2, kRate);
    ma_decoder dec;
    std::memset(&dec, 0, sizeof(dec));
    if (openDecoder(path, &cfg, &dec) != MA_SUCCESS) return -1.0;
    ma_uint64 length = 0;
    ma_decoder_get_length_in_pcm_frames(&dec, &length);
    ma_decoder_uninit(&dec);
    return static_cast<double>(length) / kRate;
}

}  // namespace mt

