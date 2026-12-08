
#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>

#include "avlog.h"
#include "qvideoframe.h"
#include "ffmpegptr.h"
#include "taskthread.h"
#include "decodevideo.h"
#include "qavcontext.h"
#include "qavpacket.h"
#include "avplayobserver.h"

extern "C"{
#include "libavcodec/avcodec.h"
#include "libavformat/avformat.h"
#include "libavutil/hwcontext.h"
#include "libavutil/pixdesc.h"
#include "libavutil/version.h"
}

static std::string avErrText(int err)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(err, buf, sizeof(buf));
    return std::string(buf);
}
namespace {

AVCodecContext *makeVideoCtx(AVStream *st)
{
    AVCodecContext *c = avcodec_alloc_context3(nullptr);
    if (!c)
        return nullptr;

    if (avcodec_parameters_to_context(c, st->codecpar) < 0)
    {
        avcodec_free_context(&c);
        return nullptr;
    }
    c->pkt_timebase = st->time_base;
    return c;
}

} // namespace

DecodeVideo::DecodeVideo(QAVContext &ctx) :DecodeBase(ctx)
{

}

DecodeVideo::~DecodeVideo()
{
    closeLoop();
}

bool DecodeVideo::openFail(const std::string &why)
{
    AV_ERROR("[video] %s", why.c_str());
    m_ctx.notifyError(why);
    return false;
}

void DecodeVideo::startLoop()
{
    threadOut = new TaskThread([this](const StopToken &tok){
        loopOutPut(tok);
        m_ctx.delWorker();
    });
    threadDec = new TaskThread([this](const StopToken &tok){
        loopDecode(tok);
        m_ctx.delWorker();
    });

    if (!threadOut->taskStart())
        AV_WARN("[video] output taskStart refused: previous thread still running");
    if (!threadDec->taskStart())
        AV_WARN("[video] decode taskStart refused: previous thread still running");
}

void DecodeVideo::closeLoop()
{
    m_ctx.video_pq.Abort();
    m_ctx.video_fq.Abort();

    if (threadOut) {
        if (!threadOut->taskStop())
            AV_WARN("[video] output taskStop timed out");
        delete threadOut; threadOut = nullptr;
    }
    if (threadDec) {
        if (!threadDec->taskStop())
            AV_WARN("[video] decode taskStop timed out");
        delete threadDec; threadDec = nullptr;
    }

    closeHardware();
}

bool DecodeVideo::openDecode()
{
    if (!m_ctx.format_ctx || m_ctx.video_best < 0)
        return openFail(std::string("no video stream"));

    AVStream *st = m_ctx.format_ctx->streams[m_ctx.video_best];

    const AVCodec *codec = avcodec_find_decoder(st->codecpar->codec_id);
    if (!codec)
        return openFail(std::string("no matching video decoder found"));

    closeHardware();

    AVCodecCtxPtr ctx(makeVideoCtx(st));
    if (!ctx)
        return openFail(std::string("cannot initialize video decoder from stream parameters"));

    bool hwTried = false;
    if (m_hwWant)
    {
        hwTried = attachHardware(ctx.get(), codec);
        if (hwTried)
        {
            ctx->flags2 |= AV_CODEC_FLAG2_FAST;
            if (avcodec_open2(ctx.get(), codec, nullptr) < 0)
            {
                AV_WARN("[video] %s hw decode open failed, falling back to software",
                        av_hwdevice_get_type_name(AVHWDeviceType(m_hwDevType)));
                closeHardware();
                ctx.reset(makeVideoCtx(st));
                if (!ctx)
                    return openFail(std::string("out of memory: cannot rebuild video decoder context"));
                hwTried = false;
            }
        }
    }

    if (!hwTried)
    {
        ctx->flags2 |= AV_CODEC_FLAG2_FAST;
        ctx->thread_count = 8;
        if (avcodec_open2(ctx.get(), codec, nullptr) < 0)
            return openFail(std::string("failed to open video decoder"));
    }

    m_ctx.dec_vid_ctx  = ctx.release();
    m_ctx.video_st     = st;
    m_ctx.finish_video = false;

    if (hwTried)
        AV_INFO("[video] hardware decode enabled: %s  hw=%s",
                av_hwdevice_get_type_name(AVHWDeviceType(m_hwDevType)),
                av_get_pix_fmt_name(m_hwPixFmt));
    else
        AV_INFO("[video] software decode (threads=8)");
    return true;
}

