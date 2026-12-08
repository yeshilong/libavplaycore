
#include "qavcontext.h"
#include "avplaycore.h"
#include "avplayobserver.h"

QAVContext::~QAVContext()
{
    closeMedia();
}

void QAVContext::clear()
{
    flushQueues();
    pause_req   = false;
    seek_req    = false;
    finish_video = true;
    finish_audio = true;

    speed  = 100;
    volume = 100;
    serial = 1;

    seek_pos   = 0;
    seek_rel   = 0;
    seek_flags = AVSEEK_FLAG_BACKWARD;
    drop_until = -1.0;

    duration  = 0.0;
    start_sec = 0.0;

    video_best = -1;
    audio_best = -1;
    video_st   = nullptr;
    audio_st   = nullptr;

    sync_master = SYNCLOCK_AUDIO;

    audio_clk.reset();
    video_clk.reset();
}

void QAVContext::flushQueues()
{
    audio_pq.Flush();
    video_pq.Flush();
    audio_fq.Flush();
    video_fq.Flush();
}

void QAVContext::closeDecoder()
{
    if (dec_vid_ctx) avcodec_free_context(&dec_vid_ctx);
    if (dec_aud_ctx) avcodec_free_context(&dec_aud_ctx);

    video_st = nullptr;
    audio_st = nullptr;
}

void QAVContext::closeMedia()
{
    if (dec_vid_ctx) avcodec_free_context(&dec_vid_ctx);
    if (dec_aud_ctx) avcodec_free_context(&dec_aud_ctx);
    if (format_ctx)  avformat_close_input(&format_ctx);

    video_st = nullptr;
    audio_st = nullptr;
    video_best = -1;
    audio_best = -1;
}

double QAVContext::masterClock(int nserial) const
{
    switch (sync_master) {
    case SYNCLOCK_AUDIO: return audio_clk.get_clock(nserial);
    case SYNCLOCK_VIDEO: return video_clk.get_clock(nserial);
    default:             return NAN;
    }
}

int QAVContext::delWorker()
{
    int remain = m_workers.load();
    for (;;)
    {
        if (remain <= 0) return 0;

        if (m_workers.compare_exchange_weak(remain, remain - 1))
        {
            if (remain == 1) {
                setState(CTRL_STOP);
                notifyFinished();
            }
            return remain - 1;
        }
    }
}

void QAVContext::setState(int st)
{
    if (m_state.exchange(st) == st) return;
    notifyState(st);
}

void QAVContext::notifySeekDone(double sec)
{
    if (observer) observer->notifySeekDone(sec);
}

void QAVContext::notifyDuration(double sec)
{
    if (observer) observer->notifyDuration(sec);
}

void QAVContext::notifyState(int st)
{
    if (observer) observer->notifyState(st);
}

void QAVContext::notifyError(const std::string &m)
{
    if (observer) observer->notifyError(m);
}

void QAVContext::notifyFinished()
{
    if (observer) observer->notifyFinished();
}
