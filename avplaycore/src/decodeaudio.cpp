
#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>

#include "avlog.h"
#include "audiooutput.h"
#include "qaudioframe.h"
#include "decodeaudio.h"
#include "taskthread.h"
#include "qavcontext.h"
#include "qavpacket.h"
#include "ffmpegptr.h"
#include "avplayobserver.h"

extern "C"{
#include "libavutil/opt.h"
#include "libavutil/avutil.h"
#include "libavutil/rational.h"
#include "libavcodec/avcodec.h"
#include "libavfilter/avfilter.h"
#include "libavfilter/buffersrc.h"
#include "libavfilter/buffersink.h"
#include "libswresample/swresample.h"
}

static bool fillInputParams(AVCodecContext *ctx, AudioParams &par)
{
    av_channel_layout_uninit(&par.ch_layout);
    par.freq       = ctx->sample_rate;
    par.fmt        = ctx->sample_fmt;
    par.frame_size = ctx->frame_size;

    if (ctx->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC)
        av_channel_layout_default(&par.ch_layout, ctx->ch_layout.nb_channels > 0 ? ctx->ch_layout.nb_channels : 2);
    else
        av_channel_layout_copy(&par.ch_layout, &ctx->ch_layout);

    int bytes = av_get_bytes_per_sample(par.fmt);
    int freq  = par.freq;
    int num   = par.ch_layout.nb_channels;

    bool ret = true;
    if(bytes<=0 || num<=0 || freq<=0) ret = false;
    par.bytes_per_sec = bytes * num * freq;

    AV_DEBUG("audio params: input [%s %dHz %dch]",
             av_get_sample_fmt_name(par.fmt), par.freq, par.ch_layout.nb_channels);
    return ret;
}

static enum AVSampleFormat avSampleFormatFor(AudioOutPut::SampleFormat f)
{
    switch (f) {
        case AudioOutPut::SampleFormat::U8:  return AV_SAMPLE_FMT_U8;
        case AudioOutPut::SampleFormat::S16: return AV_SAMPLE_FMT_S16;
        case AudioOutPut::SampleFormat::S32: return AV_SAMPLE_FMT_S32;
        case AudioOutPut::SampleFormat::F32: return AV_SAMPLE_FMT_FLT;
        default:                              return AV_SAMPLE_FMT_NONE;
    }
}

static bool fillOutputParams(int rate, int channels, AudioParams &par)
{
    av_channel_layout_uninit(&par.ch_layout);

    par.fmt        = AV_SAMPLE_FMT_FLT;
    par.freq       = rate;
    par.frame_size = 0;

    if (channels <= 0) channels = 2;
    av_channel_layout_default(&par.ch_layout, channels);

    int bytes = av_get_bytes_per_sample(par.fmt);
    int freq  = par.freq;
    int num   = par.ch_layout.nb_channels;

    bool ret = true;
    if(bytes<=0 || num<=0 || freq<=0) ret = false;
    par.bytes_per_sec = bytes * num * freq;

    AV_DEBUG("audio params: output [%s %dHz %dch]",
             av_get_sample_fmt_name(par.fmt), par.freq, par.ch_layout.nb_channels);
    return ret;
}

DecodeAudio::DecodeAudio(QAVContext &ctx) :DecodeBase(ctx)
{
    m_src_tb_next=new AVRational({1, 1});

    m_pos_smooth={NAN};
     m_src_pts_next={AV_NOPTS_VALUE};
     m_swr_pts_next={AV_NOPTS_VALUE};
     m_tempo_in_origin={AV_NOPTS_VALUE};
     m_tempo_out_origin={AV_NOPTS_VALUE};
     m_tempo_out_pts_next={AV_NOPTS_VALUE};
}
DecodeAudio::~DecodeAudio()
{
    closeLoop();

    delete m_src_tb_next;
    m_src_tb_next = nullptr;
}

bool DecodeAudio::reportError(const std::string &why)
{
    AV_ERROR("[audio] %s", why.c_str());
    m_ctx.notifyError(why);
    return false;
}

