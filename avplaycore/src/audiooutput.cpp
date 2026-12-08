
#include <atomic>
#include <cstring>
#include <string>

#include "avlog.h"
#include "miniaudio.h"
#include "audiooutput.h"

struct DataPrivate
{
public:
    ma_context ctx;
    ma_device  dev;
    ma_pcm_rb  rb;

    bool ctxOk{false};
    bool devOk{false};
    bool rbOk {false};

    int        rate{0};
    int        channels{0};
    int        frameBytes{0};
    int        internalPending{0};
    ma_format  format{ma_format_unknown};

    std::atomic<bool>     paused{false};
    std::atomic<uint64_t> written{0};
    std::atomic<uint64_t> consumed{0};
    std::atomic<unsigned> underruns{0};

    std::atomic<float>    volume{1.0f};
    std::string error;

    void onData(void *out, unsigned nframes);
};

void DataPrivate::onData(void *out, unsigned nframes)
{
    if (paused.load(std::memory_order_relaxed)) {
        std::memset(out, 0, (size_t)nframes * frameBytes);
        return;
    }

    unsigned got = 0;
    const unsigned avail = ma_pcm_rb_available_read(&rb);
    if (avail > 0) {
        ma_uint32 want = nframes < avail ? nframes : avail;
        void *src = nullptr;
        if (ma_pcm_rb_acquire_read(&rb, &want, &src) == MA_SUCCESS && want > 0) {
            std::memcpy(out, src, (size_t)want * frameBytes);
            ma_pcm_rb_commit_read(&rb, want);
            got = want;
        }
    }

    if (got < nframes) {
        std::memset((unsigned char *)out + (size_t)got * frameBytes, 0,
                    (size_t)(nframes - got) * frameBytes);
        underruns.fetch_add(1, std::memory_order_relaxed);
    }

    consumed.fetch_add(got, std::memory_order_relaxed);
}

static void dataCallback(ma_device *dev, void *out, const void *in, ma_uint32 nframes)
{
    (void)in;
    static_cast<DataPrivate *>(dev->pUserData)->onData(out, nframes);
}

static AudioOutPut::SampleFormat toSampleFormat(ma_format f)
{
    switch (f) {
        case ma_format_u8:  return AudioOutPut::SampleFormat::U8;
        case ma_format_s16: return AudioOutPut::SampleFormat::S16;
        case ma_format_s24: return AudioOutPut::SampleFormat::S24;
        case ma_format_s32: return AudioOutPut::SampleFormat::S32;
        case ma_format_f32: return AudioOutPut::SampleFormat::F32;
        default:            return AudioOutPut::SampleFormat::Unknown;
    }
}

AudioOutPut::AudioOutPut() = default;

AudioOutPut::~AudioOutPut()
{
    this->close();
    delete d;
    d = nullptr;
}

bool AudioOutPut::openAudio(int rate, int channels, int bufferMs)
{
    if (d) {
        this->close();
        delete d;
        d = nullptr;
    }
    d = new DataPrivate();

    if (rate <= 0)     rate = 48000;
    if (channels <= 0) channels = 2;
    if (bufferMs < 40) bufferMs = 40;

    d->rate       = rate;
    d->channels   = channels;
    d->frameBytes = 0;

    ma_result r = ma_context_init(nullptr, 0, nullptr, &d->ctx);
    if (r != MA_SUCCESS)
        return fail(AVLOG::format("ma_context_init failed: %s", ma_result_description(r)));
    d->ctxOk = true;

    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.playback.format   = ma_format_unknown;
    cfg.playback.channels = (ma_uint32)channels;
    cfg.sampleRate        = (ma_uint32)rate;
    cfg.dataCallback      = dataCallback;
    cfg.pUserData         = d;

    r = ma_device_init(&d->ctx, &cfg, &d->dev);
    if (r != MA_SUCCESS)
        return fail(AVLOG::format("ma_device_init failed: %s", ma_result_description(r)));
    d->devOk = true;

    d->format = d->dev.playback.format;
    if (d->format == ma_format_s24 || d->format == ma_format_unknown) {
        ma_device_uninit(&d->dev);
        cfg.playback.format = ma_format_f32;
        r = ma_device_init(&d->ctx, &cfg, &d->dev);
        if (r != MA_SUCCESS)
            return fail(AVLOG::format("ma_device_init (f32 fallback) failed: %s", ma_result_description(r)));
        d->format = ma_format_f32;
    }

    d->rate       = (int)d->dev.sampleRate;
    d->channels   = (int)d->dev.playback.channels;
    d->frameBytes = (int)ma_get_bytes_per_frame(d->format, (ma_uint32)d->channels);

    {
        const ma_uint32 ips = d->dev.playback.internalSampleRate
                            ? d->dev.playback.internalSampleRate
                            : (ma_uint32)d->rate;
        const uint64_t frames = (uint64_t)d->dev.playback.internalPeriodSizeInFrames
                              * (uint64_t)d->dev.playback.internalPeriods;
        d->internalPending = (int)(frames * (uint64_t)d->rate / ips);
    }

    const ma_uint32 cap = (ma_uint32)((uint64_t)d->rate * (uint64_t)bufferMs / 1000ull);
    r = ma_pcm_rb_init(d->format, (ma_uint32)d->channels, cap, nullptr, nullptr, &d->rb);
    if (r != MA_SUCCESS)
        return fail(AVLOG::format("ma_pcm_rb_init failed: %s", ma_result_description(r)));
    d->rbOk = true;

    AV_INFO("[audio] output ready: %dHz %dch %s, rb %d frames (%d ms), device buffer %d frames (%d per period x %d periods)",
            d->rate, d->channels, ma_get_format_name(d->format),
            (int)ma_pcm_rb_get_subbuffer_size(&d->rb),
            (int)(ma_pcm_rb_get_subbuffer_size(&d->rb) * 1000ull / (uint64_t)d->rate),
            d->internalPending,
            (int)d->dev.playback.internalPeriodSizeInFrames,
            (int)d->dev.playback.internalPeriods);
    return true;
}

