#ifndef QAVPACKET_H
#define QAVPACKET_H

#include <cstdint>
#include <memory>

struct AVPacket;

class QAVPacket
{
public:
    QAVPacket() = default;

    QAVPacket(AVPacket *src, int nserial);

    //explicit QAVPacket(int nserial);

    bool isValid() const;
    bool isNull()  const;

    int  serial() const;
    void setSerial(int s);

    int64_t size() const;
    int64_t duration() const;

    bool movePacketRef(AVPacket *dst);

private:
    struct DataPrivate;
    std::shared_ptr<DataPrivate> d;
};

#endif // QAVPACKET_H