void DecodeAudio::startLoop()
{
    threadOut = new TaskThread([this](const StopToken &tok){
        loopOutPut(tok);
        m_ctx.delWorker();
    });
    threadDec  = new TaskThread([this](const StopToken &tok){
        loopDecode(tok);
        m_ctx.delWorker();
    });

    if (!threadOut->taskStart())
        AV_WARN("[audio] output taskStart refused: previous thread still running");
    if (!threadDec->taskStart())
        AV_WARN("[audio] decode taskStart refused: previous thread still running");
}

void DecodeAudio::closeLoop()
{
    m_ctx.audio_pq.Abort();
    m_ctx.audio_fq.Abort();

    if (threadOut) {
        if (!threadOut->taskStop())
            AV_WARN("[audio] output taskStop timed out");
        delete threadOut; threadOut = nullptr;
    }
    if (threadDec) {
        if (!threadDec->taskStop())
            AV_WARN("[audio] decode taskStop timed out");
        delete threadDec; threadDec = nullptr;
    }

    freeTempoGraph();
    if (m_conv_frm) av_frame_free(&m_conv_frm);
    if (m_swr)      swr_free(&m_swr);
    closeDevice();
}

bool DecodeAudio::openDecode()
{
    if (!m_ctx.format_ctx || m_ctx.audio_best < 0)
        return reportError(std::string("no audio stream"));

    AVStream *st = m_ctx.format_ctx->streams[m_ctx.audio_best];
    AVCodecCtxPtr ctx(avcodec_alloc_context3(nullptr));
    if (!ctx)
        return reportError(std::string("out of memory: cannot allocate audio decoder context"));

    if (avcodec_parameters_to_context(ctx.get(), st->codecpar) < 0)
        return reportError(std::string("cannot initialize audio decoder from stream parameters"));
    ctx->pkt_timebase = st->time_base;

    const AVCodec *codec = avcodec_find_decoder(ctx->codec_id);
    if (!codec)
        return reportError(std::string("no matching audio decoder found"));

    ctx->flags2 |= AV_CODEC_FLAG2_FAST;
    ctx->thread_count = 8;
    if (avcodec_open2(ctx.get(), codec, nullptr) < 0)
        return reportError(std::string("failed to open audio decoder"));

    if (!fillInputParams(ctx.get(), m_ctx.audpar_ent))
        return reportError(std::string("unsupported audio format (unrecognized channel layout / sample format)"));

    const int out_rate = m_ctx.audpar_ent.freq;
    const int out_ch   = std::max(1, std::min(m_ctx.audpar_ent.ch_layout.nb_channels, 2));

    if (!fillOutputParams(out_rate, out_ch, m_ctx.audpar_out))
        return reportError(std::string("unsupported audio output format"));

    *m_src_tb_next = AVRational{1, 1};
    m_src_pts_next= AV_NOPTS_VALUE;
    m_swr_pts_next= AV_NOPTS_VALUE;

    m_ctx.dec_aud_ctx  = ctx.release();
    m_ctx.audio_st     = st;
    m_ctx.finish_audio = false;
    m_ctx.audio_fq.setCapacity(20);

    m_anchored = false;
    m_conv_eof = false;

    return true;
}

