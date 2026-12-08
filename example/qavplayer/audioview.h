#ifndef AUDIOVIEW_H
#define AUDIOVIEW_H

#include <QWidget>

#include <atomic>
#include <cstdint>
#include <vector>

#include "avplayobserver.h"

class QAudioFrame;
class QTimer;

class AudioView : public QWidget, public ObserverAudio
{
    Q_OBJECT
public:
    explicit AudioView(QWidget *parent = nullptr);
    ~AudioView() override;

    void paintAudio(QAudioFrame frm) override;

    void clear();

protected:
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;

private slots:
    void onTick();

private:
    void pullWindow(std::vector<float> &out) const;
    void buildSpectrum(const std::vector<float> &mono, int cols);
    void fftInPlace(std::vector<float> &re, std::vector<float> &im) const;

private:
    static const int kRingSize = 1 << 16;
    static const int kFftSize  = 1024;

    std::vector<float>    m_ring;
    std::atomic<uint64_t> m_writePos{0};
    std::atomic<int>      m_sampleRate{48000};
    std::atomic<int>      m_channels{0};
    std::atomic<bool>     m_needShow{false};

    uint64_t m_lastSeen{0};
    bool     m_hasData{false};
    std::vector<float> m_wave;
    std::vector<float> m_spec;
    std::vector<float> m_hann;
    std::vector<float> m_re, m_im;

    QTimer *m_timer{nullptr};
};

#endif // AUDIOVIEW_H
