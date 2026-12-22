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
    QHash<QString, int> rawCounts;
    QHash<QString, QString> superclasses;
    QMultiHash<QString, QString> members;
    QStringList types;
    QMultiHash<QString, QString> parents;
    QMultiHash<QString, QString> children;
    QHash<QString, QString> owners;
    QHash<QString, QString> openSources;

    QStringList lineage(const QString &type) const;
    QString resolve(const QString &symbol) const;
    QStringList completions(const QString &prefix, const QString &instruction) const;
    QStringList implementations(const QString &symbol) const;
};

QFuture<Overview> overview(const QString &root, const QHash<QString, QString> &buffers,
                           const Overview &previous = {});
QString maskLiterals(const QString &line);
QString declarationName(const QString &line, QString owner);

struct Call {
    QString caller;
    QString callee;
    SearchMatch site;
    QString virtualTarget;
};

struct CallGraph {
    Overview data;
    QList<Call> sites;
    QMultiHash<QString, int> incoming;
    QMultiHash<QString, int> outgoing;
    QMultiHash<QString, int> virtualSites;
    QMultiHash<QString, QString> overrides;
    QMultiHash<QString, QString> overriddenBy;

    struct Edge {
        int site;
        QString method;
        bool possible;
    };
    QList<Edge> edges(const QString &method, bool callers) const;
};

struct Diagnostic {
    SearchMatch location;
    QString message;
    enum Fix { None, EndMethod, RemoveDirective } fix = None;
};

struct Analysis {
    QList<Diagnostic> diagnostics;
    QStringList completions;
};

Analysis analyze(const QString &path, const QString &source, const Overview &data = {});
QString completionPrefix(const QString &line);
QString methodAt(const QString &source, int line, int column);
QFuture<CallGraph> callGraph(const QString &root, const QHash<QString, QString> &buffers, const Overview &data = {});

QString symbolAt(const QString &source, int line, int column);
QList<SearchMatch> symbols(const QString &path, const QString &source);
QFuture<QList<SearchMatch>> search(const QString &root, const QHash<QString, QString> &buffers,
                                   const QString &symbol, Lookup lookup, const Overview &data = {});
}
