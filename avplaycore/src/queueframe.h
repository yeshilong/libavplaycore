#ifndef FRAMEQUEUE_H
#define FRAMEQUEUE_H

#include <memory>

class QAudioFrame;
class QVideoFrame;

class QueueVFrame
{
public:
    explicit QueueVFrame(int cap = 3);
    ~QueueVFrame();

    QueueVFrame(const QueueVFrame &) = delete;
    QueueVFrame &operator=(const QueueVFrame &) = delete;

    int PutFrame(QVideoFrame frm);
    int GetFrame(QVideoFrame &out, bool finish);

    void Abort();
    void Flush();

    void setCapacity(int n);
    int  capacity() const;
    int  size() const;
    bool isAborted() const;

private:
    struct DataPrivate;
    std::unique_ptr<DataPrivate> d;
};

class QueueAFrame
{
public:
    explicit QueueAFrame(int cap = 3);
    ~QueueAFrame();

    QueueAFrame(const QueueAFrame &) = delete;
    QueueAFrame &operator=(const QueueAFrame &) = delete;

    int PutFrame(QAudioFrame frm);
    int GetFrame(QAudioFrame &out, bool finish);

    void Abort();
    void Flush();

    void setCapacity(int n);
    int  capacity() const;
    int  size() const;
    bool isAborted() const;

private:
    struct DataPrivate;
    std::unique_ptr<DataPrivate> d;
};

#endif // FRAMEQUEUE_H
