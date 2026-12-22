#pragma once

#include <QHash>
#include <functional>
#include <QVariantMap>
#include <QJsonObject>
#include <QSharedPointer>
#include <QStringList>

class QTabWidget;
class QWidget;

namespace ApkAnalysis {
struct Resource {
    quint32 id;
    QString type, name, config, value;
    int density;
};

struct Resources {
    QList<Resource> rows;
    QStringList xmlFiles;
    QString manifest, error, tableError;
    QJsonObject metadata;
    QByteArray icon;
    qsizetype cost = 0;
};

struct Use {
    int method, offset;
};
struct Method {
    QString owner, signature;
    quint32 code;
};
struct Dex {
    QByteArray bytes;
    QStringList strings, types, classes, fields, methods;
    QList<Method> definitions;
    QHash<QString, QStringList> classFields;
    QHash<QString, QList<int>> classMethods;
    QHash<int, QList<Use>> uses;
    QString error;
    qsizetype cost = 0;
};
struct Instruction {
    int offset;
    QString text;
};
struct Code {
    QList<Instruction> instructions;
    QString error;
};

QString hexId(quint32 id);
QString decodeXml(const QByteArray &bytes, QString &error);
QString xmlFile(const QString &path, const QString &entry, QString &error);
QSharedPointer<const Resources> resources(const QString &path);
QSharedPointer<const Dex> dex(const QString &path, const QString &entry);
Code code(const Dex &dex, int method);
QString javaPreview(const QString &path, const QString &entry, const Method &method, QString &error);

class Inspector {
public:
    virtual ~Inspector() = default;
    std::function<void(const QString &,const QString &)> openSource;
    virtual QVariantMap state() const = 0;
    virtual void restore(const QVariantMap &state) = 0;
    virtual void select(const QString &path, const QJsonObject &details) = 0;
};
Inspector *addPages(QTabWidget *tabs);
}