AVPixelFormat DecodeVideo::pickHwFormat(AVCodecContext *ctx, const AVPixelFormat *fmts)
{
    const DecodeVideo *self = static_cast<const DecodeVideo *>(ctx->opaque);

    if (self && self->m_hwPixFmt != AV_PIX_FMT_NONE)
    {
        for (const AVPixelFormat *p = fmts; *p != AV_PIX_FMT_NONE; ++p)
            if (*p == self->m_hwPixFmt)
                return *p;
    }

    for (const AVPixelFormat *p = fmts; *p != AV_PIX_FMT_NONE; ++p)
    {
        const AVPixFmtDescriptor *d = av_pix_fmt_desc_get(*p);
        if (!d || !(d->flags & AV_PIX_FMT_FLAG_HWACCEL))
            return *p;
    }
    return fmts[0];
}

bool DecodeVideo::attachHardware(AVCodecContext *ctx, const AVCodec *codec)
{
    static const AVHWDeviceType kOrder[] = {
        AV_HWDEVICE_TYPE_D3D11VA,
        AV_HWDEVICE_TYPE_DXVA2,
        AV_HWDEVICE_TYPE_NONE
    };

    for (int k = 0; kOrder[k] != AV_HWDEVICE_TYPE_NONE; ++k)
    {
        AVPixelFormat pix = AV_PIX_FMT_NONE;
        for (int i = 0; ; ++i)
        {
            const AVCodecHWConfig *cfg = avcodec_get_hw_config(codec, i);
            if (!cfg) break;
            if (cfg->device_type != kOrder[k]) continue;
            if (!(cfg->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX)) continue;
            pix = cfg->pix_fmt;
            break;
        }
        if (pix == AV_PIX_FMT_NONE)
            continue;

        AVBufferRef *dev = nullptr;
        const int ret = av_hwdevice_ctx_create(&dev, kOrder[k], nullptr, nullptr, 0);
        if (ret < 0)
        {
            AV_DEBUG("[video] %s device creation failed: %s",
                     av_hwdevice_get_type_name(kOrder[k]), avErrText(ret).c_str());
            continue;
        }

        m_hwDev     = dev;
        m_hwPixFmt  = pix;
        m_hwDevType = kOrder[k];

        ctx->hw_device_ctx = av_buffer_ref(dev);
        ctx->opaque        = this;
        ctx->get_format    = &DecodeVideo::pickHwFormat;

        ctx->thread_count = 1;
        return true;
    }
    return false;
}

AVFrame *DecodeVideo::downloadFrame(const AVFrame *hw)
{
    AVFrame *sw = av_frame_alloc();
    if (!sw)
        return nullptr;

    const int ret = av_hwframe_transfer_data(sw, hw, 0);
    if (ret < 0)
    {
        av_frame_free(&sw);
        return nullptr;
    }

    av_frame_copy_props(sw, hw);
    sw->pts = hw->pts;
    return sw;
}

void DecodeVideo::closeHardware()
{
    if (m_hwDev)
    {
        av_buffer_unref(&m_hwDev);
        m_hwDev = nullptr;
    }
    m_hwPixFmt  = AV_PIX_FMT_NONE;
    m_hwDevType = AV_HWDEVICE_TYPE_NONE;
    m_hwActive.store(false);
    m_dlFail.store(0);
    m_dlCost  = 0;
    m_dlCount = 0;
}

