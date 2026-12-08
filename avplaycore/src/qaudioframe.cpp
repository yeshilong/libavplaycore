#include "qaudioframe.h"
#include "ffmpegptr.h"

#include <atomic>
#include <limits>

extern "C" {
#include "libavutil/frame.h"        // av_frame_move_ref
#include "libavutil/samplefmt.h"    // av_get_bytes_per_sample / av_sample_fmt_is_planar
}

namespace {

const double kNaN = std::numeric_limits<double>::quiet_NaN();

} // namespace

struct QAudioFrame::DataPrivate
{
public:
    AVFramePtr frame;
    double     pts{kNaN};
    double     duration{0.0};
    int        serial{-1};
    std::atomic<int64_t> produceUs{0};
};

QAudioFrame::QAudioFrame(AVFrame *owned, double pts, double duration, int serial, int64_t produceUs)
    : d(std::make_shared<DataPrivate>())
{
    d->frame.reset(owned);
    d->pts        = pts;
    d->duration   = duration;
    d->serial     = serial;
    d->produceUs.store(produceUs, std::memory_order_relaxed);
}

bool QAudioFrame::isValid() const
{
    return d && d->frame && d->frame->format >= 0;
}

double QAudioFrame::pts() const
{
    return d ? d->pts : kNaN;
}

double QAudioFrame::duration() const
{
    return d ? d->duration : 0.0;
}

int QAudioFrame::serial() const
{
    return d ? d->serial : -1;
}

int64_t QAudioFrame::produceUs() const
{
    return d ? d->produceUs.load(std::memory_order_relaxed) : 0;
}

void QAudioFrame::setProduced(int64_t us)
{
    if (d)
        d->produceUs.store(us, std::memory_order_relaxed);
}

int QAudioFrame::sampleRate() const
{
    return (d && d->frame) ? d->frame->sample_rate : 0;
}

int QAudioFrame::channels() const
{
    return (d && d->frame) ? d->frame->ch_layout.nb_channels : 0;
}

int QAudioFrame::sampleFmt() const
{
    return (d && d->frame) ? d->frame->format : -1;
}

int QAudioFrame::samplesPerChannel() const
{
    return (d && d->frame) ? d->frame->nb_samples : 0;
}

int QAudioFrame::bytesPerSample() const
{
    const int fmt = sampleFmt();
    return fmt >= 0 ? av_get_bytes_per_sample(static_cast<AVSampleFormat>(fmt)) : 0;
}

bool QAudioFrame::isPlanar() const
{
    const int fmt = sampleFmt();
    return fmt >= 0 && av_sample_fmt_is_planar(static_cast<AVSampleFormat>(fmt)) != 0;
}

int QAudioFrame::planeCount() const
{
    if (!isValid())
        return 0;
    return isPlanar() ? channels() : 1;
}

const uint8_t *QAudioFrame::data(int plane) const
{
    if (!isValid() || plane < 0 || plane >= planeCount())
        return nullptr;

    AVFrame *const f = d->frame.get();
    if (!f->extended_data)
        return nullptr;
    return f->extended_data[plane];
}
