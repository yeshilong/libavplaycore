#ifndef OBSERVERPLAY_H
#define OBSERVERPLAY_H

#include <string>
#include "libexport.h"


class LIBAVPLAYCORE ObserverPlay
{
public:
    virtual void notifyFinished() = 0;
    virtual void notifyState(int sta) = 0;
    virtual void notifySeekDone(double sec) = 0;
    virtual void notifyDuration(double sec) = 0;
    virtual void notifyError(const std::string &m)=0;//UTF-8
};


class QAudioFrame;
class LIBAVPLAYCORE ObserverAudio
{
public:
    virtual void paintAudio(QAudioFrame frm) = 0;
};


class QVideoFrame;
class LIBAVPLAYCORE ObserverVideo
{
public:
    virtual void paintVedio(QVideoFrame frm) = 0;
};

#endif // OBSERVERPLAY_H
