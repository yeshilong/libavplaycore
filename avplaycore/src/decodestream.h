#ifndef STREAMDEMUX_H
#define STREAMDEMUX_H

#include "decodebase.h"
#include <atomic>

class TaskThread;
class StopToken;

class DecodeStream :public DecodeBase
{
public:
    explicit DecodeStream(QAVContext &ctx);
    ~DecodeStream() override;

    void startLoop() override;
    void closeLoop() override;

    void requestSeek(double sec);

private:
    bool doSeek();
    void loopDemux(const StopToken &tok);

private:
    TaskThread *threadDemux{nullptr};

};

#endif // STREAMDEMUX_H

//start stop
//close open
