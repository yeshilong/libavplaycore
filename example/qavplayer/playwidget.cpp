#include "playwidget.h"
#include "audioview.h"
#include "rendervideo.h"
#include "iconhelper.h"
#include "clickslider.h"
#include "avplaycore.h"

#include <cmath>
#include <utility>
#include <QDateTime>
#include <QCloseEvent>
#include <QDebug>
#include <QMessageBox>

#include "ui_playwidget.h"

enum IconCode {
    IconPlay          = 0xf04b,   // fa-play
    IconPause         = 0xf04c,   // fa-pause
    IconStop          = 0xf04d,   // fa-stop
    IconPrev          = 0xf048,   // fa-backward-step
    IconNext          = 0xf051,   // fa-forward-step
    IconVolumeHigh    = 0xf028,   // fa-volume-high
    IconVolumeXmark   = 0xf6a9,
    IconGaugeHigh     = 0xf625,
    IconGear          = 0xf013,   // fa-gear
    IconExpand        = 0xf065,
    IconCompress      = 0xf066,
    IconMinimize      = 0xf2d1,
    IconClose         = 0xf00d,
    IconFolderOpen    = 0xf07c
};

void PlayCallback::notifyFinished()
{
    QMetaObject::invokeMethod(this, [this] { emit evtFinished(); },Qt::QueuedConnection);
}
void PlayCallback::notifyState(int sta)
{
    QMetaObject::invokeMethod(this, [this, sta] { emit evtState(sta); },Qt::QueuedConnection);
}
void PlayCallback::notifySeekDone(double sec)
{
    QMetaObject::invokeMethod(this, [this, sec] { emit evtSeekDone(sec); },Qt::QueuedConnection);
}
void PlayCallback::notifyDuration(double sec)
{
    QMetaObject::invokeMethod(this, [this, sec] { emit evtDuration(sec); },Qt::QueuedConnection);
}
void PlayCallback::notifyError(const std::string &m)
{
    const QString text = QString::fromUtf8(m.c_str());
    QMetaObject::invokeMethod(this, [this, text] { emit evtError(text); },Qt::QueuedConnection);
}

void LogCallback(const char *utf8Msg)
{
    qDebug().noquote() << QString::fromUtf8(utf8Msg ? utf8Msg : "");
}

PlayWidget::PlayWidget(QWidget *p) :QWidget(p),ui(new Ui::PlayWidget)
{
    ui->setupUi(this);
    cb=new PlayCallback();
    play=new AVPlayCore();

    play->setLogHandler(&LogCallback);
    initPlayCB();
    initUI();

}

void PlayWidget::initPlayCB()
{
    play->attachObserverVideo(ui->videoArea);
    play->attachObserverAudio(ui->audioView);

    connect(cb, &PlayCallback::evtSeekDone, this, [this](double sec) {
        m_positionMs = qint64(sec * 1000.0);
        {
            QSignalBlocker blocker(ui->progressSlider);
            ui->progressSlider->setValue(int(m_positionMs));
        }
        updateTimeLabel(m_positionMs);
    });

    connect(cb, &PlayCallback::evtDuration, this, [this](double sec) {
        m_durationMs = qint64(sec * 1000.0);
        ui->progressSlider->setMaximum(m_durationMs > 0 ? int(m_durationMs) : 59000);
        updateTimeLabel(m_positionMs);
    });

    connect(cb, &PlayCallback::evtState, this, [this](int st) {
        m_playing = (st == CTRL_PLAY);
        updateIcons();
    });

    connect(cb, &PlayCallback::evtError, this, [this](const QString &msg) {
        m_playing = false;
        updateIcons();
        qWarning().noquote() << "[player]" << msg;
        QMessageBox::warning(this, QStringLiteral("Playback Failed"), msg);
    }, Qt::QueuedConnection);

    connect(cb, &PlayCallback::evtFinished, this, [this]() {
        m_playing = false;
        if (m_durationMs > 0) {
            m_positionMs = m_durationMs;
            QSignalBlocker blocker(ui->progressSlider);
            ui->progressSlider->setValue(int(m_positionMs));
            updateTimeLabel(m_positionMs);
        }
        updateIcons();
        qDebug() << "[player] playback finished";
    });

    applyVolume();
}

