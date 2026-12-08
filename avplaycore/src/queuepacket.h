#ifndef PACKETQUEUE_H
#define PACKETQUEUE_H

#include <atomic>
#include <cstdint>
#include <memory>

class QAVPacket;

class QueuePacket
{
public:
    QueuePacket();
    ~QueuePacket();

    QueuePacket(const QueuePacket &) = delete;
    QueuePacket &operator=(const QueuePacket &) = delete;

    int PutPacket(QAVPacket pkt);
    int GetPacket(QAVPacket &out);

    void Abort();
    void Flush();

    void setInterruptFlag(std::atomic<bool> *flag);

    void    setCapacity(int n);
    int     capacity() const;
    int     count() const;
    int64_t bytes() const;
    bool    isAborted() const;

private:
    struct DataPrivate;
    std::unique_ptr<DataPrivate> d;

};

#endif // PACKETQUEUE_H
