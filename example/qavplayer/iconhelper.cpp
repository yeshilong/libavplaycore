#include "iconhelper.h"

#include <QDebug>

IconHelper *IconHelper::getInstance()
{
    static IconHelper* _instance = new IconHelper();
    return _instance;
}

IconHelper::IconHelper(QObject *p) : QObject(p)
{
    int id = QFontDatabase::addApplicationFont(":/fa-solid-900.ttf");// Font Awesome 6.7.2
    if (id >= 0) {
        iconFont = QFont(QFontDatabase::applicationFontFamilies(id).at(0));
        iconFont.setWeight(QFont::Black);
    } else {
        qDebug() << "load Font Awesome 6 font error";
    }
}

void IconHelper::setIcon(QLabel *lab, QChar c, int size)
{
    iconFont.setPixelSize(size);
    lab->setFont(iconFont);
    lab->setText(c);
}

void IconHelper::setIcon(QAbstractButton *btn, QChar c, int size)
{
    btn->setIcon(QIcon(getPixmap(c, size)));
    btn->setIconSize(QSize(size, size));
}

QPixmap IconHelper::getPixmap(QChar c, int size)
{
    const int S = qMax(64, size * 4);
    QPixmap pm(S, S);
    pm.fill(Qt::transparent);

    if (iconFont.family().isEmpty())
        return pm;

    QFont font = iconFont;
    font.setPixelSize(100);

    const QRectF probe = QFontMetricsF(font).tightBoundingRect(c);
    const qreal longest = qMax(probe.width(), probe.height());
    if (longest > 1.0)
        font.setPixelSize(qMax(1, qRound(100.0 * (S * 0.72) / longest)));

    const QFontMetricsF fm(font);
    const QRectF box = fm.tightBoundingRect(c);

    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setFont(font);
    painter.setPen(QColor(232, 232, 232));
    painter.drawText(QPointF(S / 2.0 - box.center().x(),
                             S / 2.0 - box.center().y()), c);

    return pm;
}
