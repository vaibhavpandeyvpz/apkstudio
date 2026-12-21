#pragma once

#include <QFuture>
#include <QHash>
#include "searchmatch.h"

namespace Smali {
enum class Lookup { Symbols, Definition, References, Calls, Types, Diagnostics };

struct Overview {
    QString root;
    QHash<QString, SearchMatch> definitions;
    QHash<QString, int> counts;
    QMultiHash<QString, QString> parents;
    QMultiHash<QString, QString> children;
    QHash<QString, QString> owners;
    QHash<QString, QString> openSources;
};

QFuture<Overview> overview(const QString &root, const QHash<QString, QString> &buffers,
                           const Overview &previous = {});
QString declarationName(const QString &line, QString owner);

struct Call {
    QString caller;
    QString callee;
    SearchMatch site;
};

struct CallGraph {
    QList<Call> sites;
    QMultiHash<QString, int> incoming;
    QMultiHash<QString, int> outgoing;
};

struct Diagnostic {
    SearchMatch location;
    QString message;
};

struct Analysis {
    QList<Diagnostic> diagnostics;
    QStringList completions;
};

Analysis analyze(const QString &path, const QString &source);
QString completionPrefix(const QString &line);
QString methodAt(const QString &source, int line, int column);
QFuture<CallGraph> callGraph(const QString &root, const QHash<QString, QString> &buffers);

QString symbolAt(const QString &source, int line, int column);
QList<SearchMatch> symbols(const QString &path, const QString &source);
QFuture<QList<SearchMatch>> search(const QString &root, const QHash<QString, QString> &buffers,
                                   const QString &symbol, Lookup lookup);
}