void DecodeAudio::loopDecode(const StopToken &tok)
{
    AVFramePtr srcframe(av_frame_alloc());
    AVFramePtr outframe(av_frame_alloc());
    AVPacketPtr pkt(av_packet_alloc());
    if (!srcframe || !outframe || !pkt) return;

    bool have_src = false;
    bool in_eof   = false;
    bool pending  = false;
    int  serial_cur = m_ctx.serial.load();

    while (!tok.requested() && !m_ctx.abort_req.load())
    {
        if (m_ctx.serial.load() != serial_cur)
        {
            serial_cur = m_ctx.serial.load();
            avcodec_flush_buffers(m_ctx.dec_aud_ctx);
            if (m_swr) swr_free(&m_swr);
            m_swr_pts_next = AV_NOPTS_VALUE;
            m_src_pts_next = AV_NOPTS_VALUE;
            *m_src_tb_next = AVRational{1,1};
            m_anchored     = false;
            pending        = false;
            freeTempoGraph();
            have_src = false;
            in_eof   = false;
        }

        bool consumed = false;
        int ret = convertFrame(have_src ? srcframe.get() : nullptr, outframe.get(), consumed, in_eof);
        if (consumed) have_src = false;

        if (ret < 0) {
            AV_WARN("audio resample/speed-change failed: %d", ret);
            break;
        }
        if (ret > 0)
        {
            AVRational tb{1, outframe->sample_rate};
            double pts = (outframe->pts == AV_NOPTS_VALUE) ? NAN : outframe->pts * av_q2d(tb);
            double duration = av_q2d(AVRational{outframe->nb_samples, outframe->sample_rate});

            const double dropUntil = m_ctx.drop_until.load();
            if (!std::isnan(pts) && pts < dropUntil - 0.001) {
                continue;
            }

            AVFramePtr owned(av_frame_alloc());
            if (!owned) {
                AV_WARN("audio enqueue failed: cannot allocate frame");
                break;
            }
            av_frame_move_ref(owned.get(), outframe.get());

            QAudioFrame mf(owned.release(), pts, duration, serial_cur, 0);

            if (obsAudio) obsAudio->paintAudio(mf);
            int put = m_ctx.audio_fq.PutFrame(std::move(mf));
            if (put < 0) break;
            continue;
        }

        if (have_src) { tok.sleepFor(std::chrono::milliseconds(1)); continue; }
        if (in_eof) break;
        if (m_ctx.abort_req.load()) break;

        ret = decodeFrame(srcframe.get(), pkt.get(), pending);
        if (ret > 0) { have_src = true; continue; }
        if (ret < 0) break;
        in_eof = true;
    }

    freeTempoGraph();
    m_ctx.finish_audio = true;
}

int DecodeAudio::decodeFrame(AVFrame *frame, AVPacket *pkt, bool &pending)
{
    int ret;
    while (true)
    {
        do
        {
            if (m_ctx.abort_req.load()) return -1;
            ret = avcodec_receive_frame(m_ctx.dec_aud_ctx, frame);
            if (ret >= 0 && m_ctx.dec_aud_ctx->codec_type == AVMEDIA_TYPE_AUDIO)
            {
                AVRational tb{1, frame->sample_rate};
                if (frame->pts != AV_NOPTS_VALUE) {
                    frame->pts = av_rescale_q(frame->pts, m_ctx.dec_aud_ctx->pkt_timebase, tb);
                } else if (m_src_pts_next != AV_NOPTS_VALUE) {
                    frame->pts = av_rescale_q(m_src_pts_next, *m_src_tb_next, tb);
                }
                if (frame->pts != AV_NOPTS_VALUE) {
                    m_src_pts_next = frame->pts + frame->nb_samples;
                    *m_src_tb_next  = tb;
                }
                return 1;
            }

            if (ret == AVERROR_EOF) {
                avcodec_flush_buffers(m_ctx.dec_aud_ctx);
                return 0;
            }
        } while (ret != AVERROR(EAGAIN));

        do
        {
            if (!pending) {
                QAVPacket tmp;
                if (m_ctx.audio_pq.GetPacket(tmp) <= 0) return -1;

                if (tmp.serial() == m_ctx.serial.load()) {
                    tmp.movePacketRef(pkt);
                    break;
                }

                avcodec_flush_buffers(m_ctx.dec_aud_ctx);
                *m_src_tb_next  = AVRational{1, 1};
                m_src_pts_next = AV_NOPTS_VALUE;
                if (m_swr) swr_free(&m_swr);
                m_swr_pts_next = AV_NOPTS_VALUE;
            } else {
                pending = false;
            }
        } while (true);

        ret = avcodec_send_packet(m_ctx.dec_aud_ctx, pkt);
        if (ret == AVERROR(EAGAIN))
            pending = true;
    }
}

