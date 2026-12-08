#ifndef VIDEODECODE_H
#define VIDEODECODE_H

#include <atomic>
#include <string>
#include "decodebase.h"

extern "C" {
#include "libavutil/pixfmt.h"
}

struct AVFrame;
struct AVPacket;
struct AVCodec;
struct AVCodecContext;
struct AVBufferRef;

class  StopToken;
class  TaskThread;
class  ObserverVideo;

class DecodeVideo :public DecodeBase
{
public:
    explicit DecodeVideo(QAVContext &ctx);
    ~DecodeVideo() override;

    void startLoop() override;
    void closeLoop() override;
    bool openDecode();

    void setHWDecode(bool on) { m_hwWant = on; }
    bool hardwareActive() const { return m_hwActive.load(); }
    void setObserver(ObserverVideo* obs){obsVideo=obs;}

private:
    void loopDecode(const StopToken &tok);
    void loopOutPut(const StopToken &tok);

    int  decodeFrame(AVFrame *frame, AVPacket *slot, bool &pending);

    bool     attachHardware(AVCodecContext *ctx, const AVCodec *codec);
    AVFrame *downloadFrame(const AVFrame *hw);
    void     closeHardware();
    static AVPixelFormat pickHwFormat(AVCodecContext *ctx, const AVPixelFormat *fmts);

    bool openFail(const std::string &why);

private:
    TaskThread    *threadDec{nullptr};
    TaskThread    *threadOut{nullptr};
    ObserverVideo *obsVideo{nullptr};

    AVBufferRef  *m_hwDev{nullptr};
    AVPixelFormat m_hwPixFmt{AV_PIX_FMT_NONE};
    int           m_hwDevType{0};
    bool          m_hwWant{true};
    std::atomic<bool> m_hwActive{false};
    std::atomic<int>  m_dlFail{0};
    uint64_t m_dlCost{0};
    int      m_dlCount{0};

    bool  m_opened{false};
    double m_sync_min{0.015};
    double m_sync_max{0.10};

};

#endif // VIDEODECODE_H
