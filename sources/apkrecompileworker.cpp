#include <QDebug>
#include "apkrecompileworker.h"
#include "processutils.h"
#include "apksignworker.h"
#include "adbinstallworker.h"
#include <QDir>
#include <QTemporaryDir>
#include <QThread>

ApkRecompileWorker::ApkRecompileWorker(const QString &folder, const QStringList &arguments, QObject *parent)
    : QObject(parent), m_Folder(folder), m_Arguments(arguments)
{
}

bool ApkRecompileWorker::recompile()
{
    emit started();
#ifdef QT_DEBUG
    qDebug() << "Recompiling" << m_Folder;
#endif
    const QString java = ProcessUtils::javaExe();
    const QString apktool = ProcessUtils::apktoolJar();
    if (java.isEmpty() || apktool.isEmpty()) {
        emit recompileFailed(m_Folder);
        emit finished();
        return false;
    }
    QString heap("-Xmx%1m");
    heap = heap.arg(QString::number(ProcessUtils::javaHeapSize()));
    QStringList args;
    args << heap << "-jar" << apktool;
    args << "b" << m_Folder;
    args << m_Arguments;
    ProcessResult result = ProcessUtils::runCommand(java, args);
#ifdef QT_DEBUG
    qDebug() << "Apktool returned code" << result.code;
#endif
    if (result.code != 0) {
        emit recompileFailed(m_Folder);
        emit finished();
        return false;
    }
    emit recompileFinished(m_Folder);
    emit finished();
    return true;
}

bool ApkRecompileWorker::deploy(const QString &folder, const QStringList &arguments, const QString &serial,
                                const ToolTask::Progress &progress, QString &output, QString &error)
{
    output.clear();
    error.clear();
    if (serial.isEmpty()) {
        error = tr("Choose a connected device.");
        return false;
    }
    for (const auto &arg : arguments) {
        if (arg.startsWith("-o") || arg == "--output" || arg.startsWith("--output=")) {
            error = tr("Remove the custom output option before deploying. Deployment manages its own output.");
            return false;
        }
    }
    const QDir dist(QDir(folder).filePath("dist"));
    if (QFileInfo(dist.path()).isSymLink() || QFileInfo(dist.path()).isJunction() || !QDir().mkpath(dist.path())) {
        error = tr("Cannot create the build output directory.");
        return false;
    }
    QTemporaryDir stage(dist.filePath(".deploy-XXXXXX"));
    if (!stage.isValid()) {
        error = tr("Cannot create a temporary build directory.");
        return false;
    }
    const auto apk = stage.filePath("app.apk");
    const auto cancelled = [] { return QThread::currentThread()->isInterruptionRequested(); };
    progress(10, tr("Building APK..."));
    if (!ApkRecompileWorker(folder, arguments + QStringList{"-o", apk}).recompile()
            || !QFileInfo(apk).isFile() || QFileInfo(apk).isSymLink() || QFileInfo(apk).size() == 0 || cancelled()) {
        error = tr("Build failed. No APK was installed.");
        return false;
    }
    progress(55, tr("Signing APK..."));
    if (!ApkSignWorker::signConfigured(apk) || cancelled()) {
        error = tr("Signing failed. Check the signing settings and console.");
        return false;
    }
    // Never overwrite a previous build or select a stale APK from dist.
    const auto base = dist.filePath(QDir(folder).dirName() + "-signed");
    QString destination = base + ".apk";
    for (int n = 2; QFileInfo::exists(destination); ++n) {
        destination = base + QString("-%1.apk").arg(n);
    }
    if (!QFile::rename(apk, destination)) {
        error = tr("Could not save the signed APK.");
        return false;
    }
    output = destination;
    progress(80, tr("Installing on %1...").arg(serial));
    if (cancelled() || !AdbInstallWorker(output, serial).install()) {
        error = tr("Installation failed. The signed APK is in dist.");
        return false;
    }
    return true;
}