int DecodeAudio::convertFrame(AVFrame *src, AVFrame *out, bool &consumed, bool flush)
{
    consumed = false;
    if (src) flush = false;

    const int speed_pm = std::max(25, std::min(m_ctx.speed.load(), 400));

    if (speed_pm != m_tempo_speed)
    {
        freeTempoGraph();
        m_tempo_speed = speed_pm;
        if (speed_pm != 100)
        {
            int r = buildTempoGraph(speed_pm);
            if (r < 0) {
                AV_WARN("atempo graph build failed, reverting to 1x: %d", r);
                m_tempo_speed = 100;
            }
        }
    }

    if (m_tempo_graph)
    {
        int r = pullTempo(out);
        if (r != 0) return r;

        if (!src)
        {
            if (!flush) return 0;
            if (!m_conv_eof)
            {
                if (!m_conv_frm) {
                    m_conv_frm = av_frame_alloc();
                    if (!m_conv_frm) return AVERROR(ENOMEM);
                }
                while (convertSwr(nullptr, m_conv_frm) > 0)
                {
                    int r = av_buffersrc_add_frame_flags(m_tempo_src, m_conv_frm, 0);
                    av_frame_unref(m_conv_frm);
                    if (r < 0) {
                        AV_WARN("failed to feed swr residue into atempo: %d", r);
                        break;
                    }
                }
                if (av_buffersrc_add_frame_flags(m_tempo_src, nullptr, 0) < 0)
                    AV_WARN("failed to send EOF to atempo");
                m_conv_eof = true;
            }
            return pullTempo(out);
        }
    }
    else if (!src)
    {
        if (!flush) return 0;
        // Do not fold this into `> 0 ? 1 : 0`: that would turn a resampler error
        // into "no data yet" and stall the loop instead of reporting it.
        int ret = convertSwr(nullptr, out);
        return ret > 0 ? 1 : ret;
    }

    if (!m_conv_frm) {
        m_conv_frm = av_frame_alloc();
        if (!m_conv_frm) return AVERROR(ENOMEM);
    }

    int ret = convertSwr(src, m_conv_frm);
    if (ret < 0) return ret;
    consumed = true;
    if (ret == 0) return 0;

    if (!m_tempo_graph)
    {
        av_frame_unref(out);
        av_frame_move_ref(out, m_conv_frm);
        return 1;
    }

    if (m_tempo_in_origin == AV_NOPTS_VALUE && m_conv_frm->pts != AV_NOPTS_VALUE)
        m_tempo_in_origin = m_conv_frm->pts;

    ret = av_buffersrc_add_frame_flags(m_tempo_src, m_conv_frm, 0);
    if (ret < 0) {
        AV_WARN("failed to feed frame into atempo: %d | frame fmt=%d rate=%d nb=%d ch_order=%d mask=0x%llx",
                ret, m_conv_frm->format, m_conv_frm->sample_rate, m_conv_frm->nb_samples,
                int(m_conv_frm->ch_layout.order),
                (unsigned long long)m_conv_frm->ch_layout.u.mask);
    }
    av_frame_unref(m_conv_frm);
    if (ret < 0) return ret;

    return pullTempo(out);
}

