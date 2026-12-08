#include "clickslider.h"

#include <QMouseEvent>

ClickSlider::ClickSlider(QWidget *parent)
    : QSlider(Qt::Horizontal, parent)
{
}

ClickSlider::ClickSlider(Qt::Orientation orientation, QWidget *parent)
    : QSlider(orientation, parent)
{
}

void ClickSlider::setHandleWidth(int w)
{
    m_handleWidth = qMax(1, w);
}

int ClickSlider::valueFromPos(const QPoint &pos) const
{
    if (orientation() == Qt::Vertical) {
        const int span = qMax(1, height() - m_handleWidth);
        const qreal ratio = qBound(0.0, qreal(pos.y() - m_handleWidth / 2) / span, 1.0);
        return maximum() - qRound(ratio * (maximum() - minimum()));
    }

    const int span = qMax(1, width() - m_handleWidth);
    const qreal ratio = qBound(0.0, qreal(pos.x() - m_handleWidth / 2) / span, 1.0);
    return minimum() + qRound(ratio * (maximum() - minimum()));
}

void ClickSlider::applyValueFromPos(const QPoint &pos)
{
    setValue(valueFromPos(pos));
    if (isSliderDown())
        emit sliderMoved(value());
}

void ClickSlider::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QSlider::mousePressEvent(event);
        return;
    }

    m_dragging = true;
    setSliderDown(true);
    applyValueFromPos(event->pos());
    event->accept();
}

void ClickSlider::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QSlider::mouseDoubleClickEvent(event);
        return;
    }

    m_dragging = true;
    if (!isSliderDown())
        setSliderDown(true);
    applyValueFromPos(event->pos());
    event->accept();
}

void ClickSlider::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        applyValueFromPos(event->pos());
        event->accept();
        return;
    }
    QSlider::mouseMoveEvent(event);
}

void ClickSlider::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_dragging && event->button() == Qt::LeftButton) {
        m_dragging = false;
        setSliderDown(false);
        emit seekRequested(value());
        event->accept();
        return;
    }
    QSlider::mouseReleaseEvent(event);
}
