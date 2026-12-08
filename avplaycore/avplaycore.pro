#-------------------------------------------------
# libavplayer - C++ dynamic library
#-------------------------------------------------

QT       -= core gui
CONFIG   -= qt

TEMPLATE  = lib
CONFIG   += dll
CONFIG   += c++11
CONFIG   -= console



DEFINES  += AVPLAYCORE_LIBRARY

PATH_FFMPEG = $$PWD/../3rdparty/ffmpeg
PATH_MAUDIO = $$PWD/../3rdparty/miniaudio


CONFIG(debug, debug|release) {
    TARGET      = avplaycored
    DESTDIR     = $$PATH_FFMPEG/bin
    OBJECTS_DIR = $$PWD/build/obj_debug
}
CONFIG(release, debug|release) {
    TARGET      = avplaycore
    DESTDIR     = $$PATH_FFMPEG/bin
    OBJECTS_DIR = $$PWD/build/obj_release
}


HEADERS +=libexport.h \
        avplaycore.h \
        avplayobserver.h \
        qaudioframe.h \
        qvideoframe.h \
        src/audiooutput.h \
        src/avlog.h \
        src/decodeaudio.h \
        src/decodebase.h \
        src/decodestream.h \
        src/decodevideo.h \
        src/ffmpegptr.h \
        src/qavcontext.h \
        src/qavpacket.h \
        src/queueframe.h \
        src/queuepacket.h \
        src/taskthread.h



SOURCES += \
        src/audiooutput.cpp \
        src/avlog.cpp \
        src/avplaycore.cpp \
        src/decodeaudio.cpp \
        src/decodestream.cpp \
        src/decodevideo.cpp \
        src/qaudioframe.cpp \
        src/qavcontext.cpp \
        src/qavpacket.cpp \
        src/queueframe.cpp \
        src/queuepacket.cpp \
        src/qvideoframe.cpp \
        $$PATH_MAUDIO/miniaudio.c \

INCLUDEPATH += $$PWD/src
INCLUDEPATH += $$PATH_MAUDIO
INCLUDEPATH += $$PATH_FFMPEG/include




# Windows backend: miniaudio enables WASAPI / DirectSound / WinMM by default,
# so -lole32 -ldsound -lwinmm are not needed here.
LIBS += -L$$PATH_FFMPEG/lib -lavdevice
LIBS += -L$$PATH_FFMPEG/lib -lavfilter
LIBS += -L$$PATH_FFMPEG/lib -lavformat
LIBS += -L$$PATH_FFMPEG/lib -lavcodec
LIBS += -L$$PATH_FFMPEG/lib -lswresample
LIBS += -L$$PATH_FFMPEG/lib -lavutil