int DecodeAudio::convertSwr(AVFrame *src, AVFrame *out)
{
    int ret;

    if (src)
    {
        const int in_rate = src->sample_rate > 0 ? src->sample_rate : m_ctx.audpar_ent.freq;
        const enum AVSampleFormat in_fmt =
                (src->format != AV_SAMPLE_FMT_NONE) ? (enum AVSampleFormat)src->format
                                                    : m_ctx.audpar_ent.fmt;

        AVChannelLayout in_layout{};
        if (src->ch_layout.nb_channels > 0)
            av_channel_layout_copy(&in_layout, &src->ch_layout);
        else
            av_channel_layout_copy(&in_layout, &m_ctx.audpar_ent.ch_layout);

        if (!m_swr
                || in_rate != m_ctx.audpar_ent.freq
                || in_fmt  != m_ctx.audpar_ent.fmt
                || av_channel_layout_compare(&in_layout, &m_ctx.audpar_ent.ch_layout) != 0)
        {
            m_anchored = false;
            if (m_swr) swr_free(&m_swr);

            ret = swr_alloc_set_opts2(&m_swr,
                                      &m_ctx.audpar_out.ch_layout, m_ctx.audpar_out.fmt, m_ctx.audpar_out.freq,
                                      &in_layout, in_fmt, in_rate,
                                      0, nullptr);
            av_channel_layout_uninit(&in_layout);
            if (ret < 0 || !m_swr) return ret < 0 ? ret : AVERROR(ENOMEM);

            if ((ret = swr_init(m_swr)) < 0) {
                AV_WARN("swr_init failed: %d in_rate=%d in_fmt=%d out_rate=%d",
                        ret, in_rate, int(in_fmt), m_ctx.audpar_out.freq);
                swr_free(&m_swr);
                return ret;
            }

            if (src->ch_layout.nb_channels > 0
                && av_channel_layout_compare(&m_ctx.audpar_ent.ch_layout, &src->ch_layout) != 0)
                av_channel_layout_copy(&m_ctx.audpar_ent.ch_layout, &src->ch_layout);
            if (in_rate > 0 && m_ctx.audpar_ent.freq != in_rate)
                m_ctx.audpar_ent.freq = in_rate;
            if (in_fmt != AV_SAMPLE_FMT_NONE && m_ctx.audpar_ent.fmt != in_fmt)
                m_ctx.audpar_ent.fmt = in_fmt;

            m_swr_pts_next = AV_NOPTS_VALUE;
        }
    }
    else
    {
        if (m_swr == nullptr) return 0;
        int out_samples = swr_get_out_samples(m_swr, 0);
        if (out_samples <= 0) return 0;

        av_frame_unref(out);
        out->sample_rate = m_ctx.audpar_out.freq;
        out->format      = m_ctx.audpar_out.fmt;
        av_channel_layout_copy(&out->ch_layout, &m_ctx.audpar_out.ch_layout);
        out->nb_samples  = out_samples;
        if ((ret = av_frame_get_buffer(out, 0)) < 0) return ret;

        ret = swr_convert(m_swr, out->data, out_samples, nullptr, 0);
        if (ret <= 0) return ret;
        out->nb_samples = ret;
        out->pts = m_swr_pts_next;
        return 1;
    }

    int64_t delay = swr_get_delay(m_swr, src->sample_rate);
    int64_t out_samples = av_rescale_rnd(delay + src->nb_samples,
                                         m_ctx.audpar_out.freq, src->sample_rate, AV_ROUND_UP);
    if (out_samples <= 0) return 0;

    av_frame_unref(out);
    out->sample_rate = m_ctx.audpar_out.freq;
    out->format      = m_ctx.audpar_out.fmt;
    av_channel_layout_copy(&out->ch_layout, &m_ctx.audpar_out.ch_layout);
    out->nb_samples  = (int)out_samples;
    if ((ret = av_frame_get_buffer(out, 0)) < 0) return ret;

    ret = swr_convert(m_swr, out->data, (int)out_samples,
                      (const uint8_t **)src->data, src->nb_samples);
    if (ret < 0) {
        AV_WARN("swr_convert failed: %d", ret);
        return ret;
    }
    if (ret == 0) return 0;
    out->nb_samples = ret;

    if (!m_anchored && src->pts != AV_NOPTS_VALUE) {
        m_anchored = true;
        m_swr_pts_next = av_rescale_q(src->pts, AVRational{1, src->sample_rate},
                                      AVRational{1, m_ctx.audpar_out.freq});
    }

    out->pts = m_swr_pts_next;
    if (m_swr_pts_next != AV_NOPTS_VALUE)
        m_swr_pts_next += out->nb_samples;

    return 1;
}

void DecodeAudio::freeTempoGraph()
{
    if (m_tempo_graph) avfilter_graph_free(&m_tempo_graph);
    m_tempo_graph = nullptr;
    m_tempo_src   = nullptr;
    m_tempo_sink  = nullptr;
    m_tempo_in_origin    = AV_NOPTS_VALUE;
    m_tempo_out_origin   = AV_NOPTS_VALUE;
    m_tempo_out_pts_next = AV_NOPTS_VALUE;
    m_conv_eof           = false;
    m_tempo_speed = 100;
}

