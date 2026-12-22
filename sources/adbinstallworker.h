#ifndef ADBINSTALLWORKER_H
#define ADBINSTALLWORKER_H

#include <QObject>

struct ProcessResult;

class AdbInstallWorker : public QObject
{
    Q_OBJECT
public:
    explicit AdbInstallWorker(const QString &apk, const QString &deviceId = QString(), QObject *parent = nullptr);
    bool install(QString *error = nullptr);
    static QString failureMessage(const ProcessResult &result);
    static bool succeeded(const ProcessResult &result);
private:
    QString m_Apk;
    QString m_DeviceId;
signals:
    void finished();
    void installFailed(const QString &apk);
    void installFinished(const QString &apk);
    void started();
};

#endif // ADBINSTALLWORKER_H
