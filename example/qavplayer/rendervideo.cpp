#include "rendervideo.h"

#include "qvideoframe.h"

#include <QDateTime>
#include <QDebug>

RenderVideo::RenderVideo(QWidget *p) :QOpenGLWidget(p)
{
    m_frame.reset(new QVideoFrame);
}

RenderVideo::~RenderVideo()
{
    QOpenGLContext *ctx = context();
    if (!ctx||!ctx->isValid())return;

    this->makeCurrent();

    releaseTextures();

    m_vao.destroy();
    m_vbo.destroy();

    this->doneCurrent();
}

void RenderVideo::paintVedio(QVideoFrame frame)
{
    if (!frame.isValid())
        return;

    ++m_framesRecv;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (m_lastStatMs == 0) m_lastStatMs = nowMs;
    if (nowMs - m_lastStatMs >= 1000) {
        m_lastStatMs = nowMs;
        qInfo().noquote() << QString("[sink] recv %1  draw %2  %3x%4"
                                     "  layout=%5 chroma=%6 range=%7 depth=%8 serial=%9")
                             .arg(m_framesRecv).arg(m_framesDrawn)
                             .arg(frame.width()).arg(frame.height())                             
                             .arg(int(frame.layout())).arg(int(frame.chroma()))
                             .arg(int(frame.colorRange())).arg(frame.bitDepth())
                             .arg(frame.serial());
    }

    if (m_posted.testAndSetOrdered(0,1))
    {
        *m_frame = std::move(frame);
        QMetaObject::invokeMethod(this,"onPaintFrame",Qt::QueuedConnection);
    }
}

void RenderVideo::onPaintFrame()
{
    const bool drawable = m_frame && m_frame->isValid()
                       && m_frame->kind()   == QVideoFrame::KIND_CPU
                       && m_frame->layout() != QVideoFrame::LAYOUT_UNKNOWN
                       && isValid();

    if (drawable)
    {
        makeCurrent();
        uploadFrame(*m_frame);
        doneCurrent();

        m_layout = m_frame->layout();
        m_range  = m_frame->colorRange();
        m_scale  = m_frame->sampleScale();

        update();
    }
    else if (m_frame)
    {
        static int warned = 0;
        if (warned != m_frame->serial())
        {
            warned = m_frame->serial();
            qWarning().noquote() << QString("[sink] cannot upload frame to texture: kind=%1 layout=%2 %3x%4 "
                                            "(layout=0 means a hw frame; download to CPU first)")
                                    .arg(int(m_frame->kind())).arg(int(m_frame->layout()))
                                    .arg(m_frame->width()).arg(m_frame->height());
        }
    }

    m_posted.storeRelease(0);
}

bool RenderVideo::TexConfig::operator!=(const TexConfig &o) const
{
    if (layout != o.layout || planes != o.planes || bitDepth != o.bitDepth)
        return true;
    for (int i = 0; i < 4; ++i)
        if (w[i] != o.w[i] || h[i] != o.h[i] || ch[i] != o.ch[i])
            return true;
    return false;
}

int RenderVideo::unitOf(int layout, int plane)
{
    if (layout == QVideoFrame::LAYOUT_PACKED)      return 4;
    if (layout == QVideoFrame::LAYOUT_SEMI_PLANAR) return plane == 0 ? 0 : 3;
    return plane;                                                     // planar: 0/1/2
}

void RenderVideo::releaseTextures()
{
    for (int i = 0; i < 4; ++i)
    {
        if (m_tex[i])
        {
            m_tex[i]->destroy();
            delete m_tex[i];
            m_tex[i] = nullptr;
        }
    }
    m_texCount = 0;
    m_cfg      = TexConfig();
}

void RenderVideo::ensureTextures(const QVideoFrame &f)
{
    TexConfig c;
    c.layout   = f.layout();
    c.planes   = f.planeCount();
    c.bitDepth = f.bitDepth() > 8 ? 16 : 8;
    for (int i = 0; i < c.planes && i < 4; ++i)
    {
        const QVideoFrame::Plane p = f.plane(i);
        c.w[i]  = p.width;
        c.h[i]  = p.height;
        c.ch[i] = p.channels;
    }

    if (!(c != m_cfg) && m_texCount == c.planes)
        return;

    releaseTextures();
    m_cfg = c;

    for (int i = 0; i < c.planes && i < 4; ++i)
    {
        if (c.w[i] <= 0 || c.h[i] <= 0)
            continue;

        QOpenGLTexture::TextureFormat fmt;
        if      (c.ch[i] == 4) fmt = QOpenGLTexture::RGBA8_UNorm;
        else if (c.ch[i] == 3) fmt = QOpenGLTexture::RGB8_UNorm;
        else if (c.ch[i] == 2) fmt = (c.bitDepth == 16) ? QOpenGLTexture::RG16_UNorm
                                                        : QOpenGLTexture::RG8_UNorm;
        else                   fmt = (c.bitDepth == 16) ? QOpenGLTexture::R16_UNorm
                                                        : QOpenGLTexture::R8_UNorm;

        m_tex[i] = new QOpenGLTexture(QOpenGLTexture::Target2D);
        m_tex[i]->setSize(c.w[i], c.h[i]);
        m_tex[i]->setMinMagFilters(QOpenGLTexture::LinearMipMapLinear, QOpenGLTexture::Linear);
        m_tex[i]->setFormat(fmt);
        m_tex[i]->allocateStorage();
    }
    m_texCount = c.planes;

    qInfo().noquote() << QString("[sink] textures rebuilt: %1 planes %2bit  Y=%3x%4 U=%5x%6")
                         .arg(c.planes).arg(c.bitDepth)
                         .arg(c.w[0]).arg(c.h[0]).arg(c.w[1]).arg(c.h[1]);
}