int DecodeAudio::buildTempoGraph(int speed_pm)
{
    const int    out_rate = m_ctx.audpar_out.freq;
    const double speed    = speed_pm / 100.0;
    if (out_rate <= 0 || speed <= 0.0) return AVERROR(EINVAL);

    std::string chain;
    if (speed >= 0.5 && speed <= 2.0) {
        chain = AVLOG::format("atempo=%.4f", speed);
    } else {
        const double s = std::sqrt(speed);
        chain = AVLOG::format("atempo=%.4f,atempo=%.4f", s, s);
    }

    int ret = 0;
    m_tempo_graph = avfilter_graph_alloc();
    if (!m_tempo_graph) return AVERROR(ENOMEM);

    const AVFilter *abuf  = avfilter_get_by_name("abuffer");
    const AVFilter *abufs = avfilter_get_by_name("abuffersink");
    if (!abuf || !abufs) { ret = AVERROR(EINVAL); goto LABFAIL; }

    {
        const std::string args = AVLOG::format(
                    "time_base=1/%d:sample_rate=%d:sample_fmt=%s:channel_layout=0x%llx",
                    out_rate, out_rate,
                    av_get_sample_fmt_name(m_ctx.audpar_out.fmt),
                    (unsigned long long)m_ctx.audpar_out.ch_layout.u.mask);

        if ((ret = avfilter_graph_create_filter(&m_tempo_src, abuf, "in", args.c_str(), nullptr, m_tempo_graph)) < 0)
            goto LABFAIL;
        if ((ret = avfilter_graph_create_filter(&m_tempo_sink, abufs, "out", nullptr, nullptr, m_tempo_graph)) < 0)
            goto LABFAIL;

        {
            int fmts[]  = { (int)m_ctx.audpar_out.fmt, -1 };
            int rates[] = { out_rate, -1 };
            av_opt_set_int_list(m_tempo_sink, "sample_fmts",  fmts,  -1, AV_OPT_SEARCH_CHILDREN);
            av_opt_set_int_list(m_tempo_sink, "sample_rates", rates, -1, AV_OPT_SEARCH_CHILDREN);
        }
    }

    {
        AVFilterInOut *ins  = avfilter_inout_alloc();
        AVFilterInOut *outs = avfilter_inout_alloc();
        if (!ins || !outs) {
            avfilter_inout_free(&ins);
            avfilter_inout_free(&outs);
            ret = AVERROR(ENOMEM);
            goto LABFAIL;
        }
        ins->name        = av_strdup("out");
        ins->filter_ctx  = m_tempo_sink;
        ins->pad_idx     = 0;
        ins->next        = nullptr;

        outs->name       = av_strdup("in");
        outs->filter_ctx = m_tempo_src;
        outs->pad_idx    = 0;
        outs->next       = nullptr;

        ret = avfilter_graph_parse_ptr(m_tempo_graph, chain.c_str(), &ins, &outs, nullptr);
        avfilter_inout_free(&ins);
        avfilter_inout_free(&outs);
        if (ret < 0) { AV_WARN("atempo graph build failed (parse): %d chain[%s]", ret, chain.c_str()); goto LABFAIL; }

        if ((ret = avfilter_graph_config(m_tempo_graph, nullptr)) < 0) {
            AV_WARN("atempo graph build failed (config): %d chain[%s]", ret, chain.c_str());
            goto LABFAIL;
        }
    }

    m_tempo_in_origin    = AV_NOPTS_VALUE;
    m_tempo_out_origin   = AV_NOPTS_VALUE;
    m_tempo_out_pts_next = AV_NOPTS_VALUE;
    m_conv_eof           = false;
    AV_INFO("atempo enabled: %.2fx chain[%s]", speed, chain.c_str());
    return 0;

LABFAIL:
    freeTempoGraph();
    return ret;
}

