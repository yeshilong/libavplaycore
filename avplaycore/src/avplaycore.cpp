
#include "avlog.h"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <mutex>

#include "qavcontext.h"
#include "avplaycore.h"
#include "decodestream.h"
#include "decodevideo.h"
#include "decodeaudio.h"
#include "ffmpegptr.h"

extern "C" {
#include "libavdevice/avdevice.h"
#include "libavformat/avformat.h"
#include "libavutil/avutil.h"
#include "libavutil/time.h"
}

static void FFmpegInit()
{
    static std::once_flag flag;
    std::call_once(flag, []{
        avdevice_register_all();
        avformat_network_init();
    });
}
static std::string avErrText(int err)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(err, buf, sizeof(buf));
    return std::string(buf);
}

static int interruptCb(void *opaque)
{
    QAVContext *ctx = static_cast<QAVContext *>(opaque);
    return (ctx && ctx->abort_req.load()) ? 1 : 0;
}

struct AVPlayCore::DataPrivate
{
    std::unique_ptr<QAVContext>   m_ctx;
    std::unique_ptr<DecodeStream> m_decStream;//m_decStream
    std::unique_ptr<DecodeVideo>  m_decVideo;
    std::unique_ptr<DecodeAudio>  m_decAudio;

    bool hasVideo{false};
    bool hasAudio{false};

    //std::atomic<int> m_workers{0};

    std::atomic<int> m_gen{0};
    //ObserverVideo   *m_sink{nullptr};

    std::string m_file;       // UTF-8
    double  m_speed{1.0};     // 0.25 ~ 4.0
    int     m_volume{100};
    bool    m_hwDecode{true};

};

AVPlayCore::AVPlayCore() : d(new DataPrivate())
{
    d->m_ctx.reset(new QAVContext());
    d->m_decStream.reset(new DecodeStream(*d->m_ctx));
    d->m_decAudio.reset(new DecodeAudio(*d->m_ctx));
    d->m_decVideo.reset(new DecodeVideo(*d->m_ctx));
}

AVPlayCore::~AVPlayCore()
{
    stop(true);
    delete d;
    d = nullptr;
}

void AVPlayCore::play(const std::string &file, double seekSec)
{
    stop(false);

    if (file.empty()) return;

    if (!openMedia(file, seekSec)) {
        AV_ERROR("open failed: %s", file.c_str());
        d->m_ctx->notifyDuration(0.0);
    }
    d->m_file = file;
}

void AVPlayCore::stop(bool exit)
{
    d->hasVideo = false;
    d->hasAudio = false;
    d->m_ctx->m_workers = 0;
    d->m_ctx->abort_req = true;
    d->m_ctx->pause_req = false;
    d->m_ctx->audio_pq.Abort();
    d->m_ctx->video_pq.Abort();
    d->m_ctx->audio_fq.Abort();
    d->m_ctx->video_fq.Abort();

    if (d->m_decStream) d->m_decStream->closeLoop();
    if (d->m_decVideo) d->m_decVideo->closeLoop();
    if (d->m_decAudio) d->m_decAudio->closeLoop();

    d->m_ctx->closeMedia();
    d->m_ctx->clear();

    if (!exit) d->m_ctx->setState(CTRL_STOP);
    else       d->m_ctx->m_state = CTRL_STOP ;
}

bool AVPlayCore::pause()
{
    if (!alive()) return d->m_ctx->m_state==CTRL_PAUSE;

    bool pause = (d->m_ctx->m_state != CTRL_PAUSE);
    d->m_ctx->pause_req = pause;

    if (pause) {
        d->m_ctx->audio_clk.set_paused(true);
        d->m_ctx->video_clk.set_paused(true);
    } else {
        d->m_ctx->video_clk.set_paused(false);
    }
    d->m_ctx->setState(pause ? CTRL_PAUSE : CTRL_PLAY);
    return pause;
}

void AVPlayCore::setSpeed(double val)
{
    if (std::isnan(val)) return;
    if (val < 0.25) val = 0.25;
    if (val > 4.0)  val = 4.0;
    d->m_speed = val;
    if (d->m_ctx){
        d->m_ctx->speed = int(val * 100.0 + 0.5);
    }
}

void AVPlayCore::setVolume(int val)
{
    d->m_volume = val < 0 ? 0 : (val > 100 ? 100 : val);
    if (d->m_ctx) d->m_ctx->volume = d->m_volume;
}

