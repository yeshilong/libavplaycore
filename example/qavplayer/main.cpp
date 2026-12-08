#include "playwidget.h"

#include <QApplication>
#include <QSurfaceFormat>
#include <QStringList>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <QDebug>

static void fileLogger(QtMsgType, const QMessageLogContext &, const QString &msg)
{
    static QFile f(QCoreApplication::applicationDirPath()
                   + QStringLiteral("/MediaPlay.log"));
    if (!f.isOpen())
        f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text);
    if (f.isOpen()) {
        f.write(QDateTime::currentDateTime().toString("hh:mm:ss.zzz ").toUtf8());
        f.write(msg.toUtf8());
        f.write("\n");
        f.flush();
    }
}

int main(int argc, char *argv[])
{
    QSurfaceFormat fmt;
    fmt.setRenderableType(QSurfaceFormat::OpenGL);
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setDepthBufferSize(24);
    fmt.setStencilBufferSize(8);
    fmt.setSwapBehavior(QSurfaceFormat::DoubleBuffer);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication a(argc, argv);
    qInstallMessageHandler(fileLogger);

    PlayWidget  w;
    w.show();

    const QStringList args = a.arguments();
    if (args.size() > 1) {
        const QString file = args.at(1);
        if (QFileInfo::exists(file)) {
            qInfo().noquote() << "[main] auto open:" << file;
            w.OpenFile(file);
        } else {
            qWarning().noquote() << "[main] file not found:" << file;
        }
    }

    return a.exec();
}
