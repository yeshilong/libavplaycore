#ifndef VUEWIDGET_H
#define VUEWIDGET_H

#include <QMenu>
#include <QTimer>
#include <QWidget>

#include "avplayobserver.h"
class AVPlayCore;

class PlayCallback : public QObject,public ObserverPlay
{
    Q_OBJECT
private:
    void notifyFinished() override;
    void notifyState(int sta) override;
    void notifySeekDone(double sec) override;
    void notifyDuration(double sec) override;
    void notifyError(const std::string &m) override;

signals:
    void evtFinished();
    void evtState(int sta);
    void evtSeekDone(double sec);
    void evtDuration(double sec);
    void evtError(const QString &message);

};

namespace Ui {class PlayWidget;}

class PlayWidget :public QWidget
{
    Q_OBJECT
public:
    explicit PlayWidget(QWidget *p=nullptr);
    ~PlayWidget() override;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void initUI();
    void initPlayCB();
    void setController();

public:

    void OpenFile(const QString &file);

private slots:
    void onPlayPauseClicked();
    void onStopClicked();
    void onOpenClicked();
    void onPrevClicked();
    void onNextClicked();
    void onVolumeClicked();
    void onFullscreenClicked();
    void onSliderPressed();
    void onSliderMoved(int value);
    void onSliderReleased();
    void onSettingsClicked();

    void onPosition();

private:
    Ui::PlayWidget *ui;
    AVPlayCore     *play{nullptr};
    PlayCallback   *cb;

private:

    void popupMenuAbove(QMenu *menu, QWidget *anchor);
    void updateIcons();
    void updateTimeLabel(qint64 ms);
    void applyVolume();

    QMenu *m_settingsMenu = nullptr;
    QMenu *m_speedMenu = nullptr;
    QTimer timerPosition;
    double m_speed = 1.0;
    QString m_filePath;

    bool m_playing = false;
    bool m_muted = false;
    int  m_volLast = 80;

    bool    m_dbgStat = false;
    quint64 m_dbgLastShow = 0;
    quint64 m_dbgLastRendered = 0;
    qint64  m_dbgLastMs = 0;
    bool m_scrubbing = false;
    bool m_dragging = false;
    QPoint m_dragOffset;
    qint64 m_positionMs = 0;
    qint64 m_durationMs = 0;

};

#endif
