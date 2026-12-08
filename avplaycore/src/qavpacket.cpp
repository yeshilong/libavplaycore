#include "qavpacket.h"
#include "ffmpegptr.h"

extern "C" {
#include "libavcodec/avcodec.h"
}

struct QAVPacket::DataPrivate
{
public:
    AVPacketPtr packet;
    int         serial{-1};
};

QAVPacket::QAVPacket(AVPacket *src, int nserial)
    : d(std::make_shared<DataPrivate>())
{
    d->packet.reset(av_packet_alloc());
    d->serial = nserial;
    if (d->packet && src)
        av_packet_move_ref(d->packet.get(), src);
}

//{}

bool QAVPacket::isValid() const
{
    return d && d->packet;
}

bool QAVPacket::isNull() const
{
    return !isValid() || !d->packet->buf;
}

int QAVPacket::serial() const
{
    return d ? d->serial : -1;
}

void QAVPacket::setSerial(int s)
{
    if (d)
        d->serial = s;
}

int64_t QAVPacket::size() const
{
    return isValid() ? d->packet->size : 0;
}

int64_t QAVPacket::duration() const
{
    return isValid() ? d->packet->duration : 0;
}

bool QAVPacket::movePacketRef(AVPacket *dst)
{
    if (!isValid() || !dst)
        return false;

    av_packet_unref(dst);
    av_packet_move_ref(dst, d->packet.get());
    return true;
}
