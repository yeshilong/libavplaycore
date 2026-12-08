#ifndef ICONHELPER_H
#define ICONHELPER_H

#include <QtCore>
#include <QtWidgets>

#define ICON IconHelper::getInstance()

class IconHelper : public QObject
{
    Q_OBJECT
private:
    explicit IconHelper(QObject *p=nullptr);

public:
    static IconHelper *getInstance();
    void setIcon(QLabel *lab, QChar c, int size = 18);
    void setIcon(QAbstractButton *btn, QChar c, int size = 18);
    QPixmap getPixmap(QChar c, int size = 18);

private:
    QFont iconFont;

};
#endif // ICONHELPER_H