void RenderVideo::uploadFrame(const QVideoFrame &f)
{
    ensureTextures(f);

    const int bps = f.bitDepth() > 8 ? 2 : 1;
    const QOpenGLTexture::PixelType ptype = (bps == 1) ? QOpenGLTexture::UInt8
                                                       : QOpenGLTexture::UInt16;

    for (int i = 0; i < m_texCount && i < 4; ++i)
    {
        const QVideoFrame::Plane p = f.plane(i);
        if (!m_tex[i] || !p.data || p.width <= 0 || p.height <= 0)
            continue;

        m_options.setImageHeight(p.height);
        m_options.setRowLength(p.texelRow > 0 ? p.texelRow : p.stride);

        m_options.setAlignment((p.stride % 4 == 0) ? 4 : 1);

        QOpenGLTexture::PixelFormat pfmt;
        if      (p.channels == 4) pfmt = QOpenGLTexture::RGBA;
        else if (p.channels == 3) pfmt = QOpenGLTexture::RGB;
        else if (p.channels == 2) pfmt = QOpenGLTexture::RG;
        else                      pfmt = QOpenGLTexture::Red;

        m_tex[i]->setData(pfmt, ptype, static_cast<const void *>(p.data), &m_options);
    }
}

static GLfloat vertices[] = {
                               1.0f,  1.0f, 0.0f, 1.0f, 1.0f,
                               1.0f, -1.0f, 0.0f, 1.0f, 0.0f,
                               -1.0f, -1.0f, 0.0f, 0.0f, 0.0f,
                               -1.0f,  1.0f, 0.0f, 0.0f, 1.0f
                            };
static GLuint indices[] = {
    0, 1, 3,
    1, 2, 3
};

void RenderVideo::initializeGL()
{
    if (!initializeOpenGLFunctions()) {
        qWarning() << "[RenderVideo] OpenGL 3.3 Core init failed, current context:"
                   << (context() ? context()->format() : QSurfaceFormat());
        return;
    }

    qInfo().noquote() << QString("[RenderVideo] OpenGL %1.%2 %3")
                         .arg(context()->format().majorVersion())
                         .arg(context()->format().minorVersion())
                         .arg(context()->format().profile() == QSurfaceFormat::CoreProfile
                              ? QStringLiteral("Core") : QStringLiteral("Compat"));

    m_program = new QOpenGLShaderProgram(this);
    if (!m_program->addShaderFromSourceFile(QOpenGLShader::Vertex,  ":/shader.vsh"))
        qWarning() << "[RenderVideo] vertex shader compile failed:" << m_program->log();
    if (!m_program->addShaderFromSourceFile(QOpenGLShader::Fragment,":/shader.fsh"))
        qWarning() << "[RenderVideo] fragment shader compile failed:" << m_program->log();
    if (!m_program->link())
        qWarning() << "[RenderVideo] shader link failed:" << m_program->log();

    m_program->bind();
    m_program->setUniformValue("tex_y", 0);
    m_program->setUniformValue("tex_u", 1);
    m_program->setUniformValue("tex_v", 2);
    m_program->setUniformValue("tex_uv", 3);
    m_program->setUniformValue("tex_rgb", 4);

    m_vao.create();
    m_vao.bind();

    m_vbo.create();
    m_vbo.bind();
    m_vbo.allocate(vertices, sizeof(vertices));

    m_ebo.create();
    m_ebo.bind();
    m_ebo.allocate(indices, sizeof(indices));

    m_program->enableAttributeArray(0);
    m_program->enableAttributeArray(1);
    m_program->setAttributeBuffer(0, GL_FLOAT, 0,                   3, 5 * sizeof(GLfloat));
    m_program->setAttributeBuffer(1, GL_FLOAT, 3 * sizeof(GLfloat), 2, 5 * sizeof(GLfloat));

    m_vao.release();

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);

}

void RenderVideo::resizeGL(int w, int h)
{
    glViewport(0, 0, w, h);

}

void RenderVideo::paintGL()
{
    ++m_framesDrawn;

    glClear(GL_COLOR_BUFFER_BIT);

    if (m_layout == QVideoFrame::LAYOUT_UNKNOWN || !m_program || m_texCount <= 0)
        return;

    m_program->bind();
    m_program->setUniformValue("frameLayout", m_layout);
    m_program->setUniformValue("range",       m_range);
    m_program->setUniformValue("sampleScale", m_scale);

    for (int i = 0; i < m_texCount; ++i)
        if (m_tex[i])
            m_tex[i]->bind(unitOf(m_layout, i));

    m_vao.bind();
    glDrawElements(GL_TRIANGLES,
                   6,
                   GL_UNSIGNED_INT,
                   nullptr);
    m_vao.release();

    for (int i = 0; i < m_texCount; ++i)
        if (m_tex[i])
            m_tex[i]->release(unitOf(m_layout, i));

    m_program->release();
}

