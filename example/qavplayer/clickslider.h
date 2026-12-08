#ifndef CLICKABLESLIDER_H
#define CLICKABLESLIDER_H

#include <QSlider>

class ClickSlider :public QSlider
{
    Q_OBJECT
public:
    explicit ClickSlider(QWidget *parent = nullptr);
    explicit ClickSlider(Qt::Orientation orientation, QWidget *parent = nullptr);

    void setHandleWidth(int w);

signals:
    void seekRequested(int value);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    int valueFromPos(const QPoint &pos) const;
    void applyValueFromPos(const QPoint &pos);

    int m_handleWidth = 12;
    bool m_dragging = false;
};

#endif // CLICKABLESLIDER_H
