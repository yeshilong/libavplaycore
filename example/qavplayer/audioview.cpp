#include "audioview.h"

#include <QPainter>
#include <QTimer>

#include <algorithm>
#include <cmath>

#include "qaudioframe.h"

namespace {

const double kPi = 3.14159265358979323846;

enum SampleFmtId {
    FMT_U8 = 0, FMT_S16, FMT_S32, FMT_FLT, FMT_DBL,
    FMT_U8P, FMT_S16P, FMT_S32P, FMT_FLTP, FMT_DBLP,
    FMT_S64, FMT_S64P
};

inline float toFloat(const uint8_t *p, int fmt, int idx)
{
    switch (fmt) {
    case FMT_U8:
    case FMT_U8P:  return (reinterpret_cast<const uint8_t *>(p)[idx] - 128) / 128.0f;
    case FMT_S16:
    case FMT_S16P: return reinterpret_cast<const int16_t *>(p)[idx] / 32768.0f;
    case FMT_S32:
    case FMT_S32P: return float(reinterpret_cast<const int32_t *>(p)[idx] / 2147483648.0);
    case FMT_FLT:
    case FMT_FLTP: return reinterpret_cast<const float *>(p)[idx];
    case FMT_DBL:
    case FMT_DBLP: return float(reinterpret_cast<const double *>(p)[idx]);
    case FMT_S64:
    case FMT_S64P: return float(double(reinterpret_cast<const int64_t *>(p)[idx])
                                / 9223372036854775808.0);
    default:       return 0.0f;
    }
}

} // namespace

AudioView::AudioView(QWidget *parent)
    : QWidget(parent)
{
    m_ring.assign(kRingSize, 0.0f);

    m_hann.resize(kFftSize);
    for (int i = 0; i < kFftSize; ++i)
        m_hann[i] = float(0.5 - 0.5 * std::cos(2.0 * kPi * i / (kFftSize - 1)));

    m_re.resize(kFftSize);
    m_im.resize(kFftSize);

    hide();

    m_timer = new QTimer(this);
    m_timer->setInterval(33);
    connect(m_timer, &QTimer::timeout, this, &AudioView::onTick);
    m_timer->start();
}

AudioView::~AudioView()
{
}

void AudioView::paintAudio(QAudioFrame frm)
{
    if (!frm.isValid())
        return;

    const int ch  = frm.channels();
    const int ns  = frm.samplesPerChannel();
    const int fmt = frm.sampleFmt();
    if (ch <= 0 || ns <= 0 || fmt < 0)
        return;

    const bool planar = frm.isPlanar();
    const int  nc     = qMin(ch, 32);

    const uint8_t *pcm[32];
    for (int c = 0; c < nc; ++c) {
        pcm[c] = planar ? frm.data(c) : frm.data(0);
        if (!pcm[c])
            return;
    }

    const uint64_t wp = m_writePos.load(std::memory_order_relaxed);
    float *ring = m_ring.data();
    for (int i = 0; i < ns; ++i) {
        float acc = 0.0f;
        for (int c = 0; c < nc; ++c)
            acc += toFloat(pcm[c], fmt, planar ? i : (i * ch + c));
        const float mono = acc / float(nc);
        ring[(wp + uint64_t(i)) & uint64_t(kRingSize - 1)] =
            std::isfinite(mono) ? mono : 0.0f;
    }
    m_writePos.store(wp + uint64_t(ns), std::memory_order_release);

    m_sampleRate.store(frm.sampleRate(), std::memory_order_relaxed);
    m_channels.store(ch, std::memory_order_relaxed);
    m_needShow.store(true, std::memory_order_relaxed);
}

void AudioView::clear()
{
    m_hasData  = false;
    m_lastSeen = m_writePos.load(std::memory_order_acquire);
    hide();
    update();
}

void AudioView::onTick()
{
    const uint64_t wp = m_writePos.load(std::memory_order_acquire);
    if (wp == m_lastSeen)
        return;

    m_lastSeen = wp;
    m_hasData  = true;
    if (m_needShow.exchange(false))
        show();
    update();
}

void AudioView::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    update();
}

void AudioView::pullWindow(std::vector<float> &out) const
{
    const int sr = m_sampleRate.load(std::memory_order_relaxed);
    int want = sr > 0 ? int(sr * 0.06) : 2048;
    want = qBound(512, want, 8192);

    const uint64_t wp      = m_writePos.load(std::memory_order_acquire);
    const uint64_t held    = std::min<uint64_t>(wp, uint64_t(kRingSize));
    const uint64_t n       = std::min<uint64_t>(uint64_t(want), held);
    const uint64_t mask    = uint64_t(kRingSize - 1);

    out.resize(size_t(n));
    for (uint64_t i = 0; i < n; ++i)
        out[size_t(i)] = m_ring[(wp - n + i) & mask];
}