void PlayWidget::initUI()
{
    this->setWindowFlags(Qt::FramelessWindowHint | Qt::WindowSystemMenuHint
                         | Qt::WindowMinMaxButtonsHint);
    ui->videoArea->installEventFilter(this);

    ICON->setIcon(ui->btnMin, QChar(IconMinimize), 12);
    ICON->setIcon(ui->btnClose, QChar(IconClose), 13);
    ICON->setIcon(ui->btnStop, QChar(IconStop), 17+3);
    ICON->setIcon(ui->btnPrev, QChar(IconPrev), 19+3);
    ICON->setIcon(ui->btnNext, QChar(IconNext), 19+3);
    ICON->setIcon(ui->btnSpeed, QChar(IconGaugeHigh), 18+3);
    ICON->setIcon(ui->btnSettings, QChar(IconGear), 19+3);
    ICON->setIcon(ui->btnOpen, QChar(IconFolderOpen), 19+3);

    ui->volumeSlider->setHandleWidth(10);
    ui->progressSlider->setHandleWidth(12);

    m_settingsMenu = new QMenu(this);
    m_settingsMenu->addAction("Panel")->setEnabled(false);
    m_settingsMenu->addAction("Audio Track")->setEnabled(false);
    m_settingsMenu->addAction("Subtitle")->setEnabled(false);
    connect(ui->btnSettings, &QPushButton::clicked, this, &PlayWidget::onSettingsClicked);

    m_speedMenu = new QMenu(this);
    QActionGroup *speedGroup = new QActionGroup(m_speedMenu);
    speedGroup->setExclusive(true);
    const QVector<double> speeds { 0.5, 1.0, 1.5, 2.0 };
    for (double s : speeds) {
        QAction *act = m_speedMenu->addAction(QString("%1x").arg(s, 0, 'f', 1));
        act->setCheckable(true);
        act->setData(s);
        act->setChecked(qFuzzyCompare(s, m_speed));
        speedGroup->addAction(act);
        connect(act, &QAction::triggered, this, [this, s]() {
            m_speed = s;
            if (play) play->setSpeed(s);
        });
    }
    connect(ui->btnSpeed,&QPushButton::clicked,this, [this](){popupMenuAbove(m_speedMenu, ui->btnSpeed);});

    connect(ui->btnPlay, &QPushButton::clicked, this, &PlayWidget::onPlayPauseClicked);
    connect(ui->btnPrev, &QPushButton::clicked, this, &PlayWidget::onPrevClicked);
    connect(ui->btnNext, &QPushButton::clicked, this, &PlayWidget::onNextClicked);
    connect(ui->btnVolume, &QPushButton::clicked, this, &PlayWidget::onVolumeClicked);
    connect(ui->btnFullscreen, &QPushButton::clicked, this, &PlayWidget::onFullscreenClicked);
    connect(ui->btnMin, &QPushButton::clicked, this, &QWidget::showMinimized);
    connect(ui->btnClose, &QPushButton::clicked, this, &QWidget::close);
    connect(ui->btnStop, &QPushButton::clicked, this, &PlayWidget::onStopClicked);
    connect(ui->btnOpen, &QPushButton::clicked, this, &PlayWidget::onOpenClicked);

    connect(ui->progressSlider, &QSlider::sliderPressed, this, &PlayWidget::onSliderPressed);
    connect(ui->progressSlider, &QSlider::sliderMoved, this, &PlayWidget::onSliderMoved);
    connect(ui->progressSlider, &ClickSlider::seekRequested, this, &PlayWidget::onSliderReleased);
    connect(ui->progressSlider, &QSlider::sliderReleased, this, [this](){ m_scrubbing = false; });

    connect(ui->volumeSlider, &QSlider::valueChanged, this, [this](int v) {
        if (v > 0) m_volLast = v;
        const bool muted = (v == 0);
        if (m_muted != muted) {
            m_muted = muted;
            updateIcons();
        }
        applyVolume();
    });

    m_dbgStat = qEnvironmentVariableIsSet("QAV_LOG");
    connect(&timerPosition,&QTimer::timeout,this, &PlayWidget::onPosition);
    timerPosition.start(150);

    ui->progressSlider->setValue(int(m_positionMs));
    updateTimeLabel(m_positionMs);
    updateIcons();
}

