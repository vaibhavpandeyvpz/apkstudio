#include <QDebug>
#include <QRegularExpression>
#include "versionresolveworker.h"
#include "processutils.h"

#define REGEXP_ADB_VERSION "version (\\d+\\.\\d+\\.\\d+)$"
#define REGEXP_JAVA_VERSION "version \"([\\d._]+)\""
#define REGEXP_UAS_VERSION "Version: (\\d+\\.\\d+\\.\\d+)$"

VersionResolveWorker::VersionResolveWorker(QObject *parent)
    : QObject(parent)
{
}

void VersionResolveWorker::resolve()
{
    emit started();
#ifdef QT_DEBUG
    qDebug() << "Using 'java' from" << ProcessUtils::javaExe();
#endif
    bool found = false;
    const QString java = ProcessUtils::javaExe();
    if (!java.isEmpty()) {
        ProcessResult result = ProcessUtils::runCommand(java, QStringList() << "-version");
#ifdef QT_DEBUG
        qDebug() << "Java returned code" << result.code;
#endif
        if ((result.code == 0) && !result.output.isEmpty()) {
#ifdef QT_DEBUG
            qDebug() << "Java returned" << result.output[0];
#endif
            QRegularExpression regexp(REGEXP_JAVA_VERSION);
            QRegularExpressionMatch match = regexp.match(result.output.join('\n'));
            if (match.hasMatch()) {
                emit versionResolved("java", match.captured(1));
                found = true;
            }
        }
    }
    if (!found) {
        emit versionResolved("java", QString());
    }
#ifdef QT_DEBUG
    qDebug() << "Using 'apktool' from" << ProcessUtils::apktoolJar();
#endif
    found = false;
    const QString apktool = ProcessUtils::apktoolJar();
    if (!java.isEmpty() && !apktool.isEmpty()) {
        QStringList args;
        args << "-jar" << apktool;
        args << "--version";
        ProcessResult result = ProcessUtils::runCommand(java, args);
#ifdef QT_DEBUG
        qDebug() << "Apktool returned code" << result.code;
#endif
        if ((result.code == 0) && !result.output.isEmpty()) {
#ifdef QT_DEBUG
            qDebug() << "Apktool returned" << result.output.first();
#endif
            const QRegularExpression version(R"(^v?(\d+\.\d+(?:\.\d+)*)(?:[-+].*)?$)");
            for (const auto &line : result.output) {
                const auto match = version.match(line.trimmed());
                if (match.hasMatch()) {
                    emit versionResolved("apktool", match.captured(1));
                    found = true;
                    break;
                }
            }
        }
    }
    if (!found) {
        emit versionResolved("apktool", QString());
    }
#ifdef QT_DEBUG
    qDebug() << "Using 'jadx' from" << ProcessUtils::jadxExe();
#endif
    const QString jadx = ProcessUtils::jadxExe();
    QString jadxVersion;
    if (!jadx.isEmpty() && !java.isEmpty()) {
        const auto result = ProcessUtils::runCommand(jadx, {"--version"}, 30);
        if (result.code == 0) {
            // JVM options and warnings can precede the version on stderr.
            for (const QString &line : result.output) {
                if (!line.trimmed().isEmpty()) {
                    jadxVersion = line.trimmed();
                }
            }
        }
    }
    emit versionResolved("jadx", jadxVersion);
#ifdef QT_DEBUG
    qDebug() << "Using 'adb' from" << ProcessUtils::adbExe();
#endif
    found = false;
    const QString adb = ProcessUtils::adbExe();
    if (!adb.isEmpty()) {
        ProcessResult result = ProcessUtils::runCommand(adb, QStringList() << "--version");
#ifdef QT_DEBUG
        qDebug() << "ADB returned code" << result.code;
#endif
        if ((result.code == 0) && !result.output.isEmpty()) {
#ifdef QT_DEBUG
            qDebug() << "ADB returned" << result.output.first();
#endif
            // The first number is the ADB protocol, the second is the platform-tools release.
            const auto release = QRegularExpression(R"((?:^|\n)Version (\d+\.\d+\.\d+))").match(result.output.join('\n'));
            if (release.hasMatch()) {
                emit versionResolved("platform_tools", release.captured(1));
            }
            QRegularExpression regexp(REGEXP_ADB_VERSION);
            QRegularExpressionMatch match = regexp.match(result.output.first());
            if (match.hasMatch()) {
                emit versionResolved("adb", match.captured(1));
                found = true;
            }
        }
    }
    if (!found) {
        emit versionResolved("adb", QString());
    }
#ifdef QT_DEBUG
    qDebug() << "Using 'uas' from" << ProcessUtils::uberApkSignerJar();
#endif
    found = false;
    const QString uas = ProcessUtils::uberApkSignerJar();
    if (!java.isEmpty() && !uas.isEmpty()) {
        QStringList args;
        args << "-jar" << uas;
        args << "--version";
        ProcessResult result = ProcessUtils::runCommand(java, args);
#ifdef QT_DEBUG
        qDebug() << "Uber APK signer returned code" << result.code;
#endif
        if ((result.code == 0) && !result.output.isEmpty()) {
#ifdef QT_DEBUG
            qDebug() << "Uber APK signer returned" << result.output.first();
#endif
            QRegularExpression regexp(REGEXP_UAS_VERSION, QRegularExpression::MultilineOption);
            QRegularExpressionMatch match = regexp.match(result.output.join('\n'));
            if (match.hasMatch()) {
                emit versionResolved("uas", match.captured(1));
                found = true;
            }
        }
        if (!found) {
            emit versionResolved("uas", QString());
        }
    } else {
        emit versionResolved("uas", QString());
    }
    emit finished();
}
