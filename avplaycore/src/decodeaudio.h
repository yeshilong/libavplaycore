#ifndef AUDIODECODE_H
#define AUDIODECODE_H

#include "decodebase.h"
#include <atomic>
#include <cstdint>
#include <string>

struct AVFrame;
struct AVPacket;
struct AVRational;
struct SwrContext;
struct AVFilterGraph;
struct AVFilterContext;

class TaskThread;
class StopToken;
class AudioOutPut;
class ObserverAudio;

class DecodeAudio :public DecodeBase
{
public:
    explicit DecodeAudio(QAVContext &ctx);
    ~DecodeAudio() override;

    void startLoop() override;
    void closeLoop() override;

    bool openDecode();
    void stopDecode();

    void setObserver(ObserverAudio *obs) { obsAudio = obs; }

private:
    void loopDecode(const StopToken &tok);
    void loopOutPut(const StopToken &tok);

    // >0 produced a frame, 0 nothing available yet, <0 error (the code is
    // propagated from FFmpeg). It cannot be a bool: the error path would collapse
    // into "true", and the caller's ret<0 branch would never fire.
    int decodeFrame(AVFrame *frame, AVPacket *slot, bool &pending);

    void closeDevice();
    bool reportError(const std::string &why);
    void refreshClock();

    int  convertFrame(AVFrame *src, AVFrame *out, bool &consumed, bool flush);
    int  convertSwr(AVFrame *src, AVFrame *out);
    void freeTempoGraph();
    int  buildTempoGraph(int speed_pm);
    int  pullTempo(AVFrame *out);

private:
    TaskThread *threadDec{nullptr};
    TaskThread *threadOut{nullptr};

    ObserverAudio *obsAudio{nullptr};

    AVRational *m_src_tb_next{nullptr};
    int64_t     m_src_pts_next;
    int64_t     m_swr_pts_next;
    SwrContext *m_swr{nullptr};
    bool        m_anchored{false};

    AVFilterGraph   *m_tempo_graph{nullptr};
    AVFilterContext *m_tempo_src{nullptr};        // abuffer
    AVFilterContext *m_tempo_sink{nullptr};       // abuffersink
    int     m_tempo_speed{100};
    int64_t m_tempo_in_origin;
    int64_t m_tempo_out_origin;
    int64_t m_tempo_out_pts_next;
    bool    m_conv_eof{false};
    AVFrame *m_conv_frm{nullptr};

    AudioOutPut *m_out{nullptr};

    int      m_out_rate{0};
    int      m_out_ch{0};
    int      m_out_frame_bytes{0};

    bool   m_pts_anchor{false};
    double m_pts_base{0.0};
    double m_pos_smooth{0.0};
    int    m_serial_out{-1};
    double m_spd_clk{1.0};

};

#endif // AUDIODECODE_H
