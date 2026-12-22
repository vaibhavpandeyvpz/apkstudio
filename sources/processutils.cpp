#include <QDebug>
#include <QThread>
#include <QDeadlineTimer>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <signal.h>
#endif
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include "processutils.h"

#define REGEXP_CRLF "[\\r\\n]"

static QStringList redactSensitiveArguments(const QStringList &args)
{
    QStringList safe = args;
    const QStringList secretOptions = {
        "--ksPass", "--ksKeyPass", "-storepass", "-keypass"
    };
    for (int i = 0; i + 1 < safe.size(); ++i) {
        if (secretOptions.contains(safe.at(i), Qt::CaseInsensitive)) {
            safe[i + 1] = "********";
            ++i;
        }
    }
    return safe;
}

void ProcessOutput::emitCommandFinished(const ProcessResult &result)
{
    emit commandFinished(result);
}

void ProcessOutput::emitCommandStarting(const QString &exe, const QStringList &args)
{
    emit commandStarting(exe, args);
}

ProcessOutput *ProcessOutput::instance()
{
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    qRegisterMetaType<ProcessResult>("ProcessResult");
#else
    qRegisterMetaType<ProcessResult>();
#endif
    static auto output = new ProcessOutput();
    return output;
}

QString ProcessUtils::adbExe()
{
    QSettings settings;
    QString exe = settings.value("adb_exe").toString();
    if (!exe.isEmpty() && QFileInfo(exe).isFile()) {
        return exe;
    }
    QString name("adb");
#ifdef Q_OS_WIN
    name.append(".exe");
#endif
    if (const auto path = findInPath(name); !path.isEmpty()) return path;
    QStringList roots{qEnvironmentVariable("ANDROID_HOME"), qEnvironmentVariable("ANDROID_SDK_ROOT")};
#ifdef Q_OS_WIN
    const auto local = qEnvironmentVariable("LOCALAPPDATA");
    if (!local.isEmpty()) roots << local + "/Android/Sdk";
#elif defined(Q_OS_MACOS)
    roots << QDir::homePath() + "/Library/Android/sdk";
#else
    roots << QDir::homePath() + "/Android/Sdk";
#endif
    for (const auto &root : roots) {
        if (!QDir::isAbsolutePath(root)) continue;
        const QFileInfo tool(QDir(root), "platform-tools/" + name);
        if (tool.isFile() && tool.isExecutable()) return tool.absoluteFilePath();
    }
    return {};
}

QString ProcessUtils::apktoolJar()
{
    QSettings settings;
    const QString jar = settings.value("apktool_jar", qEnvironmentVariable("APKSTUDIO_APKTOOL")).toString();
    return (!jar.isEmpty() && QFileInfo(jar).isFile()) ? jar : QString();
}

QString ProcessUtils::findInPath(const QString &exe)
{
    return QStandardPaths::findExecutable(exe);
}

QString ProcessUtils::jadxExe()
{
    QSettings settings;
    const QString exe = settings.value("jadx_exe").toString();
    if (QFileInfo(exe).isFile()) {
        return exe;
    }
#ifdef Q_OS_WIN
    for (const QString &name : QStringList{"jadx.bat", "jadx.cmd", "jadx.exe"}) {
        const QString path = findInPath(name);
        if (!path.isEmpty()) {
            return path;
        }
    }
    return QString();
#else
    return findInPath("jadx");
#endif
}

QString ProcessUtils::javaExe()
{
    QSettings settings;
    const QString exe = settings.value("java_exe").toString();
    if (QFileInfo(exe).isFile()) {
        return exe;
    }
#ifdef Q_OS_WIN
    const QString name = "java.exe";
#else
    const QString name = "java";
#endif
    const QString home = qEnvironmentVariable("JAVA_HOME");
    if (!home.isEmpty()) {
        const QFileInfo candidate(QDir(home).filePath("bin/" + name));
        if (candidate.isFile() && candidate.isExecutable()) {
            return candidate.absoluteFilePath();
        }
    }
    return findInPath(name);
}

int ProcessUtils::javaHeapSize()
{
    QSettings settings;
    const int heap = settings.value("java_heap", 256).toInt();
    return heap >= 10 && heap <= 65535 ? heap : 256;
}

