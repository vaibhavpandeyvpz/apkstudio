#ifndef APKDECOMPILEWORKER_H
#define APKDECOMPILEWORKER_H

#include <QObject>
#include <QStringList>

struct DecompileOptions {
    bool smali = true;
    bool resources = true;
    bool java = false;
    bool snapshot = false;
    QString frameworkTag;
    QString extraArguments;
    QStringList jadxArguments;
    QStringList decodeArguments;
};

class ApkDecompileWorker : public QObject
{
    Q_OBJECT
public:
    explicit ApkDecompileWorker(const QString &apk, const QString &folder, const DecompileOptions &options, QObject *parent = nullptr);
    bool decompile();
private:
    QString m_Apk;
    QString m_Folder;
    DecompileOptions m_Options;
signals:
    void decompileFailed(const QString &apk);
    void decompileFinished(const QString &apk, const QString &folder, const QStringList &warnings);
    void decompileProgress(const int percent, const QString &message);
    void finished();
    void started();
};

#endif // APKDECOMPILEWORKER_H
