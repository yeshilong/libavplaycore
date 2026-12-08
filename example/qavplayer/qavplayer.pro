#-------------------------------------------------
# MediaPlay - player shell (Qt Widgets + OpenGL rendering)
#-------------------------------------------------

QT       += core gui widgets

TEMPLATE = app
CONFIG  += c++11
CONFIG  -= console
TARGET   = QAVPlayer


PATH_FFMPEG = $$PWD/../../3rdparty/ffmpeg


CONFIG(release, debug|release): {
    DESTDIR     = $$PATH_FFMPEG/bin
    OBJECTS_DIR = $$PWD/build/obj_release
    MOC_DIR     = $$PWD/build/moc_release
}
CONFIG(debug, debug|release): {
    DESTDIR     = $$PATH_FFMPEG/bin
    OBJECTS_DIR = $$PWD/build/obj_debug
    MOC_DIR     = $$PWD/build/moc_debug
}


SOURCES +=  main.cpp \
        audioview.cpp \
        clickslider.cpp \
        iconhelper.cpp \
        playwidget.cpp \
        rendervideo.cpp

HEADERS += \
        audioview.h \
        clickslider.h \
        iconhelper.h \
        playwidget.h \
        rendervideo.h

FORMS += playwidget.ui
RESOURCES += res/res.qrc

INCLUDEPATH += $$PWD/../../avplaycore
INCLUDEPATH += $$PWD/../../avplaycore/src
CONFIG(release, debug|release): {
    LIBS += -L$$PATH_FFMPEG/bin -lavplaycore
    PRE_TARGETDEPS += $$PATH_FFMPEG/bin/libavplaycore.a
    PRE_TARGETDEPS += $$PATH_FFMPEG/bin/avplaycore.dll
}
CONFIG(debug, debug|release): {
    LIBS += -L$$PATH_FFMPEG/bin -lavplaycored
    PRE_TARGETDEPS += $$PATH_FFMPEG/bin/libavplaycored.a
    PRE_TARGETDEPS += $$PATH_FFMPEG/bin/avplaycored.dll
}


