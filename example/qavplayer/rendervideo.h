#ifndef FRAMERENDER_H
#define FRAMERENDER_H

#include <QOpenGLWidget>
#include <QOpenGLBuffer>
#include <QOpenGLTexture>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLPixelTransferOptions>

#include <QMutex>
#include <QAtomicInt>

#include <memory>

#include "avplayobserver.h"

class QVideoFrame;

class RenderVideo :public QOpenGLWidget,public QOpenGLFunctions_3_3_Core,public ObserverVideo
{
    Q_OBJECT
public:
    explicit RenderVideo(QWidget* p=nullptr);
    ~RenderVideo() override;

    void paintVedio(QVideoFrame frm) override;

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

private slots:
    void onPaintFrame();

private:
    struct TexConfig
    {
        int layout   {0};          // QVideoFrame::SampleLayout
        int planes   {0};
        int bitDepth {0};
        int w[4]     {0,0,0,0};
        int h[4]     {0,0,0,0};
        int ch[4]    {0,0,0,0};

        bool operator!=(const TexConfig &o) const;
    };

    void uploadFrame(const QVideoFrame &f);
    void ensureTextures(const QVideoFrame &f);
    void releaseTextures();

    static int unitOf(int layout, int plane);

private:
    QOpenGLShaderProgram* m_program{nullptr};
    QOpenGLTexture*       m_tex[4]{nullptr,nullptr,nullptr,nullptr};
    QOpenGLPixelTransferOptions m_options;

    TexConfig m_cfg;
    int       m_texCount{0};
    int       m_layout{0};
    int       m_range {0};
    float     m_scale {1.0f};

    QOpenGLVertexArrayObject m_vao;
    QOpenGLBuffer            m_vbo{QOpenGLBuffer::VertexBuffer};
    QOpenGLBuffer            m_ebo{QOpenGLBuffer::IndexBuffer };

    QMutex     m_mutex;    //
    std::unique_ptr<QVideoFrame> m_frame;
    QAtomicInt m_posted{0};

    quint64 m_framesRecv{0};
    quint64 m_framesDrawn{0};
    qint64  m_lastStatMs{0};

};

#endif // FRAMERENDER_H
