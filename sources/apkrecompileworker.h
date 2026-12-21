#ifndef APKRECOMPILEWORKER_H
#define APKRECOMPILEWORKER_H

#include <QObject>
#include <QStringList>

class ApkRecompileWorker : public QObject
{
    Q_OBJECT
public:
    explicit ApkRecompileWorker(const QString &folder, const QStringList &arguments, QObject *parent = nullptr);
    void recompile();
private:
    QString m_Folder;
    QStringList m_Arguments;
signals:
    void finished();
    void recompileFailed(const QString &folder);
    void recompileFinished(const QString &folder);
    void started();
};

#endif // APKRECOMPILEWORKER_H
