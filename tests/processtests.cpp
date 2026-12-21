#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include "adbinstallworker.h"
#include "processutils.h"

class ProcessTests : public QObject
{
    Q_OBJECT
    QTemporaryDir temp;

    static void writeExecutable(const QString &path, const QByteArray &content)
    {
        QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
        QFile file(path);
        QVERIFY(file.open(QFile::WriteOnly));
        QCOMPARE(file.write(content), content.size());
        file.close();
#ifndef Q_OS_WIN
        QVERIFY(file.setPermissions(file.permissions() | QFile::ExeOwner));
#endif
    }

private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        QCoreApplication::setOrganizationName("ApkStudioTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
        QVERIFY(QSettings().fileName().startsWith(temp.path()));
    }

    void init()
    {
        QSettings().clear();
        qunsetenv("JAVA_HOME");
    }

    void javaSelection()
    {
#ifdef Q_OS_WIN
        const QString name = "java.exe";
#else
        const QString name = "java";
#endif
        const QString home = temp.filePath("Java Home");
        const QString java = home + "/bin/" + name;
        const QString configured = temp.filePath("Other JDK/bin/" + name);
        writeExecutable(java, "");
        writeExecutable(configured, "");
        qputenv("JAVA_HOME", home.toLocal8Bit());
        QCOMPARE(ProcessUtils::javaExe(), java);
        QSettings().setValue("java_exe", configured);
        QCOMPARE(ProcessUtils::javaExe(), configured);
        QSettings().setValue("java_exe", temp.path());
        QCOMPARE(ProcessUtils::javaExe(), java);
    }

#ifdef Q_OS_WIN
    void windowsBatchPaths()
    {
        const QString script = temp.filePath("APK Studio/tools/jadx/bin/jadx.bat");
        writeExecutable(script, "@echo off\r\necho %1\r\necho %2\r\necho %3\r\necho %4\r\n");
        const QStringList args{"-r", "-d", "C:\\Project & data\\out dir", "C:\\%PATH%\\hello!.apk"};
        QSettings().setValue("jadx_exe", script);
        const auto result = ProcessUtils::runCommand(ProcessUtils::jadxExe(), args, 5);
        QCOMPARE(result.code, 0);
        QCOMPARE(result.output.size(), args.size());
        for (int i = 0; i < args.size(); ++i) {
            QCOMPARE(result.output.at(i), "\"" + args.at(i) + "\"");
        }
        QVERIFY(ProcessUtils::runCommand(script, {"bad\"path"}, 5).code != 0);
    }

    void javaLauncherOnPath()
    {
        const QString shim = temp.filePath("Oracle/Java/javapath/java.exe");
        const QString script = temp.filePath("check java.cmd");
        writeExecutable(shim, "");
        writeExecutable(script, "@echo off\r\nif defined JAVA_HOME exit /b 1\r\nwhere java.exe\r\n");
        qputenv("JAVA_HOME", "C:\\invalid-home");
        QSettings().setValue("java_exe", shim);
        const auto result = ProcessUtils::runCommand(script, {}, 5);
        QCOMPARE(result.code, 0);
        QCOMPARE(QFileInfo(result.output.value(0)), QFileInfo(shim));
    }
#endif

    void adbSerialPrecedesInstall()
    {
#ifdef Q_OS_WIN
        const QString adb = temp.filePath("platform tools/adb.cmd");
        writeExecutable(adb, "@exit /b 0\r\n");
#else
        const QString adb = temp.filePath("platform tools/adb");
        writeExecutable(adb, "#!/bin/sh\nexit 0\n");
#endif
        QSettings().setValue("adb_exe", adb);
        AdbInstallWorker worker("my app.apk", "serial");
        QStringList actual;
        connect(ProcessOutput::instance(), &ProcessOutput::commandStarting, &worker,
                [&](const QString &, const QStringList &args) { actual = args; });
        worker.install();
        QCOMPARE(actual, QStringList({"-s", "serial", "install", "-r", "my app.apk"}));
    }
};

QTEST_GUILESS_MAIN(ProcessTests)
#include "processtests.moc"
