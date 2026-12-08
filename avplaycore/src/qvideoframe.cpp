#include "qvideoframe.h"
#include "ffmpegptr.h"

#include <atomic>
#include <limits>

extern "C" {
#include "libavutil/common.h"
#include "libavutil/frame.h"
#include "libavutil/pixdesc.h"
#include "libavutil/pixfmt.h"
#include "libavutil/mastering_display_metadata.h"
}

namespace {

const double kNaN = std::numeric_limits<double>::quiet_NaN();

} // namespace

struct QVideoFrame::DataPrivate
{
public:
    AVFramePtr frame;
    double     pts{kNaN};
    double     duration{0.0};
    int        serial{-1};

    std::atomic<int64_t> produceUs{0};
};

namespace {

const AVPixFmtDescriptor *videoDesc(const AVFrame *f)
{
    if (!f || f->width <= 0 || f->height <= 0 || f->format < 0)
        return nullptr;

    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(AVPixelFormat(f->format));
    if (!desc || (desc->flags & AV_PIX_FMT_FLAG_HWACCEL))
        return nullptr;
    return desc;
}

int countPlanes(const AVPixFmtDescriptor *desc)
{
    int planes = 0;
    for (int i = 0; i < desc->nb_components; ++i)
        if (desc->comp[i].plane + 1 > planes)
            planes = desc->comp[i].plane + 1;
    return planes;
}

} // namespace

QVideoFrame::QVideoFrame(AVFrame *owned, double pts, double duration, int serial, int64_t produceUs)
    : d(std::make_shared<DataPrivate>())
{
    d->frame.reset(owned);
    d->pts        = pts;
    d->duration   = duration;
    d->serial     = serial;
    d->produceUs.store(produceUs, std::memory_order_relaxed);
}

bool QVideoFrame::isValid() const
{
    return d && d->frame;
}

double QVideoFrame::pts() const
{
    return d ? d->pts : kNaN;
}

double QVideoFrame::duration() const
{
    return d ? d->duration : 0.0;
}

int QVideoFrame::serial() const
{
    return d ? d->serial : -1;
}

int64_t QVideoFrame::produceUs() const
{
    return d ? d->produceUs.load(std::memory_order_relaxed) : 0;
}

void QVideoFrame::setProduced(int64_t us)
{
    if (d)
        d->produceUs.store(us, std::memory_order_relaxed);
}

int QVideoFrame::width() const
{
    return (d && d->frame) ? d->frame->width : 0;
}

int QVideoFrame::height() const
{
    return (d && d->frame) ? d->frame->height : 0;
}

QVideoFrame::SampleLayout QVideoFrame::layout() const
{
    const AVPixFmtDescriptor *desc = videoDesc(d ? d->frame.get() : nullptr);
    if (!desc)
        return LAYOUT_UNKNOWN;

    const int planes = countPlanes(desc);
    if (planes <= 0)
        return LAYOUT_UNKNOWN;
    if (planes == 1)
        return LAYOUT_PACKED;

    int compInPlane[4] = {0, 0, 0, 0};
    for (int i = 0; i < desc->nb_components; ++i)
        ++compInPlane[desc->comp[i].plane];

    if (planes == 2 && compInPlane[1] == 2)
        return LAYOUT_SEMI_PLANAR;
    if (compInPlane[0] == 1 && compInPlane[1] == 1)
        return LAYOUT_PLANAR;

    return LAYOUT_UNKNOWN;
}

QVideoFrame::ChromaSubsampling QVideoFrame::chroma() const
{
    const AVPixFmtDescriptor *desc = videoDesc(d ? d->frame.get() : nullptr);
    if (!desc)
        return CHROMA_UNKNOWN;
    if (desc->nb_components == 1 || (desc->flags & AV_PIX_FMT_FLAG_RGB))
        return CHROMA_MONO;

    const int w = desc->log2_chroma_w;
    const int h = desc->log2_chroma_h;
    if (w == 1 && h == 1) return CHROMA_420;
    if (w == 1 && h == 0) return CHROMA_422;
    if (w == 0 && h == 0) return CHROMA_444;
    return CHROMA_UNKNOWN;
}

