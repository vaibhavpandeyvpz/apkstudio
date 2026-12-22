#pragma once

#include "searchmatch.h"
#include <QHash>
#include <functional>
#include <QMap>
#include <QStringList>

namespace Application {
struct Plan;
}

namespace Insight {
struct Resource {
    QString path, value, config;
    int line = 1;
};
struct Catalog {
    QString root;
    QHash<QString, QString> ids, numbers;
    QHash<QString, QList<Resource>> entries;
    QString at(const QString &text, int column) const;
    QStringList related(const QString &source, bool smali) const;
    QString hint(const QString &key) const;
};

struct Hits {
    QList<SearchMatch> rows;
    QStringList descriptions;
    bool incomplete = false;
};

Catalog catalog(const QString &root, const QStringList &files, const std::function<bool()> &cancel);
Hits uses(const Catalog &catalog, const QString &key, const QStringList &files,
          const QHash<QString, QString> &buffers);
QString opcodeHelp(const QString &line, int column);
QMap<int, QString> registerHints(const QStringList &lines);
QString registerHelp(const QStringList &lines, int row, int column);
int counterpart(const QString &smali, const QString &java, int line, bool toJava);
bool rename(const QString &root, const QString &symbol, const QString &name, Application::Plan &plan,
            Hits &preview, QString &error);
} // namespace Insight
