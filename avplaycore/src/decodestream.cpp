#include "decodestream.h"
#include "taskthread.h"
#include "qavcontext.h"
#include "qavpacket.h"
#include "ffmpegptr.h"

#include <chrono>

#include "avlog.h"

DecodeStream::DecodeStream(QAVContext &ctx) :DecodeBase(ctx)
{
}

DecodeBase::~DecodeBase(){}
DecodeStream::~DecodeStream()
{
    closeLoop();
}

void DecodeStream::startLoop()
{
    if (!m_ctx.format_ctx) return;

    threadDemux=new TaskThread([this](const StopToken &tok)
    {
        loopDemux(tok);
        m_ctx.delWorker();
    });

    if (!threadDemux->taskStart())
        AV_WARN("[demux] taskStart refused: previous demux thread still running");
}

void DecodeStream::closeLoop()
{
    if (threadDemux) {
        if (!threadDemux->taskStop())
            AV_WARN("[demux] taskStop timed out, thread still running");
        delete threadDemux;
        threadDemux=nullptr;
    }
}

void DecodeStream::requestSeek(double sec)
{
    if (!m_ctx.format_ctx) return;

    if (sec < 0.0) sec = 0.0;
    if (m_ctx.duration > 0.0 && sec > m_ctx.duration) sec = m_ctx.duration;

    m_ctx.seek_pos   = int64_t((sec + m_ctx.start_sec) * AV_TIME_BASE);
    m_ctx.seek_rel   = 0;
    m_ctx.seek_flags = AVSEEK_FLAG_BACKWARD;
    m_ctx.seek_req   = true;
}

bool DecodeStream::doSeek()
{
    const int64_t spos = m_ctx.seek_pos.load();
    const int64_t srel = m_ctx.seek_rel.load();
    const int64_t min  = srel > 0 ? spos - srel + 2 : INT64_MIN;
    const int64_t max  = srel < 0 ? spos - srel - 2 : INT64_MAX;

    const int ret = avformat_seek_file(m_ctx.format_ctx, -1, min, spos, max, m_ctx.seek_flags);
    if (ret < 0) {
        AV_WARN("[demux] seek fail");
        return false;
    }

    m_ctx.drop_until = spos / (double)AV_TIME_BASE;
    m_ctx.serial++;

    if (m_ctx.video_best >= 0) { m_ctx.video_pq.Flush(); m_ctx.video_fq.Flush(); }
    if (m_ctx.audio_best >= 0) { m_ctx.audio_pq.Flush(); m_ctx.audio_fq.Flush(); }
    m_ctx.notifySeekDone(spos / (double)AV_TIME_BASE - m_ctx.start_sec);

    return true;
}

void DecodeStream::loopDemux(const StopToken &tok)
{
    AVPacketPtr pkt(av_packet_alloc());
    if (!pkt) return;

    bool eof = false;

    while (!tok.requested() && !m_ctx.abort_req.load())
    {
        if (m_ctx.seek_req.load())
        {
            doSeek();

            eof = false;
            m_ctx.seek_req = false;
        }

        if (m_ctx.pause_req.load()) {
            tok.sleepFor(std::chrono::milliseconds(10));
            continue;
        }

        int ret = av_read_frame(m_ctx.format_ctx, pkt.get());

        if (ret < 0)
        {
            if ((ret == AVERROR_EOF || avio_feof(m_ctx.format_ctx->pb)) && !eof)
            {
                eof = true;
                {
                    const int nserial = m_ctx.serial.load();
                    if (m_ctx.video_best >= 0) m_ctx.video_pq.PutPacket(QAVPacket(nullptr,nserial));
                    if (m_ctx.audio_best >= 0) m_ctx.audio_pq.PutPacket(QAVPacket(nullptr,nserial));
                }
                break;
            }
            tok.sleepFor(std::chrono::milliseconds(10));
            continue;
        }

        int put = 0;
        if (pkt->stream_index == m_ctx.audio_best) {
            QAVPacket itm(pkt.get(), m_ctx.serial.load());
            put = m_ctx.audio_pq.PutPacket(std::move(itm));
        }
        else if (pkt->stream_index == m_ctx.video_best){
            QAVPacket itm(pkt.get(), m_ctx.serial.load());
            put = m_ctx.video_pq.PutPacket(std::move(itm));
        }

        if (put < 0)
        {
            if (put == -1) break;
            continue;
        }

        av_packet_unref(pkt.get());
    }
}