ProcessResult ProcessUtils::runCommand(const QString &exe, const QStringList &args, const int timeout, QProcessEnvironment env)
{
#ifdef QT_DEBUG
    qDebug() << "Running" << exe << redactSensitiveArguments(args);
#endif
    auto interrupted = [] { return QThread::currentThread()->isInterruptionRequested(); };
    if (interrupted()) {
        return {ProcessResult::Cancelled, {}, {}};
    }
    if (exe.trimmed().isEmpty() || timeout <= 0) {
        ProcessResult failure;
        failure.error << (exe.trimmed().isEmpty() ? QObject::tr("No executable configured. Check Settings → Binaries.")
                                                   : QObject::tr("Invalid command timeout."));
        ProcessOutput::instance()->emitCommandFinished(failure);
        return failure;
    }
    ProcessOutput::instance()->emitCommandStarting(exe, redactSensitiveArguments(args));
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    const QString java = javaExe();
    if (!java.isEmpty()) {
        // Oracle's javapath launcher works on PATH but is not a Java home.
        QDir bin(QFileInfo(java).canonicalPath());
        const QString path = QDir::toNativeSeparators(bin.absolutePath());
        env.insert("PATH", path + QDir::listSeparator() + env.value("PATH"));
        if (bin.dirName().compare("bin", Qt::CaseInsensitive) == 0 && bin.cdUp()) {
            env.insert("JAVA_HOME", QDir::toNativeSeparators(bin.absolutePath()));
        } else {
            env.remove("JAVA_HOME");
        }
    }

    ProcessResult result;
#ifdef Q_OS_WIN
    if (exe.endsWith(".bat", Qt::CaseInsensitive) || exe.endsWith(".cmd", Qt::CaseInsensitive)) {
        // cmd /s strips the outer quotes. Expand each quoted value only once
        // so spaces, shell metacharacters and literal %VAR% in paths survive.
        const QFileInfo script(exe);
        QStringList values{QDir::toNativeSeparators(script.absoluteFilePath())};
        values.append(args);
        QStringList command;
        for (int i = 0; i < values.size(); ++i) {
            const QString &value = values.at(i);
            if (value.contains('"') || value.contains('\r') || value.contains('\n') || value.contains(QChar::Null)) {
                result.code = -1;
                result.error << QObject::tr("Invalid character in a Windows batch argument.");
                ProcessOutput::instance()->emitCommandFinished(result);
                return result;
            }
            const QString key = QString("APKSTUDIO_ARG_%1").arg(i);
            env.insert(key, value);
            command << "\"%" + key + "%\"";
        }
        process.setWorkingDirectory(script.absolutePath());
        process.setProgram(QDir(qEnvironmentVariable("SystemRoot")).filePath("System32/cmd.exe"));
        process.setNativeArguments("/d /v:off /s /c \"" + command.join(' ') + "\"");
    } else
#endif
    {
        process.setProgram(exe);
        process.setArguments(args);
    }
    process.setProcessEnvironment(env);
#ifdef Q_OS_UNIX
    process.setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
#endif
    process.start(QIODevice::ReadOnly);
    if (process.waitForStarted(timeout * 1000)) {
        // Launchers such as jadx.bat start a JVM. Stop the whole job when
        // cancelled so it cannot keep writing into a subsequent build.
#ifdef Q_OS_WIN
        HANDLE job = CreateJobObjectW(nullptr, nullptr);
        HANDLE child = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(process.processId()));
        const bool grouped = job && child && AssignProcessToJobObject(job, child);
        if (child) {
            CloseHandle(child);
        }
#endif
        // Publish complete lines while the process runs. A split multibyte
        // character stays in the byte buffer until its line is complete.
        QByteArray pending;
        const auto drain = [&](bool finished) {
            pending += process.readAllStandardOutput();
            const auto end = finished ? pending.size() : qMax(pending.lastIndexOf('\n'), pending.lastIndexOf('\r')) + 1;
            if (!end) return;
            static const QRegularExpression separator(REGEXP_CRLF);
            const auto lines = QString::fromLocal8Bit(pending.constData(), end).split(separator, Qt::SkipEmptyParts);
            pending.remove(0, end);
            if (lines.isEmpty()) return;
            result.output.append(lines);
            emit ProcessOutput::instance()->commandOutput(QThread::currentThread(), lines);
        };
        QDeadlineTimer deadline(timeout * 1000);
        while (process.state() != QProcess::NotRunning && !interrupted() && !deadline.hasExpired()) {
            process.waitForFinished(75);
            drain(false);
        }
        if (process.state() != QProcess::NotRunning) {
#ifdef Q_OS_WIN
            if (grouped) {
                TerminateJobObject(job, 1);
            }
#else
            if (process.processId() > 0) {
                ::kill(-pid_t(process.processId()), SIGKILL);
            }
#endif
            process.kill();
            process.waitForFinished(5000);
            result.code = interrupted() ? ProcessResult::Cancelled : -2;
            result.error << (result.code == ProcessResult::Cancelled ? QObject::tr("Command cancelled.")
                : QObject::tr("Command timed out after %1 seconds.").arg(timeout));
        } else {
            result.code = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
            if (process.exitStatus() == QProcess::CrashExit) result.error << QObject::tr("Command stopped unexpectedly.");
        }
#ifdef Q_OS_WIN
        if (job) {
            CloseHandle(job);
        }
#endif
        drain(true);
    } else {
        result.code = -1;
        result.error << process.errorString();
    }
    ProcessOutput::instance()->emitCommandFinished(result);
    return result;
}

QString ProcessUtils::uberApkSignerJar()
{
    QSettings settings;
    const QString jar = settings.value("uas_jar", qEnvironmentVariable("APKSTUDIO_SIGNER")).toString();
    return (!jar.isEmpty() && QFileInfo(jar).isFile()) ? jar : QString();
}
