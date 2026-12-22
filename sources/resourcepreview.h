#pragma once
#include <QImage>
#include <QMap>
namespace ResourcePreview {
QColor color(QString value, const QMap<QString,QString> &values);
QImage render(const QByteArray &bytes, const QMap<QString,QString> &values = {}, int size = 320);
}
