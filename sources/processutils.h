#ifndef PROCESSUTILS_H
#define PROCESSUTILS_H

#include <QObject>
#include <QThread>
#include <QProcessEnvironment>
#include <QStringList>

#define PROCESS_TIMEOUT_SECS 5 * 60

struct ProcessResult {
    static constexpr int Cancelled = -3;
    int code = -1;
    QStringList error;
    QStringList output;
};

class ProcessOutput : public QObject
{
    Q_OBJECT
public:
    void emitCommandFinished(const ProcessResult &result);
    void emitCommandStarting(const QString &exe, const QStringList &args);
    static ProcessOutput *instance();
signals:
    void commandFinished(const ProcessResult &result);
    void commandOutput(QThread *worker, const QStringList &lines);
    void commandStarting(const QString &exe, const QStringList &args);
};

class ProcessUtils
{
public:
    static QString adbExe();
    static QString apktoolJar();
    static QString findInPath(const QString &exe);
    static QString jadxExe();
    static QString javaExe();
    static int javaHeapSize();
    static QString uberApkSignerJar();
    static ProcessResult runCommand(const QString &exe, const QStringList &args = QStringList(), const int timeout = PROCESS_TIMEOUT_SECS,
                                    QProcessEnvironment env = QProcessEnvironment::systemEnvironment());
};

Q_DECLARE_METATYPE(ProcessResult);

#endif // PROCESSUTILS_H
