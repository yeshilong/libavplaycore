#ifndef FFMPEGSTATE_H
#define FFMPEGSTATE_H

#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>

#include "queuepacket.h"
#include "queueframe.h"

enum {
    SYNCLOCK_AUDIO=0,
    SYNCLOCK_VIDEO,
    SYNCLOCK_EXTER,
};

extern "C"{
#include "libavcodec/avcodec.h"
#include "libavutil/time.h"
#include "libavutil/samplefmt.h"
#include "libavutil/channel_layout.h"
#include "libavformat/avformat.h"
}

class AVClock
{
public:
    double pts{0.0};           /* clock base */
    double pts_drift{0.0};     /* clock base minus time at which we updated the clock */
    double last_updated{0.0};
    double pts_paused{0.0};
    int    serial_clk{-1};     /* clock is based on a packet with this serial */
    std::atomic<int> paused{0};

    mutable std::mutex m_mutex;

    void set_clock(double npts, int nserial)
    {
        double time=av_gettime_relative()/1000000.0;
        std::lock_guard<std::mutex> locker(m_mutex);

        if (paused.load() &&nserial==serial_clk)
            return;
        pts          = npts;
        pts_drift    = pts - time;
        last_updated = time;
        serial_clk   = nserial;
    }

    double get_clock(int nserial) const
    {
        std::lock_guard<std::mutex> locker(m_mutex);
        if(nserial!=serial_clk) return NAN;
        if(paused.load()) return pts_paused;
        return pts_drift + av_gettime_relative()/1000000.0;
    }

    void set_paused(bool on)
    {
        std::lock_guard<std::mutex> locker(m_mutex);
        if (on)
        {
            if (!paused.load()) {
                pts_paused = pts_drift + av_gettime_relative()/1000000.0;
                paused.store(1);
            }
        }
        else
        {
            if (paused.load()) {
                paused.store(0);
                pts       = pts_paused;
                pts_drift = pts - av_gettime_relative()/1000000.0;
            }
        }
    }

    void reset()
    {
        std::lock_guard<std::mutex> locker(m_mutex);
        pts          = 0.0;
        pts_drift    = 0.0;
        last_updated = 0.0;
        pts_paused   = 0.0;
        serial_clk   = -1;
        paused.store(0);
    }
};

class AudioParams
{
public:
    AVChannelLayout ch_layout;
    int  freq{0};
    AVSampleFormat fmt{AV_SAMPLE_FMT_NONE};
    int  frame_size{0};
    int  bytes_per_sec{0};

    AudioParams(){memset(&ch_layout, 0, sizeof(ch_layout)); }
    AudioParams(const AudioParams &) = delete;
    AudioParams &operator=(const AudioParams &) = delete;
};

class ObserverPlay;
class QAVContext
{
public:
    QAVContext() = default;
   ~QAVContext();
    QAVContext(const QAVContext &) = delete;
    QAVContext &operator=(const QAVContext &) = delete;

    void clear();
    void flushQueues();
    void closeDecoder();
    void closeMedia();
    double masterClock(int nserial) const;
    int delWorker();

    void setState(int st);

    void notifySeekDone(double sec);
    void notifyDuration(double sec);
    void notifyState(int st);
    void notifyError(const std::string &m);
    void notifyFinished();

public:
    std::string filename;
    std::atomic<int> m_workers{0};
    std::atomic<int> m_state{0};

    ObserverPlay *observer{nullptr};

    std::atomic<bool> abort_req{false};
    std::atomic<bool> pause_req{false};
    std::atomic<bool> seek_req{false};
    std::atomic<bool> finish_video{true};
    std::atomic<bool> finish_audio{true};
    std::atomic<int>  speed{100};
    std::atomic<int>  volume{100};
    std::atomic<int>  serial{1};

    std::atomic<int64_t> seek_pos{0};
    std::atomic<int64_t> seek_rel{0};
    int seek_flags{AVSEEK_FLAG_BACKWARD};
    std::atomic<double>  drop_until{-1.0};

    double duration {0.0};
    double start_sec{0.0};

    AVFormatContext *format_ctx{nullptr};
    AVCodecContext  *dec_vid_ctx{nullptr};
    AVCodecContext  *dec_aud_ctx{nullptr};
    AVStream        *video_st{nullptr};
    AVStream        *audio_st{nullptr};
    int video_best{-1};
    int audio_best{-1};

    QueuePacket video_pq;
    QueuePacket audio_pq;
    QueueVFrame video_fq;
    QueueAFrame audio_fq;

    AVClock audio_clk;
    AVClock video_clk;

    AudioParams audpar_ent;
    AudioParams audpar_out;

    int sync_master{SYNCLOCK_AUDIO};
};

#endif // FFMPEGSTATE_H