int DecodeAudio::pullTempo(AVFrame *out)
{
    if (!m_tempo_graph || !m_tempo_sink) return 0;

    AVFramePtr f(av_frame_alloc());
    if (!f) return AVERROR(ENOMEM);

    int ret = av_buffersink_get_frame(m_tempo_sink, f.get());
    if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) return 0;
    if (ret < 0) return ret;

    const double speed = std::max(25, std::min(m_ctx.speed.load(), 400)) / 100.0;
    if (f->pts != AV_NOPTS_VALUE) {
        if (m_tempo_out_origin == AV_NOPTS_VALUE) {
            m_tempo_out_origin = f->pts;
            if (m_tempo_in_origin == AV_NOPTS_VALUE)
                m_tempo_in_origin = f->pts;
        }
        const int64_t in_origin = (m_tempo_in_origin == AV_NOPTS_VALUE)
                                ? m_tempo_out_origin : m_tempo_in_origin;
        f->pts = in_origin + llround((double)(f->pts - m_tempo_out_origin) * speed);
    } else if (m_tempo_out_pts_next != AV_NOPTS_VALUE) {
        f->pts = m_tempo_out_pts_next;
    }
    m_tempo_out_pts_next = (f->pts == AV_NOPTS_VALUE)
                         ? AV_NOPTS_VALUE
                         : f->pts + (int64_t)llround((double)f->nb_samples * speed);

    av_frame_unref(out);
    av_frame_move_ref(out, f.get());
    return 1;
}

void DecodeAudio::loopOutPut(const StopToken &tok)
{

    const int want_rate = m_ctx.audpar_out.freq;
    const int want_ch   = m_ctx.audpar_out.ch_layout.nb_channels;

    if (want_rate <= 0 || want_ch <= 0) {
        reportError(std::string("invalid audio output params (sample rate / channel count unusable)"));
        m_ctx.finish_audio = true;
        m_ctx.audio_fq.Abort();
        return;
    }

    m_out = new AudioOutPut();
    if (!m_out->openAudio(want_rate, want_ch, 120)) {
        reportError(AVLOG::format("audio output device open failed: %s", m_out->lastError().c_str()));
        closeDevice();
        m_ctx.finish_audio = true;
        m_ctx.audio_fq.Abort();
        return;
    }
    if (!m_out->startAudio()) {
        reportError(AVLOG::format("audio output device start failed: %s", m_out->lastError().c_str()));
        closeDevice();
        m_ctx.finish_audio = true;
        m_ctx.audio_fq.Abort();
        return;
    }

    m_out_rate        = m_out->rate();
    m_out_ch          = m_out->channels();
    m_out_frame_bytes = m_out->frameBytes();

    m_ctx.audpar_out.fmt = avSampleFormatFor(m_out->format());
    if (m_ctx.audpar_out.fmt == AV_SAMPLE_FMT_NONE) {
        reportError(std::string("sample format read back from audio device cannot be produced by the resampler"));
        closeDevice();
        m_ctx.finish_audio = true;
        m_ctx.audio_fq.Abort();
        return;
    }

    m_out->setVolume(m_ctx.volume.load() / 100.0f);
    int vol_last = m_ctx.volume.load();

    AV_INFO("[audio] output started: %dHz %dch %s, rb free %d frames, device buffer %d frames",
            m_out_rate, m_out_ch, av_get_sample_fmt_name(m_ctx.audpar_out.fmt),
            m_out->writableFrames(), m_out->internalPendingFrames());

    QAudioFrame mfr;
    int    frm_total = 0;
    int    frm_write = 0;
    double frm_pts   = NAN;
    int    nserial   = -1;

    m_pts_anchor = false;
    m_pts_base   = 0.0;
    m_pos_smooth = NAN;
    m_serial_out = -1;
    m_spd_clk    = std::max(0.25, std::min(m_ctx.speed.load() / 100.0, 4.0));

    int idle = 0;

    while (!tok.requested() && !m_ctx.abort_req.load())
    {
        if (m_ctx.volume.load() != vol_last) {
            vol_last = m_ctx.volume.load();
            m_out->setVolume(vol_last / 100.0f);
        }

        refreshClock();

        if (m_ctx.pause_req.load()) {
            m_ctx.audio_clk.set_paused(true);
            m_out->pauseAudio(true);
            AV_DEBUG("[audio] paused");
            while (m_ctx.pause_req.load() && !tok.requested() && !m_ctx.abort_req.load())
                tok.sleepFor(std::chrono::milliseconds(10));
            m_out->pauseAudio(false);
            m_ctx.audio_clk.set_paused(false);
            idle = 0;
            if (tok.requested() || m_ctx.abort_req.load()) break;
            AV_DEBUG("[audio] resumed");
            continue;
        }

        if (frm_total <= frm_write)
        {
            int ret = m_ctx.audio_fq.GetFrame(mfr, m_ctx.finish_audio.load());
            if (ret == 0) {
                tok.sleepFor(std::chrono::milliseconds(3));
                continue;
            }
            if (ret < 0)
            {
                if (tok.requested() || m_ctx.abort_req.load()) break;

                if (m_out->availableReadFrames() > 0) {
                    tok.sleepFor(std::chrono::milliseconds(3));
                    continue;
                }

                const int pending = m_out->internalPendingFrames();
                const int drain_ms = pending * 1000 / std::max(1, m_out_rate) + 20;
                AV_DEBUG("[audio] input drained, waiting %d ms (%d frames) for the device buffer to play out", drain_ms, pending);
                tok.sleepFor(std::chrono::milliseconds(drain_ms));
                break;
            }

            frm_pts = mfr.pts();
            nserial = mfr.serial();

            if (nserial != m_ctx.serial.load()) {
                mfr = QAudioFrame();
                frm_total = 0;
                frm_write = 0;
                continue;
            }

            if (nserial != m_serial_out) {
                const int dropped = m_out->flushAudio();
                if (dropped > 0)
                    AV_DEBUG("[audio] pipeline switch (serial %d), dropped %d stale frames from rb",
                             nserial, dropped);

                m_serial_out = nserial;
                m_pts_anchor = false;
                m_pos_smooth = NAN;
            }

            frm_write = 0;
            frm_total = (mfr.data(0) != nullptr) ? mfr.samplesPerChannel() : 0;

            if (!m_pts_anchor && !std::isnan(frm_pts)) {
                m_pts_anchor = true;
                m_pos_smooth = NAN;
                m_spd_clk = std::max(0.25, std::min(m_ctx.speed.load() / 100.0, 4.0));
                m_pts_base = frm_pts - (double)m_out->writtenFrames() / (double)m_out_rate * m_spd_clk;
            }

            if (frm_total <= 0) {
                continue;
            }
        }

        const int nremain = frm_total - frm_write;
        const float *pcm  = reinterpret_cast<const float *>(mfr.data(0));
        const int wrote = m_out->write(pcm + (size_t)frm_write * (size_t)m_out_ch, nremain);

        if (wrote <= 0) {
            ++idle;
            tok.sleepFor(std::chrono::milliseconds(std::min(2 * idle, 10)));
            continue;
        }
        idle = 0;
        frm_write += wrote;

        refreshClock();
    }

    if (m_out) {
        AV_INFO("[audio] output finished: written %llu frames, consumed %llu frames, %u silence fills, device buffer %d frames",
                (unsigned long long)m_out->writtenFrames(),
                (unsigned long long)m_out->consumedFrames(),
                m_out->underruns(),
                m_out->internalPendingFrames());
    }

    closeDevice();
    m_pts_anchor = false;
}