QVideoFrame::ChromaSiting QVideoFrame::chromaSiting() const
{
    if (!d || !d->frame)
        return SITING_UNSPECIFIED;

    switch (d->frame->chroma_location) {
    case AVCHROMA_LOC_LEFT:       return SITING_LEFT;
    case AVCHROMA_LOC_CENTER:     return SITING_CENTER;
    case AVCHROMA_LOC_TOPLEFT:    return SITING_TOPLEFT;
    case AVCHROMA_LOC_TOP:        return SITING_TOP;
    case AVCHROMA_LOC_BOTTOMLEFT: return SITING_BOTTOMLEFT;
    case AVCHROMA_LOC_BOTTOM:     return SITING_BOTTOM;
    default:                      return SITING_UNSPECIFIED;
    }
}

QVideoFrame::ColorRange QVideoFrame::colorRange() const
{
    const AVPixFmtDescriptor *desc = videoDesc(d ? d->frame.get() : nullptr);
    if (!desc)
        return RANGE_UNKNOWN;
    if (desc->flags & AV_PIX_FMT_FLAG_RGB)
        return RANGE_FULL;

    switch (d->frame->color_range) {
    case AVCOL_RANGE_MPEG: return RANGE_LIMITED;
    case AVCOL_RANGE_JPEG: return RANGE_FULL;
    default: break;
    }

    const char *n = desc->name;
    if (n && n[0] == 'y' && n[1] == 'u' && n[2] == 'v' && n[3] == 'j')
        return RANGE_FULL;

    return RANGE_LIMITED;
}

QVideoFrame::ColorSpace QVideoFrame::colorSpace() const
{
    if (!d || !d->frame)
        return CSP_UNKNOWN;

    switch (d->frame->colorspace) {
    case AVCOL_SPC_BT709: return CSP_BT709;
    case AVCOL_SPC_BT470BG:   // BT601 PAL
    case AVCOL_SPC_SMPTE170M: // BT601 NTSC
        return CSP_BT601;
    case AVCOL_SPC_BT2020_NCL:
    case AVCOL_SPC_BT2020_CL:
        return CSP_BT2020;
    default:
        return CSP_UNKNOWN;
    }
}

QVideoFrame::ColorTransfer QVideoFrame::colorTransfer() const
{
    if (!d || !d->frame)
        return TRC_UNKNOWN;

    switch (d->frame->color_trc) {
    case AVCOL_TRC_BT709:
    case AVCOL_TRC_BT1361_ECG:
    case AVCOL_TRC_BT2020_10:
    case AVCOL_TRC_BT2020_12:
    case AVCOL_TRC_SMPTE240M:
        return TRC_BT709;
    case AVCOL_TRC_GAMMA22:
    case AVCOL_TRC_IEC61966_2_1:
    case AVCOL_TRC_IEC61966_2_4:
    case AVCOL_TRC_SMPTE428:
        return TRC_GAMMA22;
    case AVCOL_TRC_GAMMA28:
        return TRC_GAMMA28;
    case AVCOL_TRC_SMPTE170M:
        return TRC_BT601;
    case AVCOL_TRC_LINEAR:
        return TRC_LINEAR;
    case AVCOL_TRC_SMPTE2084:
        return TRC_PQ;            // HDR10
    case AVCOL_TRC_ARIB_STD_B67:
        return TRC_HLG;
    default:
        return TRC_UNKNOWN;
    }
}

QVideoFrame::ColorPrimaries QVideoFrame::colorPrimaries() const
{
    if (!d || !d->frame)
        return PRI_UNKNOWN;

    switch (d->frame->color_primaries) {
    case AVCOL_PRI_BT709:
        return PRI_BT709;
    case AVCOL_PRI_BT470M:
    case AVCOL_PRI_BT470BG:   // BT601 PAL
    case AVCOL_PRI_SMPTE170M: // BT601 NTSC
    case AVCOL_PRI_SMPTE240M: // SMPTE C
        return PRI_BT601;
    case AVCOL_PRI_BT2020:
        return PRI_BT2020;
    case AVCOL_PRI_SMPTE431:
    case AVCOL_PRI_SMPTE432:  // Display-P3
        return PRI_DCI_P3;
    case AVCOL_PRI_FILM:      // Illuminant C
        return PRI_FILM;
    default:                  // UNSPECIFIED / SMPTE428(XYZ) / EBU3213
        return PRI_UNKNOWN;
    }
}

