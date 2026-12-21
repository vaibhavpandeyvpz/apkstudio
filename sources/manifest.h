#pragma once

#include <QStringList>

namespace Manifest {
struct Launcher {
    QString name;
    QString target;
    int line;
};
QList<Launcher> launchers(const QString &source);
}
