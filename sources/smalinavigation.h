#pragma once

#include <QFuture>
#include <QHash>
#include "searchmatch.h"

namespace Smali {
enum class Lookup { Symbols, Definition, References };

QString symbolAt(const QString &source, int line, int column);
QList<SearchMatch> symbols(const QString &path, const QString &source);
QFuture<QList<SearchMatch>> search(const QString &root, const QHash<QString, QString> &buffers,
                                   const QString &symbol, Lookup lookup);
}