void AudioView::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), QColor(0x10, 0x10, 0x10));

    p.setPen(QPen(QColor(0x24, 0x24, 0x24), 1));
    p.drawLine(0, 0, width() - 1, 0);

    if (!m_hasData) {
        QFont f = font();
        f.setPixelSize(11);
        p.setFont(f);
        p.setPen(QColor(0x66, 0x66, 0x66));
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("No audio data"));
        return;
    }

    pullWindow(m_wave);
    if (m_wave.empty())
        return;

    const int totalH = height() - 2;
    if (totalH < 12)
        return;

    const int infoW = width() >= 360 ? 92 : 0;
    const int drawW = width() - infoW;

    const QRect specR(0, 1, drawW, totalH);

    float peak = 0.0f;
    for (float v : m_wave)
        peak = qMax(peak, std::fabs(v));

    const int sCols = qMax(1, specR.width() / 3);
    buildSpectrum(m_wave, sCols);

    p.setPen(QPen(QColor(255, 255, 255, 16), 1, Qt::DashLine));
    for (int i = 1; i <= 3; ++i) {
        const int y = specR.top() + specR.height() * i / 4;
        p.drawLine(specR.left(), y, specR.right(), y);
    }

    const qreal cw = qreal(specR.width()) / sCols;
    p.setPen(Qt::NoPen);
    for (int x = 0; x < sCols; ++x) {
        const float v = m_spec[size_t(x)];
        if (v < 0.05f)
            continue;
        const qreal h = v * specR.height();
        p.fillRect(QRectF(specR.left() + x * cw, specR.bottom() - h,
                          qMax<qreal>(1.0, cw - 1.0), h),
                   QColor(0x4a, 0x9e, 0xff, 200));
    }

    if (infoW > 0) {
        const int db = int(20.0 * std::log10(qMax(peak, 1e-6f)));
        p.setPen(QPen(QColor(0x24, 0x24, 0x24), 1));
        p.drawLine(drawW, 1, drawW, height() - 1);

        QFont f = font();
        f.setPixelSize(10);
        p.setFont(f);
        p.setPen(QColor(0x80, 0x80, 0x80));

        const QRect ir(drawW + 1, 1, width() - drawW - 2, totalH);
        const int lh = qMax(1, ir.height() / 3);
        const QString lines[3] = {
            QStringLiteral("%1 dBFS").arg(db),
            QStringLiteral("%1 Hz").arg(m_sampleRate.load(std::memory_order_relaxed)),
            QStringLiteral("%1 ch").arg(m_channels.load(std::memory_order_relaxed))
        };
        for (int i = 0; i < 3; ++i) {
            p.drawText(QRect(ir.left(), ir.top() + i * lh, ir.width() - 5, lh),
                       Qt::AlignRight | Qt::AlignVCenter, lines[i]);
        }
    }
}

/* ---------------- FFT ---------------- */

void AudioView::buildSpectrum(const std::vector<float> &mono, int cols)
{
    const int N = kFftSize;
    std::fill(m_re.begin(), m_re.end(), 0.0f);
    std::fill(m_im.begin(), m_im.end(), 0.0f);

    const int take = qMin(N, int(mono.size()));
    const int off  = int(mono.size()) - take;
    for (int i = 0; i < take; ++i)
        m_re[i] = mono[size_t(off + i)] * m_hann[i];

    fftInPlace(m_re, m_im);

    double fs = double(m_sampleRate.load(std::memory_order_relaxed));
    if (fs < 1000.0)
        fs = 48000.0;
    const double fMin = 40.0;
    const double fMax = qMin(fs * 0.45, 16000.0);
    const double lr   = std::log(fMax / fMin);
    const int    hb   = N / 2;

    m_spec.assign(size_t(cols), 0.0f);
    for (int x = 0; x < cols; ++x) {
        const double f0 = fMin * std::exp(lr * x / cols);
        const double f1 = fMin * std::exp(lr * (x + 1) / cols);
        int b0 = int(f0 * N / fs);
        int b1 = int(f1 * N / fs);
        b0 = qBound(1, b0, hb - 1);
        b1 = qBound(b0 + 1, b1, hb);

        float mag = 0.0f;
        for (int b = b0; b < b1; ++b) {
            const float re = m_re[size_t(b)];
            const float im = m_im[size_t(b)];
            mag = qMax(mag, std::sqrt(re * re + im * im));
        }

        const float amp = mag * 4.0f / float(N);
        const float db  = 20.0f * std::log10(amp + 1e-9f);
        m_spec[size_t(x)] = qBound(0.0f, (db + 70.0f) / 70.0f, 1.0f);
    }
}

void AudioView::fftInPlace(std::vector<float> &re, std::vector<float> &im) const
{
    const int n = kFftSize;

    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[size_t(i)], re[size_t(j)]);
            std::swap(im[size_t(i)], im[size_t(j)]);
        }
    }

    for (int len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * kPi / len;
        const double wr  = std::cos(ang);
        const double wi  = std::sin(ang);
        const int    half = len >> 1;
        for (int i = 0; i < n; i += len) {
            double cr = 1.0, ci = 0.0;
            for (int k = 0; k < half; ++k) {
                const int a = i + k;
                const int b = a + half;
                const double vr = double(re[size_t(b)]) * cr - double(im[size_t(b)]) * ci;
                const double vi = double(re[size_t(b)]) * ci + double(im[size_t(b)]) * cr;
                const double ur = double(re[size_t(a)]);
                const double ui = double(im[size_t(a)]);
                re[size_t(a)] = float(ur + vr);
                im[size_t(a)] = float(ui + vi);
                re[size_t(b)] = float(ur - vr);
                im[size_t(b)] = float(ui - vi);

                const double ncr = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = ncr;
            }
        }
    }
}
