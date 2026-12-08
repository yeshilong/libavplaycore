#ifndef QAFRAME_H
#define QAFRAME_H

#include "libexport.h"

#include <cstdint>
#include <memory>

struct AVFrame;

class LIBAVPLAYCORE QAudioFrame
{
public:
    QAudioFrame() = default;
    QAudioFrame(AVFrame *owned, double pts, double duration, int serial, int64_t produceUs);

    bool    isValid()      const;
    double  pts()          const;
    double  duration()     const;
    int     serial()       const;
    int64_t produceUs()    const;
    void    setProduced(int64_t us);

    int sampleRate()        const;  // Hz
    int channels()          const;
    int sampleFmt()         const;
    int samplesPerChannel() const;
    int bytesPerSample()    const;
    bool isPlanar()         const;

    int             planeCount() const;
    const uint8_t  *data(int plane = 0) const;

private:
    struct DataPrivate;
    std::shared_ptr<DataPrivate> d;
};

#endif // QAFRAME_H