void AVPlayCore::setHWDecode(bool on)
{
    d->m_hwDecode = on;
    if(d->m_decVideo) d->m_decVideo->setHWDecode(on);
}

bool AVPlayCore::isHWDecode() const
{
    return d->m_decVideo && d->m_decVideo->hardwareActive();
}

void AVPlayCore::seek(double sec)
{
    if (!d->m_ctx || !d->m_ctx->format_ctx)return;
    if (d->m_ctx->duration > 0.0 && sec > d->m_ctx->duration)
        sec = d->m_ctx->duration;
    if (sec < 0.0) sec = 0.0;

    if (alive() && d->m_decStream) {
        d->m_decStream->requestSeek(sec);
        d->m_ctx->setState(d->m_ctx->m_state==CTRL_PAUSE ?CTRL_PAUSE :CTRL_PLAY);
        return;
    }

    if (restartMedia(sec)) {
        d->m_ctx->setState(CTRL_PLAY);
        return;
    }
    if (!d->m_file.empty())
        play(d->m_file, sec);
}

void AVPlayCore::attachObserverVideo(ObserverVideo *obs)
{
    d->m_decVideo->setObserver(obs);
}

void AVPlayCore::attachObserverAudio(ObserverAudio *obs)
{
    d->m_decAudio->setObserver(obs);
}

void AVPlayCore::attachObserverPlay(ObserverPlay *obs)
{
    d->m_ctx->observer = obs;
}

void AVPlayCore::setLogHandler(FuncAVLog fu)
{
    AVLOG::setLogHandler(fu);
}

bool AVPlayCore::alive()
{
    return d->m_ctx->m_workers.load() > 0;
}

double AVPlayCore::position() const
{
    const int serial = d->m_ctx->serial.load();

    double pos = d->m_ctx->masterClock(serial);
    if (std::isnan(pos)) pos = d->m_ctx->audio_clk.get_clock(serial);
    if (std::isnan(pos)) pos = d->m_ctx->video_clk.get_clock(serial);
    if (std::isnan(pos)) return NAN;

    pos -= d->m_ctx->start_sec;
    if (pos < 0.0) pos = 0.0;
    if (d->m_ctx->duration > 0.0 && pos > d->m_ctx->duration) pos = d->m_ctx->duration;
    return pos;
}

double AVPlayCore::duration() const
{
    return d->m_ctx->duration;
}