void DecodeVideo::loopDecode(const StopToken &tok)
{
    const AVRational tb = m_ctx.video_st->time_base;

    AVPacketPtr pkt(av_packet_alloc());
    if (!pkt) return;

    bool pending    = false;
    int  serial_cur = m_ctx.serial.load();

    while (!tok.requested() && !m_ctx.abort_req.load())
    {
        if (m_ctx.serial.load() != serial_cur)
        {
            serial_cur = m_ctx.serial.load();
            pending    = false;
            avcodec_flush_buffers(m_ctx.dec_vid_ctx);
        }

        AVFramePtr frame(av_frame_alloc());
        if (!frame) break;

        int ret = decodeFrame(frame.get(), pkt.get(), pending);
        if (ret == 0) break;

        AVFramePtr cpu;
        if (frame->hw_frames_ctx)
        {
            uint64_t t0 = av_gettime_relative();
            AVFrame *sw = downloadFrame(frame.get());
            m_dlCost += av_gettime_relative() - t0;
            ++m_dlCount;
            if (!sw){
                const int n = ++m_dlFail;
                if (n == 1 || n % 60 == 0)
                    AV_WARN("[video] hw frame download failed, %d frames so far", n);
                continue;
            }
            cpu.reset(sw);

            if (!m_hwActive.load())
            {
                m_hwActive.store(true);
                AV_INFO("[video] hardware decode active, download format %s %dx%d",
                        av_get_pix_fmt_name(AVPixelFormat(sw->format)), sw->width, sw->height);
            }
        }

        AVFrame *src = cpu ? cpu.get() : frame.get();

        double pts = NAN;
        if (src->pts != AV_NOPTS_VALUE)
            pts = src->pts * av_q2d(tb);
        else if (src->best_effort_timestamp != AV_NOPTS_VALUE)
            pts = src->best_effort_timestamp * av_q2d(tb);

        double duration = 0.0;
#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(58, 29, 100)
        if (src->duration > 0)
            duration = src->duration * av_q2d(tb);
#endif
        if (duration <= 0.0 && src->pkt_duration > 0)
            duration = src->pkt_duration * av_q2d(tb);
        if (duration <= 0.0)
        {
            const AVRational r = av_guess_frame_rate(m_ctx.format_ctx, m_ctx.video_st, src);
            if (r.num && r.den)
                duration = av_q2d(AVRational{r.den, r.num});
        }

        const double dropUntil = m_ctx.drop_until.load();
        if (!std::isnan(pts) && pts < dropUntil - 0.001)
            continue;

        QVideoFrame mf(cpu ? cpu.release() : frame.release(),
                    pts, duration, serial_cur, 0);
        if (m_ctx.video_fq.PutFrame(mf) < 0) break;
    }

    if (m_dlCount > 0)
        AV_DEBUG("[video] downloaded %d hw frames, avg %.2f ms/frame",
                 m_dlCount, double(m_dlCost) / 1000.0 / m_dlCount);

    m_ctx.finish_video = true;
}

int DecodeVideo::decodeFrame(AVFrame *frame, AVPacket *pkt, bool &pending)
{
    int ret;
    while (true)
    {
        do
        {
            if (m_ctx.abort_req.load()) return 0;

            ret = avcodec_receive_frame(m_ctx.dec_vid_ctx, frame);
            if (ret >= 0)
            {
                frame->pts = frame->best_effort_timestamp;
                return 1;
            }
            if (ret == AVERROR_EOF) {
                avcodec_flush_buffers(m_ctx.dec_vid_ctx);
                return 0;
            }
        } while (ret != AVERROR(EAGAIN));

        do
        {
            if (!pending)
            {
                QAVPacket tmp;
                if (m_ctx.video_pq.GetPacket(tmp) <= 0) {
                    if (m_ctx.abort_req.load()) return 0;
                    continue;
                }

                if (tmp.serial() == m_ctx.serial.load())
                {
                    tmp.movePacketRef(pkt);
                    break;
                }

                avcodec_flush_buffers(m_ctx.dec_vid_ctx);
            } else {
                pending = false;
                break;
            }
        } while (true);

        ret = avcodec_send_packet(m_ctx.dec_vid_ctx, pkt);
        if (ret == AVERROR(EAGAIN))
            pending = true;
    }
}

