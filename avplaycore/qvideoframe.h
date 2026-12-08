#ifndef QVFRAME_H
#define QVFRAME_H

#include "libexport.h"

#include <cstdint>
#include <memory>

struct AVFrame;

class LIBAVPLAYCORE QVideoFrame
{
public:
    enum SampleLayout {
        LAYOUT_UNKNOWN     = 0,
        LAYOUT_PLANAR      = 1,
        LAYOUT_SEMI_PLANAR = 2,
        LAYOUT_PACKED      = 3
    };

    enum ChromaSubsampling {
        CHROMA_UNKNOWN = 0,
        CHROMA_MONO    = 1,
        CHROMA_420     = 2,
        CHROMA_422     = 3,
        CHROMA_444     = 4
    };

    enum ChromaSiting {
        SITING_UNSPECIFIED = 0,
        SITING_LEFT        = 1,
        SITING_CENTER      = 2,
        SITING_TOPLEFT     = 3,
        SITING_TOP         = 4,
        SITING_BOTTOMLEFT  = 5,
        SITING_BOTTOM      = 6
    };

    enum ColorRange {
        RANGE_UNKNOWN = 0,
        RANGE_LIMITED = 1,    // 16-235
        RANGE_FULL    = 2     // 0-255
    };

    enum ColorSpace {
        CSP_UNKNOWN = 0,
        CSP_BT601    = 1,
        CSP_BT709    = 2,     // BT.709
        CSP_BT2020   = 3
    };

    enum ColorTransfer {
        TRC_UNKNOWN = 0,
        TRC_BT709   = 1,
        TRC_GAMMA22 = 2,      // sRGB / 2.2 / IEC61966-2-1
        TRC_GAMMA28 = 3,
        TRC_BT601   = 4,      // SMPTE170M
        TRC_LINEAR  = 5,
        TRC_PQ      = 6,
        TRC_HLG     = 7       // ARIB STD-B67
    };

    enum ColorPrimaries {
        PRI_UNKNOWN = 0,
        PRI_BT709   = 1,
        PRI_BT601   = 2,
        PRI_BT2020  = 3,
        PRI_DCI_P3  = 4,   // SMPTE431 DCI-P3 / SMPTE432 Display-P3
        PRI_FILM    = 5
    };

    enum FrameKind {
        KIND_UNKNOWN = 0,
        KIND_CPU     = 1,
        KIND_GPU     = 2
    };

    enum PlaneRole {
        ROLE_UNKNOWN = 0,
        ROLE_Y       = 1,
        ROLE_U       = 2,
        ROLE_V       = 3,   // Cr
        ROLE_UV      = 4,
        ROLE_A       = 5,
        ROLE_PACKED  = 6
    };

    struct Plane {
        const uint8_t *data    {nullptr};
        int           stride   {0};
        int           texelRow {0};
        int           width    {0};
        int           height   {0};
        int           channels {1};
        int           role     {0};
    };

    QVideoFrame() = default;
    QVideoFrame(AVFrame *owned, double pts, double duration, int serial, int64_t produceUs);

    bool   isValid()      const;
    double pts()          const;
    double duration()     const;
    int    serial()       const;
    int64_t produceUs() const;
    void    setProduced(int64_t us);

    int               width()      const;
    int               height()     const;

    SampleLayout      layout()       const;
    ChromaSubsampling chroma()       const;
    ColorRange        colorRange()   const;
    ChromaSiting      chromaSiting() const;
    ColorSpace        colorSpace()   const;
    ColorTransfer     colorTransfer()const;
    ColorPrimaries    colorPrimaries()const;
    float             maxLuminance() const;
    FrameKind         kind()         const;
    int               bitDepth()   const;
    float             sampleScale()const;
    int               planeCount() const;
    Plane             plane(int i) const;

    AVFrame *takeFrame();

private:
    struct DataPrivate;
    std::shared_ptr<DataPrivate> d;
};

#endif // QVFRAME_H
