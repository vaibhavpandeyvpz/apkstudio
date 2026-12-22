#ifndef APKRECOMPILEWORKER_H
#define APKRECOMPILEWORKER_H

#include <QObject>
#include "tooltask.h"
#include <QStringList>

class ApkRecompileWorker : public QObject
{
    Q_OBJECT
public:
    explicit ApkRecompileWorker(const QString &folder, const QStringList &arguments, QObject *parent = nullptr);
    static QString outputPath(const QString &folder, const QStringList &arguments, QString &error);
    static QString signedOutputPath(const QString &folder, const QStringList &arguments, QString &error);
    static bool build(const QString &folder, const QStringList &arguments, QString &output, QString &error);
    static bool buildSigned(const QString &folder, const QStringList &arguments, const ToolTask::Progress &progress,
                            QString &output, QString &error);
    static bool deploy(const QString &folder, const QStringList &arguments, const QString &serial,
                       const ToolTask::Progress &progress, QString &output, QString &error);
private:
    bool recompile();
    QString m_Folder;
    QStringList m_Arguments;
signals:
    void finished();
    void recompileFailed(const QString &folder);
    void recompileFinished(const QString &folder);
    void started();
};

#endif // APKRECOMPILEWORKER_H