void DecodeVideo::loopOutPut(const StopToken &tok)
{
    double delay = 0.0;
    double diff = 0.0;
    double threshold = 0.0;
    double frame_timer = 0.0;
    double master = NAN;
    double now = 0.0;
    double speed = 1.0;
    double lastPts = NAN;
    bool   first = true;

    auto waitPaused = [this, tok](double &timer) -> bool
    {
        while (m_ctx.pause_req.load() && !m_ctx.abort_req.load())
            tok.sleepFor(std::chrono::milliseconds(10));

        if (m_ctx.abort_req.load())
            return false;

        timer = av_gettime_relative() / 1000000.0;
        return true;
    };

    while (!tok.requested() && !m_ctx.abort_req.load())
    {
        if (m_ctx.pause_req.load()) {
            if (!waitPaused(frame_timer)) break;
            continue;
        }

        QVideoFrame mf;
        int ret = m_ctx.video_fq.GetFrame(mf, m_ctx.finish_video.load());
        if (ret < 0) break;
        if (ret == 0) {
            tok.sleepFor(std::chrono::milliseconds(3));
            continue;
        }

        if (mf.serial() != m_ctx.serial.load())
        {
            frame_timer = av_gettime_relative() / 1000000.0;
            lastPts = NAN;
            continue;
        }

        const double pts = mf.pts();

        double duration = mf.duration();
        if (duration <= 0.0 && !std::isnan(pts) && !std::isnan(lastPts))
        {
            const double d = pts - lastPts;
            if (d > 0.0 && d < 10.0)
                duration = d;
        }
        if (!std::isnan(pts))
            lastPts = pts;

        now = av_gettime_relative() / 1000000.0;
        if (frame_timer == 0.0) frame_timer = now;
        if (frame_timer <= now) frame_timer = now;
        if (frame_timer > now + 1.0) frame_timer = now;
        double remain = frame_timer - now;
        while (remain > 0.0) {
            if (m_ctx.abort_req.load()) break;
            if (m_ctx.pause_req.load() && !waitPaused(frame_timer))
                break;
            remain = frame_timer - av_gettime_relative() / 1000000.0;
            if (remain <= 0.0) break;
            tok.sleepFor(std::chrono::milliseconds(std::max(1, std::min((int)(remain * 1000.0), 10))));
        }

        master = m_ctx.masterClock(mf.serial());
        if (first) {
            first = false;
            int cnt = 0;
            while (std::isnan(master) && m_ctx.sync_master == SYNCLOCK_AUDIO) {
                tok.sleepFor(std::chrono::milliseconds(10));
                master = m_ctx.audio_clk.get_clock(mf.serial());
                if (++cnt > 200) break;
            }
        }

        speed = std::max(0.25, std::min(m_ctx.speed.load() / 100.0, 4.0));

        diff  = std::isnan(master) ? 0.0 : (pts - master) / speed;
        delay = duration > 0 ? duration / speed : 0.03 / speed;

        if (!std::isnan(master) && !std::isnan(pts) && duration > 0)
        {
            threshold = std::max(m_sync_min, std::min(m_sync_max, delay));
            if (fabs(diff) < 10.0)
            {
                if      (diff <= -threshold)              delay = std::max(0.0, delay + diff);
                else if (diff >=  threshold && delay > 0.1) delay = delay + diff;
                else if (diff >=  threshold)              delay = 2 * delay;
            }
        }
        frame_timer += delay;

        m_ctx.video_clk.set_clock(pts, mf.serial());

        mf.setProduced(av_gettime_relative());

        if (obsVideo)
            obsVideo->paintVedio(std::move(mf));
    }
}

