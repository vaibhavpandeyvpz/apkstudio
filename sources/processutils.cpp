#include <QDebug>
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

ProcessOutput* ProcessOutput::m_Self = nullptr;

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
    if (!m_Self) {
        m_Self = new ProcessOutput();
    }
    return m_Self;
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
    return findInPath(name);
}

QString ProcessUtils::apktoolJar()
{
    QSettings settings;
    const QString jar = settings.value("apktool_jar").toString();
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
    return settings.value("java_heap", 256).toInt();
}

ProcessResult ProcessUtils::runCommand(const QString &exe, const QStringList &args, const int timeout)
{
#ifdef QT_DEBUG
    qDebug() << "Running" << exe << redactSensitiveArguments(args);
#endif
    ProcessOutput::instance()->emitCommandStarting(exe, redactSensitiveArguments(args));
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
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
    process.start(QIODevice::ReadOnly);
    if (process.waitForStarted(timeout * 1000)) {
        if (!process.waitForFinished(timeout * 1000)) {
            process.kill();
            process.waitForFinished(5000);
            result.code = -2;
        } else {
            result.code = process.exitCode();
        }
        const QString output = QString::fromLocal8Bit(process.readAllStandardOutput());
        result.output = output.split(QRegularExpression(REGEXP_CRLF), Qt::SkipEmptyParts);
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
    const QString jar = settings.value("uas_jar").toString();
    return (!jar.isEmpty() && QFileInfo(jar).isFile()) ? jar : QString();
}
