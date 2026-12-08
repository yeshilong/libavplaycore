#ifndef AUDIOOUT_H
#define AUDIOOUT_H

#include <cstdint>
#include <string>

struct DataPrivate;
class AudioOutPut
{
public:
    enum class SampleFormat { Unknown, U8, S16, S24, S32, F32 };

    AudioOutPut();
    ~AudioOutPut();

    AudioOutPut(const AudioOutPut &) = delete;
    AudioOutPut &operator=(const AudioOutPut &) = delete;

    bool openAudio(int rate, int channels, int bufferMs = 120);

    bool startAudio();

    void closeAudio();
    void pauseAudio(bool on);

    int rate() const;
    int channels() const;
    int frameBytes() const;
    SampleFormat format() const;

    int internalPendingFrames() const;

    int availableReadFrames() const;
    int writableFrames() const;

    int flushAudio();

    int write(const void *data, int frames);

    uint64_t writtenFrames() const;
    uint64_t consumedFrames() const;

    uint64_t playedFrames() const;

    void setVolume(float v);
    unsigned underruns() const;

    std::string lastError() const;
private:
    void close();
    bool fail(const std::string &msg);

private:
    DataPrivate *d{nullptr};

};

#endif // AUDIOOUT_H