PlayWidget::~PlayWidget()
{
    timerPosition.stop();

    if (play) {
        play->stop(true);
        play->attachObserverVideo(nullptr);
        play->attachObserverAudio(nullptr);
    }

    delete ui;
}

void PlayWidget::closeEvent(QCloseEvent *event)
{
    timerPosition.stop();
    if (play) {
        play->stop(true);
        play->attachObserverVideo(nullptr);
        play->attachObserverAudio(nullptr);
    }
    QWidget::closeEvent(event);
}

bool PlayWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != ui->videoArea)
        return QWidget::eventFilter(watched, event);

    switch (event->type()) {
    case QEvent::MouseButtonDblClick:
        onFullscreenClicked();
        return true;
    case QEvent::MouseButtonPress: {
        QMouseEvent *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton && !isFullScreen()) {
            m_dragging = true;
            m_dragOffset = me->globalPos() - frameGeometry().topLeft();
        }
        break;
    }
    case QEvent::MouseMove: {
        QMouseEvent *me = static_cast<QMouseEvent *>(event);
        if (m_dragging && (me->buttons() & Qt::LeftButton) && !isFullScreen()) {
            move(me->globalPos() - m_dragOffset);
            return true;
        }
        break;
    }
    case QEvent::MouseButtonRelease:
        m_dragging = false;
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}

void PlayWidget::setController()
{

}

void PlayWidget::onOpenClicked()
{
    const QString filter = QString("Video files (*.*)");

    const QString startDir = m_filePath.isEmpty()
            ? QDir::homePath()
            : QFileInfo(m_filePath).absolutePath();

    const QString file = QFileDialog::getOpenFileName(
        this, QStringLiteral("Open Video File"), startDir, filter);
    if (file.isEmpty())
        return;

    OpenFile(file);
}

void PlayWidget::OpenFile(const QString &file)
{
    if (!play || file.isEmpty())
        return;

    m_playing = false;
    m_filePath = file;
    m_positionMs = 0;
    m_durationMs = 0;
    ui->audioView->clear();

    {
        QSignalBlocker blocker(ui->progressSlider);
        ui->progressSlider->setValue(0);
    }
    updateTimeLabel(m_positionMs);

    play->play(file.toStdString());

    m_durationMs = qint64(play->duration() * 1000.0);
    ui->progressSlider->setMaximum(m_durationMs > 0 ? int(m_durationMs) : 59000);

    m_playing = play->alive();
    updateTimeLabel(0);
    updateIcons();
}

void PlayWidget::onPlayPauseClicked()
{
    if (!play) return;

    if (!play->alive() && !m_filePath.isEmpty()) {
        play->play(m_filePath.toStdString(), 0.0);
        m_playing = play->alive();
        m_positionMs = 0;
        {
            QSignalBlocker blocker(ui->progressSlider);
            ui->progressSlider->setValue(0);
        }
        updateTimeLabel(0);
        updateIcons();
        return;
    }

    play->pause();
    updateIcons();

}