bool AudioOutPut::fail(const std::string &msg)
{
    if (d) d->error = msg;
    this->close();
    return false;
}

bool AudioOutPut::startAudio()
{
    if (!d || !d->devOk) return false;

    const ma_result r = ma_device_start(&d->dev);
    if (r != MA_SUCCESS) {
        d->error = AVLOG::format("ma_device_start failed: %s", ma_result_description(r));
        return false;
    }
    ma_device_set_master_volume(&d->dev, d->volume.load(std::memory_order_relaxed));
    return true;
}

void AudioOutPut::closeAudio()
{
    if (!d) return;
    if (d->devOk) ma_device_stop(&d->dev);
}

void AudioOutPut::close()
{
    if (!d) return;

    if (d->devOk) { ma_device_uninit(&d->dev); d->devOk = false; }
    if (d->rbOk)  { ma_pcm_rb_uninit(&d->rb);  d->rbOk  = false; }
    if (d->ctxOk) { ma_context_uninit(&d->ctx); d->ctxOk = false; }

}

int AudioOutPut::rate() const            { return d ? d->rate : 0; }
int AudioOutPut::channels() const        { return d ? d->channels : 0; }
int AudioOutPut::frameBytes() const      { return d ? d->frameBytes : 0; }
AudioOutPut::SampleFormat AudioOutPut::format() const
{
    return d ? toSampleFormat(d->format) : SampleFormat::Unknown;
}
int AudioOutPut::internalPendingFrames() const { return d ? d->internalPending : 0; }

int AudioOutPut::availableReadFrames() const
{
    if (!d || !d->rbOk) return 0;
    return (int)ma_pcm_rb_available_read(&d->rb);
}

int AudioOutPut::writableFrames() const
{
    if (!d || !d->rbOk) return 0;
    return (int)ma_pcm_rb_available_write(&d->rb);
}

int AudioOutPut::flushAudio()
{
    if (!d || !d->rbOk) return 0;

    const ma_uint32 left = ma_pcm_rb_available_read(&d->rb);
    if (left == 0) return 0;

    const bool wasStarted = (ma_device_is_started(&d->dev) != 0);
    if (wasStarted) closeAudio();

    ma_pcm_rb_reset(&d->rb);

    const uint64_t w = d->written.load(std::memory_order_relaxed);
    d->written.store(w >= left ? w - left : 0, std::memory_order_relaxed);

    if (wasStarted) startAudio();

    return (int)left;
}

int AudioOutPut::write(const void *data, int frames)
{
    if (!d || !d->rbOk || !data || frames <= 0) return 0;

    const unsigned char *src = static_cast<const unsigned char *>(data);
    int done = 0;

    while (done < frames) {
        ma_uint32 want = (ma_uint32)(frames - done);
        void *dst = nullptr;
        if (ma_pcm_rb_acquire_write(&d->rb, &want, &dst) != MA_SUCCESS || want == 0)
            break;
        std::memcpy(dst, src + (size_t)done * d->frameBytes, (size_t)want * d->frameBytes);
        ma_pcm_rb_commit_write(&d->rb, want);
        done += (int)want;
    }

    if (done > 0) d->written.fetch_add((uint64_t)done, std::memory_order_relaxed);
    return done;
}

void AudioOutPut::pauseAudio(bool on)
{
    if (d) d->paused.store(on, std::memory_order_relaxed);
}

uint64_t AudioOutPut::writtenFrames() const
{
    return d ? d->written.load(std::memory_order_relaxed) : 0;
}

uint64_t AudioOutPut::consumedFrames() const
{
    return d ? d->consumed.load(std::memory_order_relaxed) : 0;
}

uint64_t AudioOutPut::playedFrames() const
{
    if (!d) return 0;
    const uint64_t c = d->consumed.load(std::memory_order_relaxed);
    const uint64_t p = (uint64_t)d->internalPending;
    return c > p ? c - p : 0;
}

void AudioOutPut::setVolume(float v)
{
    if (!d) return;
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    d->volume.store(v, std::memory_order_relaxed);
    if (d->devOk) ma_device_set_master_volume(&d->dev, v);
}

unsigned AudioOutPut::underruns() const
{
    return d ? d->underruns.load(std::memory_order_relaxed) : 0;
}

std::string AudioOutPut::lastError() const
{
    return d ? d->error : std::string();
}
