#include <QDebug>
#include "apkrecompileworker.h"
#include "processutils.h"
#include "apksignworker.h"
#include "adbinstallworker.h"
#include <QDir>
#include <QTemporaryDir>
#include <QSaveFile>
#include <QRegularExpression>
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

// Keep project metadata confined to dist. Only an explicit output argument
// can select a different directory.
static QString takeOutput(const QString &folder, QStringList &args, QString &error)
{
    error.clear();
    QString custom;
    for (int i = 0; i < args.size();) {
        const QString option = args.at(i);
        if (option != "--output" && !option.startsWith("--output=") && !option.startsWith("-o")) {
            ++i;
            continue;
        }
        if (!custom.isEmpty()) {
            error = QObject::tr("Specify only one output APK.");
            return {};
        }
        args.removeAt(i);
        if (option == "-o" || option == "--output") {
            if (i < args.size() && !args.at(i).startsWith('-')) {
                custom = args.takeAt(i);
            }
        } else {
            custom = option.mid(option.startsWith("--") ? 9 : 2);
            if (option.startsWith("-o=")) {
                custom.remove(0, 1);
            }
        }
        if (!custom.endsWith(".apk", Qt::CaseInsensitive)) {
            error = QObject::tr("The output option requires an APK filename.");
            return {};
        }
    }
    const QDir project(folder);
    if (!custom.isEmpty()) {
        return QDir::cleanPath(project.absoluteFilePath(QDir::fromNativeSeparators(custom)));
    }
    QFile metadata(project.filePath("apktool.yml"));
    QString name;
    if (metadata.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QRegularExpression field(R"(^apkFileName\s*:\s*(.*)$)");
        const QStringList lines = QString::fromUtf8(metadata.read(65536)).split('\n');
        for (const auto &line : lines) {
            const auto match = field.match(line);
            if (match.hasMatch()) {
                name = match.captured(1).trimmed();
                if (name.size() >= 2 && (name.front() == '\'' || name.front() == '"') && name.back() == name.front()) {
                    name = name.mid(1, name.size() - 2);
                }
                break;
            }
        }
    }
    if (!name.endsWith(".apk", Qt::CaseInsensitive) || name.contains('/') || name.contains('\\') || name.contains(':')) {
        name = project.dirName() + ".apk";
    }
    const QFileInfo dist(project.filePath("dist"));
    if (dist.isSymLink() || dist.isJunction()) {
        error = QObject::tr("The build directory cannot be a link.");
        return {};
    }
    return project.absoluteFilePath("dist/" + name);
}

QString ApkRecompileWorker::outputPath(const QString &folder, const QStringList &arguments, QString &error)
{
    auto args = arguments;
    return takeOutput(folder, args, error);
}

bool ApkRecompileWorker::build(const QString &folder, const QStringList &arguments, QString &output, QString &error)
{
    output.clear();
    auto args = arguments;
    const auto target = takeOutput(folder, args, error);
    if (target.isEmpty()) {
        return false;
    }
    if (!QFileInfo(folder).isDir()) {
        error = tr("Project folder does not exist. %1").arg(folder);
        return false;
    }
    const QFileInfo file(target);
    if (file.isSymLink() || file.isDir() || !QDir().mkpath(file.absolutePath())) {
        error = tr("Cannot write the build output to %1.").arg(target);
        return false;
    }
    QTemporaryDir stage(file.dir().filePath(".build-XXXXXX"));
    if (!stage.isValid()) {
        error = tr("Cannot create a temporary build directory.");
        return false;
    }
    const auto apk = stage.filePath("app.apk");
    args << "-o" << apk;
    if (!ApkRecompileWorker(folder, args).recompile()) {
        error = tr("Build failed. Check the console.");
        return false;
    }
    QFile fresh(apk);
    if (!QFileInfo(apk).isFile() || QFileInfo(apk).isSymLink() || !fresh.open(QIODevice::ReadOnly) || fresh.size() <= 0) {
        error = tr("The build produced no APK.");
        return false;
    }
    // Publish only a completed build, leaving any previous output intact on failure.
    QSaveFile destination(target);
    error = tr("Could not save %1.").arg(target);
    if (!destination.open(QIODevice::WriteOnly)) {
        return false;
    }
    while (!fresh.atEnd()) {
        const auto chunk = fresh.read(1024 * 1024);
        if (chunk.isEmpty() || destination.write(chunk) != chunk.size() || QThread::currentThread()->isInterruptionRequested()) {
            return false;
        }
    }
    if (fresh.error() != QFile::NoError || destination.pos() != fresh.size()
            || QThread::currentThread()->isInterruptionRequested() || !destination.commit()) {
        return false;
    }
    output = target;
    error.clear();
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
    if (!buildSigned(folder, arguments, progress, output, error)) return false;
    progress(80, tr("Installing on %1...").arg(serial));
    if (QThread::currentThread()->isInterruptionRequested()) return false;
    if (!AdbInstallWorker(output, serial).install(&error)) {
        error += tr(" The signed APK is in dist.");
        return false;
    }
    return true;
}

QString ApkRecompileWorker::signedOutputPath(const QString &folder, const QStringList &arguments, QString &error)
{
    error.clear();
    for (const auto &arg : arguments) {
        if (arg.startsWith("-o") || arg == "--output" || arg.startsWith("--output=")) {
            error = tr("Remove the custom output option. Signed builds manage their own output.");
            return {};
        }
    }
    const QDir dist(QDir(folder).filePath("dist"));
    const QFileInfo dir(dist.path());
    if (dir.isSymLink() || dir.isJunction() || (dir.exists() && !dir.isDir())) {
        error = tr("Choose a project with a valid dist directory.");
        return {};
    }
    const auto base = dist.filePath(QDir(folder).dirName() + "-signed");
    QString destination = base + ".apk";
    for (int n = 2; QFileInfo::exists(destination) || QFileInfo(destination).isSymLink(); ++n) {
        destination = base + QString("-%1.apk").arg(n);
    }
    return destination;
}

bool ApkRecompileWorker::buildSigned(const QString &folder, const QStringList &arguments,
                                     const ToolTask::Progress &progress, QString &output, QString &error)
{
    output.clear();
    if (!QFileInfo(folder).isDir()) {
        error = tr("Project folder does not exist. %1").arg(folder);
        return false;
    }
    const auto destination = signedOutputPath(folder, arguments, error);
    if (destination.isEmpty()) return false;
    const QDir dist = QFileInfo(destination).dir();
    if (!QDir().mkpath(dist.path())) {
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
    if (!QFile::rename(apk, destination)) {
        error = tr("Could not save the signed APK.");
        return false;
    }
    output = destination;
    return true;
}
