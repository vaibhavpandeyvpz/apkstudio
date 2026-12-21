#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include "apkdecompileworker.h"
#include <QThread>
#include "processutils.h"

ApkDecompileWorker::ApkDecompileWorker(const QString &apk, const QString &folder, const DecompileOptions &options, QObject *parent)
    : QObject(parent), m_Apk(apk), m_Folder(folder.trimmed().isEmpty() ? QString() : QDir(folder).absolutePath()), m_Options(options)
{
}

static QString createSnapshot(const QString &folder)
{
    const QString git = ProcessUtils::findInPath("git");
    if (git.isEmpty()) {
        return QObject::tr("Git was not found on PATH. No snapshot was created.");
    }

    // Never reuse repository metadata from the decoded files or a parent process.
    QDir root(folder);
    const QFileInfo info(folder);
    if (info.isSymLink() || info.isJunction() || !root.mkdir(".git")) {
        return QObject::tr("Could not create a new .git directory. Snapshot skipped.");
    }
    auto env = QProcessEnvironment::systemEnvironment();
    for (const auto key : {"GIT_DIR", "GIT_COMMON_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE",
                           "GIT_OBJECT_DIRECTORY", "GIT_ALTERNATE_OBJECT_DIRECTORIES", "GIT_NAMESPACE"}) {
        env.remove(key);
    }
    const auto run = [&](const QStringList &args) {
        const QStringList prefix{"-C", folder, "-c", "core.autocrlf=false"};
        return ProcessUtils::runCommand(git, prefix + args, PROCESS_TIMEOUT_SECS, env).code == 0;
    };
    if (!run({"init", "--template="})) {
        return QObject::tr("Git initialization failed. See the console for details.");
    }
    // Keep local exclusions separate from any .gitignore in the project.
    QFile exclude(root.filePath(".git/info/exclude"));
    const QByteArray rules("/build/\n/dist/\n");
    if (!root.mkpath(".git/info") || !exclude.open(QIODevice::NewOnly | QIODevice::WriteOnly)
            || exclude.write(rules) != rules.size() || !exclude.flush()) {
        return QObject::tr("Could not exclude build outputs. Snapshot skipped.");
    }
    exclude.close();
    if (!run({"add", "--", "."})
            || !run({"commit", "--no-gpg-sign", "-m", "Initial decoded project"})) {
        return QObject::tr("Git could not save the initial commit. Check your Git identity and the console for details.");
    }
    return {};
}

bool ApkDecompileWorker::decompile()
{
    emit started();
    const QString java = ProcessUtils::javaExe();
    const QString apktool = ProcessUtils::apktoolJar();
    if (java.isEmpty() || apktool.isEmpty() || m_Folder.isEmpty()) {
        emit decompileFailed(m_Apk);
        emit finished();
        return false;
    }
    const bool newFolder = !QFileInfo::exists(m_Folder) && !QFileInfo(m_Folder).isSymLink();
    emit decompileProgress(25, tr("Running apktool..."));
    QStringList args{QString("-Xmx%1m").arg(ProcessUtils::javaHeapSize()), "-jar", apktool, "d"};
    if (!m_Options.smali) {
        args << "-s";
    }
    if (!m_Options.resources) {
        args << "-r";
    }
    if (!m_Options.frameworkTag.isEmpty()) {
        args << "-t" << m_Options.frameworkTag;
    }
    args << m_Options.decodeArguments << QProcess::splitCommand(m_Options.extraArguments) << "-o" << m_Folder << m_Apk;
    if (ProcessUtils::runCommand(java, args).code != 0
            || !QFileInfo(QDir(m_Folder).filePath("apktool.yml")).isFile()) {
        emit decompileFailed(m_Apk);
        emit finished();
        return false;
    }
    QStringList warnings;
    if (m_Options.java) {
        emit decompileProgress(70, tr("Running JADX..."));
        const QString jadx = ProcessUtils::jadxExe();
        QStringList jadxArgs = m_Options.jadxArguments;
        jadxArgs << "-r" << "-d" << m_Folder << m_Apk;
        if (jadx.isEmpty()) {
            warnings << tr("JADX was not found. Check its path in Settings.");
        } else if (ProcessUtils::runCommand(jadx, jadxArgs).code != 0) {
            warnings << tr("JADX reported errors. Java sources may be incomplete. See the console for details.");
        }
    }
    if (QThread::currentThread()->isInterruptionRequested()) {
        emit finished();
        return false;
    }
    if (m_Options.snapshot) {
        emit decompileProgress(90, tr("Creating Git snapshot..."));
        const QString error = newFolder ? createSnapshot(m_Folder)
                                        : tr("Git snapshot skipped because the output folder already existed.");
        if (!error.isEmpty()) {
            warnings << error;
        }
    }
    emit decompileFinished(m_Apk, m_Folder, warnings);
    emit finished();
    return true;
}
