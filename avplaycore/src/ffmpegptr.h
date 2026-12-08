#ifndef FFMPEGPTR_H
#define FFMPEGPTR_H

#include <memory>

extern "C"{
#include "libavcodec/avcodec.h"
}

template <typename T, void (*FreeFn)(T **)>
struct AVDeleter{void operator()(T *p) const{if(p) FreeFn(&p);} };
typedef std::unique_ptr<AVFrame       ,AVDeleter<AVFrame       ,av_frame_free>>        AVFramePtr;
typedef std::unique_ptr<AVPacket      ,AVDeleter<AVPacket      ,av_packet_free>>       AVPacketPtr;
typedef std::unique_ptr<AVCodecContext,AVDeleter<AVCodecContext,avcodec_free_context>> AVCodecCtxPtr;

#endif // FFMPEGPTR_H
