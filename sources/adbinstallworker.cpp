#include <QDebug>
#include "adbinstallworker.h"
#include "processutils.h"

AdbInstallWorker::AdbInstallWorker(const QString &apk, const QString &deviceId, QObject *parent)
    : QObject(parent), m_Apk(apk), m_DeviceId(deviceId)
{
}

bool AdbInstallWorker::succeeded(const ProcessResult &result)
{
    // Some device-side package managers report a failure on stdout even
    // when the transport itself exits normally.
    if (result.code != 0) return false;
    bool success = false;
    for (const auto &line : result.output) {
        const auto text = line.trimmed();
        if (text.startsWith("Failure") || text.startsWith("Error:") || text.contains("failed to install"))
            return false;
        if (text == "Success") success = true;
    }
    return success;
}

QString AdbInstallWorker::failureMessage(const ProcessResult &result)
{
    const auto text = (result.error + result.output).join('\n');
    if (text.contains("INSTALL_FAILED_NO_MATCHING_ABIS"))
        return tr("The APK has no native libraries for this device’s CPU. Choose a compatible device.");
    if (text.contains("INSTALL_FAILED_UPDATE_INCOMPATIBLE"))
        return tr("The installed app uses a different signing key. Sign with the original key.");
    if (text.contains("INSTALL_FAILED_VERSION_DOWNGRADE"))
        return tr("The installed app has a higher version code. Build a newer version.");
    if (text.contains("INSTALL_FAILED_INSUFFICIENT_STORAGE"))
        return tr("Not enough space on the device to install the APK.");
    if (text.contains("INSTALL_FAILED_DEPRECATED_SDK_VERSION"))
        return tr("This device does not support the app’s target SDK. Choose a compatible device.");
    if (text.contains("unauthorized", Qt::CaseInsensitive))
        return tr("Authorize USB debugging on the selected device.");
    if (text.contains("offline", Qt::CaseInsensitive))
        return tr("The selected device is offline. Reconnect it and retry.");
    if (!result.code && !text.contains("Failure") && !text.contains("Error:") && !text.contains("failed to install"))
        return tr("ADB did not confirm installation. Check the device and Console.");
    const auto detail = text.simplified().right(240);
    return detail.isEmpty() ? tr("Installation failed. See Console.") : tr("Installation failed. %1").arg(detail);
}

bool AdbInstallWorker::install(QString *error)
{
    if (error) error->clear();
    emit started();
#ifdef QT_DEBUG
    qDebug() << "Installing" << m_Apk;
#endif
    const QString adb = ProcessUtils::adbExe();
    if (adb.isEmpty()) {
        if (error) *error = tr("ADB is unavailable. Check Settings → Binaries.");
        emit installFailed(m_Apk);
        emit finished();
        return false;
    }
    QStringList args;
    if (!m_DeviceId.isEmpty()) {
        args << "-s" << m_DeviceId;
    }
    args << "install" << "-r" << m_Apk;
    ProcessResult result = ProcessUtils::runCommand(adb, args);
#ifdef QT_DEBUG
    qDebug() << "ADB returned code" << result.code;
#endif
    if (!succeeded(result)) {
        if (error) *error = failureMessage(result);
        emit installFailed(m_Apk);
        emit finished();
        return false;
    }
    emit installFinished(m_Apk);
    emit finished();
    return true;
}