float QVideoFrame::maxLuminance() const
{
    if (!d || !d->frame)
        return -1.0f;

    for (int i = 0; i < d->frame->nb_side_data; ++i) {
        const AVFrameSideData *sd = d->frame->side_data[i];
        if (sd->type == AV_FRAME_DATA_MASTERING_DISPLAY_METADATA) {
            const auto *md =
                reinterpret_cast<const AVMasteringDisplayMetadata *>(sd->data);
            if (md->has_luminance)
                return float(av_q2d(md->max_luminance));
            return -1.0f;
        }
    }
    return -1.0f;
}

QVideoFrame::FrameKind QVideoFrame::kind() const
{
    if (!d || !d->frame)
        return KIND_UNKNOWN;
    const AVFrame *f = d->frame.get();
    if (f->width <= 0 || f->height <= 0 || f->format < 0)
        return KIND_UNKNOWN;

    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(AVPixelFormat(f->format));
    if (!desc)
        return KIND_UNKNOWN;
    return (desc->flags & AV_PIX_FMT_FLAG_HWACCEL) ? KIND_GPU : KIND_CPU;
}

int QVideoFrame::bitDepth() const
{
    const AVPixFmtDescriptor *desc = videoDesc(d ? d->frame.get() : nullptr);
    return desc ? desc->comp[0].depth : 0;
}

float QVideoFrame::sampleScale() const
{
    const AVPixFmtDescriptor *desc = videoDesc(d ? d->frame.get() : nullptr);
    if (!desc)
        return 1.0f;

    const int depth = desc->comp[0].depth;
    if (depth <= 8)
        return 1.0f;

    const int shift = desc->comp[0].shift < 0 ? 0 : desc->comp[0].shift;
    const int bits  = depth > 16 ? 16 : depth;
    const double denom = double(1 << shift) * double((1 << bits) - 1);
    if (denom <= 0.0)
        return 1.0f;
    return float(65535.0 / denom);
}

int QVideoFrame::planeCount() const
{
    const AVPixFmtDescriptor *desc = videoDesc(d ? d->frame.get() : nullptr);
    return desc ? countPlanes(desc) : 0;
}

QVideoFrame::Plane QVideoFrame::plane(int idx) const
{
    Plane p;
    const AVPixFmtDescriptor *desc = videoDesc(d ? d->frame.get() : nullptr);
    const int planes = desc ? countPlanes(desc) : 0;
    if (!desc || idx < 0 || idx >= planes)
        return p;

    const AVFrame *f = d->frame.get();

    int firstComp = -1;
    int channels  = 0;
    for (int i = 0; i < desc->nb_components; ++i)
    {
        if (desc->comp[i].plane != idx)
            continue;
        if (firstComp < 0)
            firstComp = i;
        ++channels;
    }

    p.data     = f->data[idx];
    p.stride   = f->linesize[idx];
    p.channels = channels > 0 ? channels : 1;

    const int depth = desc->comp[firstComp >= 0 ? firstComp : 0].depth;
    const int bytesPerTexel = p.channels * (depth > 8 ? 2 : 1);
    p.texelRow = (bytesPerTexel > 0) ? p.stride / bytesPerTexel : p.stride;

    if (planes == 1)
        p.role = (p.channels == 1) ? ROLE_Y : ROLE_PACKED;
    else if (!(desc->flags & AV_PIX_FMT_FLAG_RGB))
    {
        if (channels >= 2)
            p.role = (firstComp == 1) ? ROLE_UV : ROLE_UNKNOWN;
        else
        {
            switch (firstComp) {
            case 0:  p.role = ROLE_Y; break;
            case 1:  p.role = ROLE_U; break;
            case 2:  p.role = ROLE_V; break;
            case 3:  p.role = ROLE_A; break;
            default: p.role = ROLE_UNKNOWN; break;
            }
        }
    }

    const bool chromaPlane = !(desc->flags & AV_PIX_FMT_FLAG_RGB)
                             && (firstComp == 1 || firstComp == 2);
    if (chromaPlane) {
        p.width  = AV_CEIL_RSHIFT(f->width,  desc->log2_chroma_w);
        p.height = AV_CEIL_RSHIFT(f->height, desc->log2_chroma_h);
    } else {
        p.width  = f->width;
        p.height = f->height;
    }
    return p;
}

AVFrame *QVideoFrame::takeFrame()
{
    if (!d || !d->frame)
        return nullptr;

    if (d.use_count() != 1)
        return nullptr;

    return d->frame.release();
}