bool AVPlayCore::openMedia(const std::string &file, double start_sec)
{
    FFmpegInit();

    d->m_ctx->closeMedia();
    d->m_ctx->clear();
    d->m_ctx->abort_req= false;
    d->m_ctx->filename = file;

    d->m_ctx->speed  = int(d->m_speed * 100.0 + 0.5);
    d->m_ctx->volume = d->m_volume;

    d->m_ctx->audio_pq.setInterruptFlag(&d->m_ctx->seek_req);
    d->m_ctx->video_pq.setInterruptFlag(&d->m_ctx->seek_req);

    const char *fname = file.c_str();

    d->m_ctx->format_ctx = avformat_alloc_context();
    if (!d->m_ctx->format_ctx)
        return openFail(std::string("out of memory: cannot allocate demux context"));

    d->m_ctx->format_ctx->flags |= AVFMT_FLAG_GENPTS;
    d->m_ctx->format_ctx->interrupt_callback.opaque   = d->m_ctx.get();
    d->m_ctx->format_ctx->interrupt_callback.callback = interruptCb;

    int ret = avformat_open_input(&d->m_ctx->format_ctx, fname, d->m_ctx->format_ctx->iformat, nullptr);
    if (ret < 0)
        return openFail(AVLOG::format("cannot open media file: %s", avErrText(ret).c_str()));

    ret = avformat_find_stream_info(d->m_ctx->format_ctx, nullptr);
    if (ret < 0)
        return openFail(AVLOG::format("cannot read stream info: %s", avErrText(ret).c_str()));
    av_dump_format(d->m_ctx->format_ctx, 0, fname, 0);   // print format info

    d->m_ctx->duration  = (d->m_ctx->format_ctx->duration   != AV_NOPTS_VALUE)
                     ? d->m_ctx->format_ctx->duration   / (double)AV_TIME_BASE : 0.0;
    d->m_ctx->start_sec = (d->m_ctx->format_ctx->start_time != AV_NOPTS_VALUE)
                     ? d->m_ctx->format_ctx->start_time / (double)AV_TIME_BASE : 0.0;
    AV_INFO("duration %.3fs  start offset %.3fs", d->m_ctx->duration, d->m_ctx->start_sec);

    if (start_sec > 0.0)
    {
        int64_t ts = int64_t((start_sec + d->m_ctx->start_sec) * AV_TIME_BASE);
        if (avformat_seek_file(d->m_ctx->format_ctx, -1, INT64_MIN, ts, INT64_MAX,
                               AVSEEK_FLAG_BACKWARD) < 0)
            AV_WARN("seek on open failed, starting from the beginning");
    }

    d->m_ctx->video_best = av_find_best_stream(d->m_ctx->format_ctx, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    d->m_ctx->audio_best = av_find_best_stream(d->m_ctx->format_ctx, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (d->m_ctx->video_best < 0 && d->m_ctx->audio_best < 0)
        return openFail(std::string("no decodable audio or video stream in file"));

    for (int i = 0; i < (int)d->m_ctx->format_ctx->nb_streams; i++) {
        d->m_ctx->format_ctx->streams[i]->discard = AVDISCARD_ALL;
        if (i == d->m_ctx->audio_best) d->m_ctx->format_ctx->streams[i]->discard = AVDISCARD_DEFAULT;
        if (i == d->m_ctx->video_best) d->m_ctx->format_ctx->streams[i]->discard = AVDISCARD_DEFAULT;
    }

    d->m_ctx->serial = 1;

    if (!openTracks()) return openFail(std::string());
    startTracks();

    d->m_ctx->notifyDuration(d->m_ctx->duration);
    d->m_ctx->setState(CTRL_PLAY);
    return true;
}

bool AVPlayCore::restartMedia(double sec)
{
    if (!d->m_ctx || !d->m_ctx->format_ctx) return false;
    if (alive()) return false;

    if (d->m_decStream) d->m_decStream->closeLoop();
    if (d->m_decVideo) d->m_decVideo->closeLoop();
    if (d->m_decAudio) d->m_decAudio->closeLoop();

    d->m_ctx->closeDecoder();

    d->m_ctx->abort_req = false;
    d->m_ctx->pause_req = false;
    d->m_ctx->flushQueues();

    d->m_ctx->audio_clk.reset();
    d->m_ctx->video_clk.reset();

    if (!openTracks()) return false;

    if (d->m_decStream) d->m_decStream->requestSeek(sec);

    startTracks();

    return true;
}

bool AVPlayCore::openTracks()
{
    bool wantVid = (d->m_ctx->video_best >= 0);
    bool wantAud = (d->m_ctx->audio_best >= 0);

    d->m_decVideo->setHWDecode(d->m_hwDecode);

    d->hasVideo = wantVid && d->m_decVideo->openDecode();
    d->hasAudio = wantAud && d->m_decAudio->openDecode();
    if (wantVid && !d->hasVideo) d->m_decVideo->closeLoop();
    if (wantAud && !d->hasAudio) d->m_decAudio->closeLoop();

    AV_INFO("tracks: video_best=%d audio_best=%d wantV=%d hasV=%d wantA=%d hasA=%d",
            d->m_ctx->video_best, d->m_ctx->audio_best,
            int(wantVid), int(d->hasVideo), int(wantAud), int(d->hasAudio));

    if (!d->hasVideo && !d->hasAudio)
        return false;
    d->m_ctx->sync_master =d->hasAudio ?SYNCLOCK_AUDIO :SYNCLOCK_VIDEO;
    return true;
}

void AVPlayCore::startTracks()
{
    d->m_ctx->m_workers = 1+(d->hasVideo?2:0)+(d->hasAudio?2:0);

    if (d->hasVideo) { d->m_decVideo->startLoop();  }
    if (d->hasAudio) { d->m_decAudio->startLoop();}
    d->m_decStream->startLoop();
}

bool AVPlayCore::openFail(const std::string &why)
{
    if (d->m_ctx) {
        d->m_ctx->abort_req = true;
        d->m_ctx->audio_pq.Abort();
        d->m_ctx->video_pq.Abort();
        d->m_ctx->audio_fq.Abort();
        d->m_ctx->video_fq.Abort();

        if (d->m_decVideo) d->m_decVideo->closeLoop();
        if (d->m_decAudio) d->m_decAudio->closeLoop();
        if (d->m_decStream) d->m_decStream->closeLoop();

        d->m_ctx->closeMedia();
    }
    d->m_ctx->m_workers = 0;

    if (!why.empty())
        d->m_ctx->notifyError(why);
    return false;
}
