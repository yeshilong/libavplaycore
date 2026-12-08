#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <utility>

#include "queuepacket.h"
#include "qavpacket.h"

#define MAX_QUPKT_CNT   25
#define MAX_QUPKT_SIZE (15 * 1024 * 1024)

namespace {
const std::chrono::milliseconds kWaitSlice(50);
}

struct QueuePacket::DataPrivate
{
public:
    mutable std::mutex      m_mutex;
    std::condition_variable m_cond;
    std::deque<QAVPacket>   m_pkts;
    int                     m_capacity{MAX_QUPKT_CNT};
    int64_t                 m_bytes{0};
    int64_t                 m_duration{0};
    bool                    m_aborted{false};
    std::atomic<bool>      *m_interrupt{nullptr};
};

QueuePacket::QueuePacket(): d(new DataPrivate())
{
}

QueuePacket::~QueuePacket() = default;

void QueuePacket::setInterruptFlag(std::atomic<bool> *flag)
{
    d->m_interrupt = flag;
}

void QueuePacket::Flush()
{
    std::lock_guard<std::mutex> locker(d->m_mutex);
    d->m_pkts.clear();

    d->m_bytes    = 0;
    d->m_duration = 0;
    d->m_aborted  = false;
    d->m_cond.notify_all();
}

void QueuePacket::Abort()
{
    {
        std::lock_guard<std::mutex> locker(d->m_mutex);
        d->m_aborted = true;
    }
    d->m_cond.notify_all();
}

int QueuePacket::PutPacket(QAVPacket pkt)
{
    if (!pkt.isValid())
        return 0;

    const int64_t nbytes = pkt.size();
    const int64_t ndur   = pkt.duration();

    std::unique_lock<std::mutex> locker(d->m_mutex);
    while (d->m_pkts.size() >= size_t(d->m_capacity) && !d->m_aborted
           && !(d->m_interrupt && d->m_interrupt->load())) {
        d->m_cond.wait_for(locker, kWaitSlice);
    }
    if (d->m_aborted) {
        return -1;
    }
    if (d->m_interrupt && d->m_interrupt->load()) {
        return -2;
    }

    d->m_bytes    += nbytes;
    d->m_duration += ndur;
    d->m_pkts.push_back(std::move(pkt));
    d->m_cond.notify_one();

    return 1;
}

int QueuePacket::GetPacket(QAVPacket &out)
{
    std::unique_lock<std::mutex> locker(d->m_mutex);

    while (d->m_pkts.empty()) {
        if (d->m_aborted) return 0;
        d->m_cond.wait_for(locker, kWaitSlice);
    }

    out = std::move(d->m_pkts.front());
    d->m_pkts.pop_front();

    d->m_bytes    -= out.size();
    d->m_duration -= out.duration();

    d->m_cond.notify_one();

    return 1;
}

void QueuePacket::setCapacity(int n)
{
    {
        std::lock_guard<std::mutex> locker(d->m_mutex);
        d->m_capacity = n > 0 ? n : 1;
    }
    d->m_cond.notify_all();
}

int QueuePacket::capacity() const
{
    std::lock_guard<std::mutex> locker(d->m_mutex);
    return d->m_capacity;
}

int QueuePacket::count() const
{
    std::lock_guard<std::mutex> locker(d->m_mutex);
    return int(d->m_pkts.size());
}

int64_t QueuePacket::bytes() const
{
    std::lock_guard<std::mutex> locker(d->m_mutex);
    return d->m_bytes;
}

bool QueuePacket::isAborted() const
{
    std::lock_guard<std::mutex> locker(d->m_mutex);
    return d->m_aborted;
}