void PlayWidget::onStopClicked()
{
    m_playing = false;
    m_positionMs = 0;
    {
        QSignalBlocker blocker(ui->progressSlider);
        ui->progressSlider->setValue(0);
    }
    if (play) play->stop();
    ui->audioView->clear();
    updateTimeLabel(m_positionMs);
    updateIcons();
}

void PlayWidget::onPrevClicked()
{

}

void PlayWidget::onNextClicked()
{

}

void PlayWidget::onVolumeClicked()
{
    m_muted = !m_muted;

    if (!m_muted && ui->volumeSlider->value() == 0) {
        QSignalBlocker blocker(ui->volumeSlider);
        ui->volumeSlider->setValue(m_volLast > 0 ? m_volLast : 50);
    }

    updateIcons();
    applyVolume();
}

void PlayWidget::applyVolume()
{
    if (!play) return;
    const int vol = m_muted ? 0 : ui->volumeSlider->value();
    play->setVolume(vol);
}

void PlayWidget::onFullscreenClicked()
{
    if (isFullScreen()) showNormal();
    else showFullScreen();

    updateIcons();
}

void PlayWidget::popupMenuAbove(QMenu *menu, QWidget *anchor)
{
    if (!menu || !anchor)
        return;

    menu->ensurePolished();
    const QSize hint = menu->sizeHint();
    const QPoint anchorTopLeft = anchor->mapToGlobal(QPoint(0, 0));

    const int x = anchorTopLeft.x() + anchor->width() - hint.width();
    int y = anchorTopLeft.y() - hint.height() - 4;

    if (y < 0)
        y = anchorTopLeft.y() + anchor->height() + 4;

    menu->popup(QPoint(x, y));
}

void PlayWidget::onSettingsClicked()
{
    popupMenuAbove(m_settingsMenu, ui->btnSettings);
}

void PlayWidget::onPosition()
{
    if (!play || m_scrubbing)
        return;

    const double sec = play->position();
    if (std::isnan(sec))
        return;

    const qint64 ms = qint64(sec * 1000.0);
    if (ms == m_positionMs)
        return;

    m_positionMs = ms;
    {
        QSignalBlocker blocker(ui->progressSlider);
        ui->progressSlider->setValue(int(m_positionMs));
    }
    updateTimeLabel(m_positionMs);
}

void PlayWidget::onSliderPressed()
{
    m_scrubbing = true;
}

void PlayWidget::onSliderMoved(int value)
{
    m_positionMs = value;
    updateTimeLabel(m_positionMs);
}

void PlayWidget::onSliderReleased()
{
    m_scrubbing = false;
    if (!play || m_filePath.isEmpty())
        return;

    const qint64 ms = ui->progressSlider->value();
    m_positionMs = ms;
    updateTimeLabel(ms);

    play->seek(ms / 1000.0);

    m_playing = play->alive();
    updateIcons();
}

void PlayWidget::updateIcons()
{
    const int vol = ui->volumeSlider->value();
    const bool silent = m_muted || vol == 0;

    ICON->setIcon(ui->btnPlay, QChar(m_playing ? IconPause : IconPlay), 23);
    ICON->setIcon(ui->btnVolume, QChar(silent ? IconVolumeXmark : IconVolumeHigh), 26);
    ICON->setIcon(ui->btnFullscreen,QChar(isFullScreen() ? IconCompress : IconExpand), 21);
}

void PlayWidget::updateTimeLabel(qint64 ms)
{
    int tm = int(ms / 1000);
    QString tmStart= QString("%1:%2")
        .arg(tm / 60, 2, 10, QLatin1Char('0'))
        .arg(tm % 60, 2, 10, QLatin1Char('0'));

    tm = int(m_durationMs/1000);
    QString tmEnd= QString("%1:%2")
        .arg(tm / 60, 2, 10, QLatin1Char('0'))
        .arg(tm % 60, 2, 10, QLatin1Char('0'));

    ui->timeLabel->setText(tmStart+" / "+tmEnd);
}

