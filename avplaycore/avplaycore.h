#ifndef MEDIAPLAYER_H
#define MEDIAPLAYER_H

#include "libexport.h"
#include <string>

class ObserverPlay;
class ObserverAudio;
class ObserverVideo;

enum PLAYSTA {CTRL_STOP=0,CTRL_PLAY,CTRL_PAUSE};
typedef void (*FuncAVLog)(const char *utf8Msg);

class LIBAVPLAYCORE AVPlayCore
{
public:
    AVPlayCore();
   ~AVPlayCore();

    void play(const std::string &file, double seekSec=0.0);
    void stop(bool exit=false) ;
    bool pause() ;
    void setSpeed(double val) ;
    void setVolume(int val) ;
    void seek(double sec) ;
    void attachObserverVideo(ObserverVideo *obs);
    void attachObserverAudio(ObserverAudio *obs);
    void attachObserverPlay (ObserverPlay  *obs);

    bool alive() ;
    double position() const ;
    double duration() const ;
    bool isHWDecode() const ;
    void setHWDecode(bool on);

    void setLogHandler(FuncAVLog fu);

private:
    bool openMedia(const std::string &file, double start_sec);
    bool restartMedia(double sec);
    bool openTracks();
    void startTracks();
    bool openFail(const std::string &why);

private:
    struct DataPrivate;
    DataPrivate *d{nullptr};
};

#endif // MEDIAPLAYER_H