void DecodeAudio::refreshClock()
{
    if (!m_pts_anchor || m_out_rate <= 0 || !m_out) return;
    if (m_serial_out < 0) return;

    const double base = (double)m_out->playedFrames() / (double)m_out_rate;

    const double speed = std::max(0.25, std::min(m_ctx.speed.load() / 100.0, 4.0));

    if (std::fabs(m_spd_clk - speed) > 1e-6)
    {
        const double pos_now = m_pts_base + base * m_spd_clk;
        m_pts_base  = pos_now - base * speed;
        m_spd_clk   = speed;
        m_pos_smooth = pos_now;
    }

    double pos = m_pts_base + base * speed;

    const double alpha = 0.10;
    if (std::isnan(m_pos_smooth)) m_pos_smooth = pos;
    else m_pos_smooth += alpha * (pos - m_pos_smooth);
    const double tau = (1.0 - alpha) / alpha * 0.003;
    m_ctx.audio_clk.set_clock(m_pos_smooth + tau * speed, m_serial_out);
}

void DecodeAudio::closeDevice()
{
    if (m_out) {
        m_out->closeAudio();
        delete m_out;
        m_out = nullptr;
    }
    m_out_rate        = 0;
    m_out_ch          = 0;
    m_out_frame_bytes = 0;
}
