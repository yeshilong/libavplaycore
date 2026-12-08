
#include "qvideoframe.h"
#include "qaudioframe.h"
#include "queueframe.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <utility>

namespace {
const std::chrono::milliseconds kWaitSlice(50);
}

struct QueueVFrame::DataPrivate
{
public:
    mutable std::mutex      m_mutex;
    std::condition_variable m_cond;
    std::deque<QVideoFrame> m_frames;
    int                     m_capacity;
    bool                    m_aborted{false};
    explicit DataPrivate(int cap)
        :m_capacity(cap > 0 ? cap : 1){}
};

QueueVFrame::QueueVFrame(int cap):d(new DataPrivate(cap))
{
}

QueueVFrame::~QueueVFrame() = default;

int QueueVFrame::PutFrame(QVideoFrame frm)
{
    if (!frm.isValid()) return 0;

    std::unique_lock<std::mutex> locker(d->m_mutex);

    while (d->m_frames.size() >= size_t(d->m_capacity) && !d->m_aborted) {
        d->m_cond.wait_for(locker, kWaitSlice);
    }
    if (d->m_aborted) {
        return -1;
    }

    d->m_frames.push_back(std::move(frm));
    d->m_cond.notify_one();

    return 0;
}

int QueueVFrame::GetFrame(QVideoFrame &out, bool finish)
{
    std::unique_lock<std::mutex> locker(d->m_mutex);

    while (d->m_frames.empty())
    {
        if (d->m_aborted) return -1;
        if (finish)    return -1;
        if (d->m_cond.wait_for(locker, kWaitSlice) == std::cv_status::timeout)
            return 0;
    }

    out = std::move(d->m_frames.front());
    d->m_frames.pop_front();
    d->m_cond.notify_one();

    return 1;
}

void QueueVFrame::Abort()
{
    {
        std::lock_guard<std::mutex> locker(d->m_mutex);
        d->m_aborted = true;
    }
    d->m_cond.notify_all();
}

void QueueVFrame::Flush()
{
    {
        std::lock_guard<std::mutex> locker(d->m_mutex);
        d->m_frames.clear();
        d->m_aborted = false;
    }
    d->m_cond.notify_all();
}

void QueueVFrame::setCapacity(int n)
{
    {
        std::lock_guard<std::mutex> locker(d->m_mutex);
        d->m_capacity = n > 0 ? n : 1;
    }
    d->m_cond.notify_all();
}

int QueueVFrame::capacity() const
{
    std::lock_guard<std::mutex> locker(d->m_mutex);
    return d->m_capacity;
}

int QueueVFrame::size() const
{
    std::lock_guard<std::mutex> locker(d->m_mutex);
    return int(d->m_frames.size());
}

bool QueueVFrame::isAborted() const
{
    std::lock_guard<std::mutex> locker(d->m_mutex);
    return d->m_aborted;
}

struct QueueAFrame::DataPrivate
{
public:
    mutable std::mutex      m_mutex;
    std::condition_variable m_cond;
    std::deque<QAudioFrame> m_frames;
    int                     m_capacity;
    bool                    m_aborted{false};
    explicit DataPrivate(int cap)
        :m_capacity(cap > 0 ? cap : 1){}
};

QueueAFrame::QueueAFrame(int cap):d(new DataPrivate(cap))
{
}

QueueAFrame::~QueueAFrame() = default;

int QueueAFrame::PutFrame(QAudioFrame frm)
{
    if (!frm.isValid()) return 0;

    std::unique_lock<std::mutex> locker(d->m_mutex);

    while (d->m_frames.size() >= size_t(d->m_capacity) && !d->m_aborted) {
        d->m_cond.wait_for(locker, kWaitSlice);
    }
    if (d->m_aborted) {
        return -1;
    }

    d->m_frames.push_back(std::move(frm));
    d->m_cond.notify_one();

    return 0;
}

int QueueAFrame::GetFrame(QAudioFrame &out, bool finish)
{
    std::unique_lock<std::mutex> locker(d->m_mutex);

    while (d->m_frames.empty())
    {
        if (d->m_aborted) return -1;
        if (finish)    return -1;
        if (d->m_cond.wait_for(locker, kWaitSlice) == std::cv_status::timeout)
            return 0;
    }

    out = std::move(d->m_frames.front());
    d->m_frames.pop_front();
    d->m_cond.notify_one();

    return 1;
}

void QueueAFrame::Abort()
{
    {
        std::lock_guard<std::mutex> locker(d->m_mutex);
        d->m_aborted = true;
    }
    d->m_cond.notify_all();
}

void QueueAFrame::Flush()
{
    {
        std::lock_guard<std::mutex> locker(d->m_mutex);
        d->m_frames.clear();
        d->m_aborted = false;
    }
    d->m_cond.notify_all();
}

void QueueAFrame::setCapacity(int n)
{
    {
        std::lock_guard<std::mutex> locker(d->m_mutex);
        d->m_capacity = n > 0 ? n : 1;
    }
    d->m_cond.notify_all();
}

int QueueAFrame::capacity() const
{
    std::lock_guard<std::mutex> locker(d->m_mutex);
    return d->m_capacity;
}

int QueueAFrame::size() const
{
    std::lock_guard<std::mutex> locker(d->m_mutex);
    return int(d->m_frames.size());
}

bool QueueAFrame::isAborted() const
{
    std::lock_guard<std::mutex> locker(d->m_mutex);
    return d->m_aborted;
}

