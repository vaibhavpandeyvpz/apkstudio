#include <algorithm>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QScopeGuard>
#include <QSignalSpy>
#include "apkdecompileworker.h"
#include "apkrecompileworker.h"
#include "adbinstallworker.h"
#include "apksignworker.h"
#include "devicelistworker.h"
#include "deviceexplorer.h"
#include "processutils.h"
#include "packages.h"
#include "apkanalysis.h"
#include <QXmlStreamReader>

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

    void deviceFileListing()
    {
        const auto entries = DeviceFs::parse(
            "drwxrws--- 4096 1735254321 root media_rw ./Pictures\r\n"
            "-rw-r--r-- 5000000000 1735254322 shell shell ./My 'file' $1.apk\n"
            "lrwxrwxrwx 3 1735254323 root root ./bin\n"
            "find: permission denied\n"
            "-rw-r--r-- 10 0 root root ./../outside\n"
            "-rw-r--r-- 10 0 root root ./..\n");
        QCOMPARE(entries.size(), 3);
        QCOMPARE(entries.first().permissions, QString("drwxrws---"));
        QCOMPARE(entries.first().group, QString("media_rw"));
        QCOMPARE(entries.at(1).size, 5000000000LL);
        QCOMPARE(entries.at(1).name, QString("My 'file' $1.apk"));
        QCOMPARE(entries.at(1).modified, 1735254322LL);
        QCOMPARE(entries.last().name, QString("bin"));
    }

    void deviceShellPaths()
    {
        for (const auto &name : {"", ".", "..", "path/file", "a\nb", "x\r"}) {
            QVERIFY(!DeviceFs::validName(name));
        }
        QVERIFY(!DeviceFs::validName(QString("a") + QChar::Null + "b"));
        QVERIFY(DeviceFs::validName(".hidden"));
        QCOMPARE(DeviceFs::quote("/sdcard/it's $(test);"), QString("'/sdcard/it'\\''s $(test);'"));
    }

    void binaryXmlBounds()
    {
        QString error;
        for (const auto &invalid : {"", "0300080010000000", "03000800100000000100080000000000",
                                     "03000800100000000201080008000000"}) {
            QVERIFY(ApkAnalysis::decodeXml(QByteArray::fromHex(invalid), error).isEmpty());
            QVERIFY(!error.isEmpty());
        }
        QCOMPARE(ApkAnalysis::decodeXml("<manifest/>", error), QString("<manifest/>"));
        QVERIFY(error.isEmpty());
    }

    void binaryXmlPrefersCompiledResource()
    {
        // The label has both a raw @string/title and a compiled string ID.
        const auto manifest = QByteArray::fromHex(
            "03000800 a0000000"
            "01001c00 48000000 03000000 00000000 00010000 28000000 00000000"
            "00000000 06000000 0e000000"
            "030361707000 05056c6162656c00 0d0d40737472696e672f7469746c6500 0000"
            "02011000 38000000 01000000 ffffffff ffffffff 00000000 14001400 01000000 00000000"
            "ffffffff 01000000 02000000 08000001 0100027f"
            "03011000 18000000 01000000 ffffffff ffffffff 00000000");
        QString error;
        const auto xml = ApkAnalysis::decodeXml(manifest, error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(xml.contains("label=\"@0x7f020001\""));
    }

    void dexBranchTargets()
    {
        ApkAnalysis::Dex dex;
        // A code item at offset 4 with if-eqz, const-string, goto and return-void.
        dex.bytes = QByteArray(16, '\0') + QByteArray::fromHex("06000000 3800 0500 1a01 0000 28fe 0e00");
        dex.strings << "example";
        dex.definitions.append({"LExample;", "method()V", 4});
        const auto code = ApkAnalysis::code(dex, 0);
        QVERIFY2(code.error.isEmpty(), qPrintable(code.error));
        QCOMPARE(code.instructions.size(), 4);
        QCOMPARE(code.instructions.at(1).offset, 2);
        QVERIFY(code.instructions.at(1).text.contains("example"));
        QVERIFY(code.instructions.at(0).text.endsWith("0005"));
        QVERIFY(code.instructions.at(2).text.endsWith("0002"));
        dex.bytes[22] = 3; // Branch into the middle of const-string.
        QVERIFY(!ApkAnalysis::code(dex, 0).error.isEmpty());
        dex.bytes.chop(1);
        QVERIFY(!ApkAnalysis::code(dex, 0).error.isEmpty());
    }

    void inspectLocalPackage()
    {
        const auto file = QFINDTESTDATA("fixtures/hello/hello.apk");
        QVERIFY(!file.isEmpty());
        const auto res = ApkAnalysis::resources(file);
        QVERIFY2(res->error.isEmpty(), qPrintable(res->error));
        QVERIFY2(res->tableError.isEmpty(), qPrintable(res->tableError));
        QVERIFY(!res->rows.isEmpty());
        QCOMPARE(res->metadata.value("package").toString(), "studio.fixture.hello");
        QVERIFY(res->xmlFiles.contains("res/layout/main.xml"));
        QVERIFY(res->xmlFiles.contains("AndroidManifest.xml"));
        QVERIFY(ApkAnalysis::resources(file) == res);
        QString error;
        QXmlStreamReader xml(ApkAnalysis::xmlFile(file, "AndroidManifest.xml", error));
        while (!xml.atEnd()) xml.readNext();
        QVERIFY(!xml.hasError());
        const auto data = ApkAnalysis::dex(file, "classes.dex");
        QVERIFY2(data->error.isEmpty(), qPrintable(data->error));
        QVERIFY(!data->classes.isEmpty());
        QVERIFY(!data->definitions.isEmpty());
        QVERIFY(!data->uses.isEmpty());
        QVERIFY(data->strings.contains("tap_count"));
        QVERIFY(ApkAnalysis::dex(file, "classes.dex") == data);
        for (auto i = data->uses.cbegin(); i != data->uses.cend(); ++i) {
            for (const auto &use : i.value()) {
                const auto code = ApkAnalysis::code(*data, use.method);
                QVERIFY2(code.error.isEmpty(), qPrintable(code.error));
                QVERIFY(std::any_of(code.instructions.begin(), code.instructions.end(), [&](const auto &row) {
                    return row.offset == use.offset && row.text.startsWith("const-string");
                }));
            }
        }
        const auto copy = temp.filePath("cache.apk");
        QVERIFY(QFile::copy(file, copy));
        const auto cached = ApkAnalysis::resources(copy);
        QFile output(copy);
        QVERIFY(output.open(QIODevice::ReadWrite));
        QVERIFY(output.setFileTime(QFileInfo(copy).lastModified().addSecs(-10), QFileDevice::FileModificationTime));
        output.close();
        const auto refreshed = ApkAnalysis::resources(copy);
        QVERIFY(refreshed != cached);
        QVERIFY(refreshed->error.isEmpty());
    }

    void signingReportFormats()
    {
        const QString digest(64, 'a');
        Packages::Part part;
        for (const QString prefix : {"Signer #1", "V1 Signer:", "V2 Signer:", "V3.0 Signer:", "V3.1 Signer:"}) {
            const auto report = QString("Number of signers: 1\n%1 certificate DN: CN=Test\n"
                                        "%1 certificate SHA-256 digest: %2\n").arg(prefix, digest);
            const auto lines = Packages::parseSigningReport(report, part);
            QCOMPARE(part.signer, "CN=Test");
            QCOMPARE(part.certificate, digest);
            QCOMPARE(lines.size(), 3);
            QCOMPARE(lines.last().toString(), prefix + " certificate SHA-256 digest: " + digest);
        }
        Packages::parseSigningReport("V3.0 Signer: certificate SHA-256 digest: bad\n"
                                     "V3.0 Signer: public key SHA-256 digest: " + digest, part);
        QVERIFY(part.certificate.isEmpty());
        QVERIFY(part.signer.isEmpty());
    }

    void installedAppsForActiveUser()
    {
        auto apps = Packages::parseAppList(
            "package:/data/app/org.example.app-abc==/base.apk=org.example.app versionCode:71\r\n"
            "package:/data/app/invalid.apk=invalid;name\n", false, "10");
        apps.append(Packages::parseAppList("package:/system/app/Example/Example.apk=org.example.system", true, "10"));
        QCOMPARE(apps.size(), 2);
        QCOMPARE(apps.first().package, QString("org.example.app"));
        QCOMPARE(apps.first().path, QString("/data/app/org.example.app-abc==/base.apk"));
        QCOMPARE(apps.first().version, QString("71"));
        QVERIFY(!apps.first().system);
        QVERIFY(apps.last().system);
        QVERIFY(apps.last().version.isEmpty());
        Packages::applyAppMetadata(apps,
            "  Package [org.example.app] (abc):\n    versionName=1.0.70\n"
            "    lastUpdateTime=2026-12-22 10:18:08\n"
            "    User 0: installed=true\n      firstInstallTime=2020-09-01 12:30:00\n"
            "    User 10: installed=true\n      firstInstallTime=2026-12-21 11:12:13\n"
            "  Package [org.example.system] (def):\n    firstInstallTime=2018-07-31 23:33:34\n"
            "  Package [org.example.system] (old):\n    firstInstallTime=ignored\n");
        QCOMPARE(apps.first().versionName, QString("1.0.70"));
        QCOMPARE(apps.first().installed, QString("2026-12-21 11:12:13"));
        QCOMPARE(apps.first().updated, QString("2026-12-22 10:18:08"));
        QCOMPARE(apps.last().installed, QString("2018-07-31 23:33:34"));
    }

    void packageIdentityAndSplits()
    {
        QVERIFY(Packages::validId("android"));
        QVERIFY(Packages::validId("org.example.app_2"));
        for (const auto &invalid : {"", ".app", "org..app", "org.app\n", "org.app;id", "org.app --other"})
            QVERIFY(!Packages::validId(invalid));
        QCOMPARE(Packages::kind("config.x86_64"), QString("Architecture"));
        QCOMPARE(Packages::kind("config.en"), QString("Language"));
        QCOMPARE(Packages::kind("config.hdpi"), QString("Density"));
        Packages::Part base;
        base.package = "org.example.app";
        base.version = "71";
        base.certificate = "original";
        auto split = base;
        split.split = "config.x86";
        QVERIFY(Packages::validate({split, base}, true).isEmpty());
        QVERIFY(!Packages::validate({split}, true).isEmpty());
        QVERIFY(!Packages::validate({base, split, split}, true).isEmpty());
        QVERIFY(!Packages::validate({base, base}, true).isEmpty());
        split.certificate.clear();
        QVERIFY(!Packages::validate({base, split}, true).isEmpty());
        split.certificate = "other";
        QVERIFY(!Packages::validate({base, split}, true).isEmpty());
        split.version = "72";
        QVERIFY(!Packages::validate({base, split}, false).isEmpty());
        split.version = "71";
        split.package = "org.example.other";
        QVERIFY(!Packages::validate({base, split}, false).isEmpty());
    }

    void packageOutputsNeverOverwrite()
    {
        QTemporaryDir work;
        QVERIFY(work.isValid());
        const auto path = work.filePath("classes.dex");
        QString error;
        QVERIFY(Packages::saveNew(path, "invalid", error));
        QVERIFY(!Packages::saveNew(path, "replacement", error));
        QFile input(path);
        QVERIFY(input.open(QIODevice::ReadOnly));
        QCOMPARE(input.readAll(), QByteArray("invalid"));
        QVERIFY(!Packages::decodeDex(path, work.filePath("workspace"), error));
        QVERIFY(!QFileInfo::exists(work.filePath("workspace")));
    }

    void streamedDeviceLists()
    {
        const QByteArray online = "emulator-5560  device product:phone model:Test_Phone transport_id:12\n"
                                  "192.0.2.15:5555 unauthorized transport_id:18\n";
        const QByteArray offline = "emulator-5560 offline transport_id:12\n";
        auto frame = [](QByteArray bytes) {
            const auto size = QByteArray::number(bytes.size(), 16).rightJustified(4, '0');
            return size + bytes.replace("\n", "\r\n");
        };
        const auto first = frame(online);
        QList<DeviceInfo> devices;
        QByteArray buffer;
        for (int i = 0; i < first.size() - 1; ++i) {
            buffer += first.at(i);
            QVERIFY(!DeviceListWorker::readSnapshot(buffer, devices));
        }
        buffer += first.right(1) + frame(offline) + "0000";
        QVERIFY(DeviceListWorker::readSnapshot(buffer, devices));
        QCOMPARE(devices.size(), 2);
        QCOMPARE(devices.first().model, QString("Test Phone"));
        QCOMPARE(devices.first().transport, QString("12"));
        QVERIFY(devices.first().online());
        QCOMPARE(devices.last().serial, QString("192.0.2.15:5555"));
        QVERIFY(!devices.last().canTransfer());
        QVERIFY(DeviceListWorker::readSnapshot(buffer, devices));
        QCOMPARE(devices.size(), 1);
        QCOMPARE(devices.first().status, QString("offline"));
        QVERIFY(!devices.first().canReboot());
        QVERIFY(DeviceListWorker::readSnapshot(buffer, devices));
        QVERIFY(devices.isEmpty());
        QVERIFY(buffer.isEmpty());
    }

    void deviceCapabilities()
    {
        for (const auto &state : {"no permissions", "offline", "unauthorized", "authorizing", "sideload", "unknown"}) {
            const auto device = DeviceListWorker::parseDeviceLine(QString("serial\t%1 transport_id:1").arg(state));
            QCOMPARE(device.status, QString(state));
            QVERIFY(!device.online() && !device.canTransfer() && !device.canReboot());
        }
        const auto recovery = DeviceListWorker::parseDeviceLine("usb-1 recovery");
        QVERIFY(!recovery.online() && recovery.canTransfer() && recovery.canReboot());
        const auto loader = DeviceListWorker::parseDeviceLine("usb-2 bootloader");
        QVERIFY(!loader.online() && !loader.canTransfer() && loader.canReboot());
        const auto fastboot = DeviceListWorker::parseDeviceLine("usb-3\tfastboot", true);
        QVERIFY(fastboot.fastboot && !fastboot.canTransfer() && fastboot.canReboot());
        QCOMPARE(fastboot.status, QString("bootloader"));
        QVERIFY(DeviceListWorker::parseDeviceLine("List of devices attached").serial.isEmpty());
        QVERIFY(DeviceListWorker::parseDeviceLine("* daemon started successfully *").serial.isEmpty());
    }

    void outputArrivesBeforeCompletion()
    {
#ifdef Q_OS_WIN
        const auto script = temp.filePath("progress.cmd");
        writeExecutable(script, "@echo off\r\necho first\r\necho.\r\n<nul set /p =last\r\nexit /b 0\r\n");
#else
        const auto script = temp.filePath("progress.sh");
        writeExecutable(script, "#!/bin/sh\nprintf 'first\\r\\n\\nlast'\n");
#endif
        QStringList lines;
        bool finished = false;
        QObject receiver;
        connect(ProcessOutput::instance(), &ProcessOutput::commandOutput, &receiver,
                [&](QThread *worker, const QStringList &batch) {
            QCOMPARE(worker, QThread::currentThread());
            QVERIFY(!finished);
            lines += batch;
        });
        connect(ProcessOutput::instance(), &ProcessOutput::commandFinished, &receiver,
                [&](const ProcessResult &) { finished = true; });
        const auto result = ProcessUtils::runCommand(script);
        QVERIFY(finished);
        QCOMPARE(result.code, 0);
        QCOMPARE(lines, QStringList({"first", "last"}));
        QCOMPARE(result.output, lines);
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

    void standaloneBuildOutput()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
#ifdef Q_OS_WIN
        const auto java = project.filePath("java.cmd");
        writeExecutable(java, "@echo off\r\nexit /b 0\r\n");
#else
        const auto java = project.filePath("java");
        writeExecutable(java, "#!/bin/sh\nexit 0\n");
#endif
        QSettings().setValue("java_exe", java);
        QSettings().setValue("apktool_jar", java);
        writeExecutable(project.filePath("apktool.yml"), "apkFileName: 'My app.apk'\n");
        writeExecutable(project.filePath("dist/00-stale.apk"), "old");
        const auto expected = project.filePath("dist/My app.apk");
        writeExecutable(expected, "old");
        QString output, error;
        QVERIFY(!ApkRecompileWorker::build(project.path(), {}, output, error));
        QVERIFY(output.isEmpty());
        QCOMPARE(QFileInfo(expected).size(), 3);
        QObject receiver;
        connect(ProcessOutput::instance(), &ProcessOutput::commandStarting, &receiver,
                [&](const QString &, const QStringList &args) {
            QCOMPARE(args.count("-o"), 1);
            writeExecutable(args.last(), "fresh");
        });
        QVERIFY(ApkRecompileWorker::build(project.path(), {}, output, error));
        QCOMPARE(output, expected);
        QCOMPARE(QFileInfo(expected).size(), 5);
        QCOMPARE(QFileInfo(project.filePath("dist/00-stale.apk")).size(), 3);
        QVERIFY(ApkRecompileWorker::build(project.path(), {"--output=out/release.apk"}, output, error));
        QCOMPARE(output, project.filePath("out/release.apk"));
        QVERIFY(!ApkRecompileWorker::build(project.path(), {"-o", "a.apk", "-ob.apk"}, output, error));
        QVERIFY(!ApkRecompileWorker::build(project.path(), {"--output"}, output, error));
        writeExecutable(project.filePath("apktool.yml"), "apkFileName: ../../outside.apk\n");
        QCOMPARE(ApkRecompileWorker::outputPath(project.path(), {}, error),
                 project.filePath("dist/" + QDir(project.path()).dirName() + ".apk"));
    }

    void commandAndInstallFailures()
    {
        QSettings().setValue("java_heap", "invalid");
        QCOMPARE(ProcessUtils::javaHeapSize(), 256);
        const auto missing = ProcessUtils::runCommand({});
        QVERIFY(missing.code != 0);
        QVERIFY(!missing.error.isEmpty());
        QVERIFY(!AdbInstallWorker::succeeded({0, {}, {"Performing Streamed Install"}}));
        QVERIFY(!AdbInstallWorker::succeeded({0, {}, {"Failure [INSTALL_FAILED_INVALID_APK]"}}));
        QVERIFY(!AdbInstallWorker::succeeded({1, {}, {"Success"}}));
        QVERIFY(AdbInstallWorker::failureMessage({1, {}, {"Failure [INSTALL_FAILED_NO_MATCHING_ABIS]"}}).contains("CPU"));
        QStringList paths{"previous.apk"};
        QString reason;
        QVERIFY(!Packages::devicePaths({}, {}, paths, reason));
        QVERIFY(paths.isEmpty());
        QVERIFY(AdbInstallWorker::succeeded({0, {}, {"Performing Streamed Install", "Success"}}));
        QTemporaryDir dir;
        const auto path = dir.filePath("missing");
        QString output, error;
        QVERIFY(!ApkRecompileWorker::build(path, {}, output, error));
        QVERIFY(!ApkRecompileWorker::buildSigned(path, {}, [](int, const QString &) {}, output, error));
        QVERIFY(!QFileInfo::exists(path));
    }

    void failedSigningPreservesOriginal()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto apk = dir.filePath("input.apk");
        writeExecutable(apk, "original bytes");
#ifdef Q_OS_WIN
        const auto tool = dir.filePath("tool.cmd");
        writeExecutable(tool, "@exit /b 1\r\n");
#else
        const auto tool = dir.filePath("tool");
        writeExecutable(tool, "#!/bin/sh\nexit 1\n");
#endif
        QSettings().setValue("java_exe", tool);
        QSettings().setValue("uas_jar", tool);
        QObject context;
        QString copy;
        connect(ProcessOutput::instance(), &ProcessOutput::commandStarting, &context,
                [&](const QString &, const QStringList &args) {
            copy = args.value(args.indexOf("-a") + 1);
            if (!copy.isEmpty() && copy != apk) writeExecutable(copy, "partial");
        });
        QString error;
        QVERIFY(!ApkSignWorker::signExisting(apk, error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!copy.isEmpty() && copy != apk && !QFileInfo::exists(copy));
        QFile file(apk);
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("original bytes"));
    }

    void deployFreshOutput()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
#ifdef Q_OS_WIN
        const auto tool = project.filePath("tool.cmd");
        writeExecutable(tool, "@echo off\r\necho Success\r\nexit /b 0\r\n");
#else
        const auto tool = project.filePath("tool");
        writeExecutable(tool, "#!/bin/sh\necho Success\nexit 0\n");
#endif
        for (const auto key : {"java_exe", "apktool_jar", "uas_jar", "adb_exe"}) {
            QSettings().setValue(key, tool);
        }
        const auto stale = project.filePath("dist/" + QDir(project.path()).dirName() + "-signed.apk");
        writeExecutable(stale, "old");
        bool makeOutput = false;
        QList<QStringList> commands;
        QObject receiver;
        connect(ProcessOutput::instance(), &ProcessOutput::commandStarting, &receiver,
                [&](const QString &, const QStringList &args) {
            commands << args;
            if (makeOutput && args.contains("-o")) {
                writeExecutable(args.last(), "fresh");
            }
        });
        QString output, error;
        const auto deploy = [&](const QStringList &args) {
            commands.clear();
            return ApkRecompileWorker::deploy(project.path(), args, "device-1",
                [](int, const QString &) {}, output, error);
        };
        QVERIFY(!deploy({"--output=other.apk"}));
        QVERIFY(commands.isEmpty());
        QVERIFY(!deploy({})); // No output even though the build returned zero.
        QCOMPARE(commands.size(), 1);
        QVERIFY(output.isEmpty());
        makeOutput = true;
        QSettings().setValue("signing_alias", "missing-keystore");
        QVERIFY(!deploy({}));
        QCOMPARE(commands.size(), 1);
        QVERIFY(output.isEmpty());
        QSettings().remove("signing_alias");
        QVERIFY2(deploy({"-f"}), qPrintable(error));
        QCOMPARE(commands.size(), 3);
        QVERIFY(commands[0].contains("-f"));
        QVERIFY(commands[1].contains("--overwrite"));
        QCOMPARE(commands[1].value(commands[1].indexOf("-a") + 1), commands[0].last());
        QCOMPARE(commands[2], QStringList({"-s", "device-1", "install", "-r", output}));
        QVERIFY(output != stale);
        QCOMPARE(QFileInfo(output).size(), 5);
        QCOMPARE(QFileInfo(stale).size(), 3);
    }

    void decodeWithOptionalSteps()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        const auto oldHome = qgetenv("HOME");
        const auto restore = qScopeGuard([&] {
            if (oldHome.isNull()) {
                qunsetenv("HOME");
            } else {
                qputenv("HOME", oldHome);
            }
        });
        qputenv("HOME", home.path().toLocal8Bit());
        writeExecutable(home.filePath(".gitconfig"), "[user]\n name = Test\n email = test@example.invalid\n");
        const auto folder = home.filePath("example & test");
        const auto apk = home.filePath("test.apk");
        const auto jar = home.filePath("tool.jar");
        writeExecutable(jar, "");
#ifdef Q_OS_WIN
        const auto java = home.filePath("java.cmd");
        const auto jadx = home.filePath("jadx.cmd");
        writeExecutable(java, "@exit /b 0\r\n");
        writeExecutable(jadx, "@exit /b 1\r\n");
#else
        const auto java = home.filePath("java");
        const auto jadx = home.filePath("jadx");
        writeExecutable(java, "#!/bin/sh\nexit 0\n");
        writeExecutable(jadx, "#!/bin/sh\nexit 1\n");
#endif
        QSettings().setValue("java_exe", java);
        QSettings().setValue("apktool_jar", jar);
        QSettings().setValue("jadx_exe", jadx);
        DecompileOptions options;
        options.java = true;
        options.snapshot = true;
        options.jadxArguments = {"--deobf"};
        options.extraArguments = "--no-debug-info";
        ApkDecompileWorker worker(apk, folder, options);
        QSignalSpy completed(&worker, &ApkDecompileWorker::decompileFinished);
        QSignalSpy failed(&worker, &ApkDecompileWorker::decompileFailed);
        worker.decompile();
        QCOMPARE(failed.count(), 1); // Exit code zero without apktool.yml is not a project.
        QCOMPARE(completed.count(), 0);
        QStringList javaArgs, jadxArgs;
        connect(ProcessOutput::instance(), &ProcessOutput::commandStarting, &worker,
                [&](const QString &exe, const QStringList &args) {
            if (exe == java) {
                javaArgs = args;
                writeExecutable(folder + "/apktool.yml", "version: 2\n");
                writeExecutable(folder + "/build/artifact", "generated");
                writeExecutable(folder + "/dist/output.apk", "generated");
                writeExecutable(folder + "/.gitignore", "local-only\n");
            } else if (exe == jadx) {
                jadxArgs = args;
            }
        });
        QStringList errors;
        connect(ProcessOutput::instance(), &ProcessOutput::commandFinished, &worker, [&](const ProcessResult &result) {
            if (result.code != 0) {
                errors << result.error << result.output;
            }
        });
        worker.decompile();
        QCOMPARE(completed.count(), 1);
        QVERIFY(javaArgs.contains("--no-debug-info"));
        QVERIFY(!javaArgs.contains("--deobf"));
        QCOMPARE(jadxArgs, QStringList({"--deobf", "-r", "-d", folder, apk}));
        auto warnings = completed.takeFirst().at(2).toStringList();
        QVERIFY(warnings.value(0).contains("JADX"));
        const auto git = ProcessUtils::findInPath("git");
        if (git.isEmpty()) {
            QCOMPARE(warnings.size(), 2);
            return;
        }
        QVERIFY2(warnings.size() == 1, qPrintable((warnings + errors).join(", ")));
        const auto files = ProcessUtils::runCommand(git, {"-C", folder, "ls-tree", "--name-only", "HEAD"});
        QCOMPARE(files.code, 0);
        QCOMPARE(files.output, QStringList({".gitignore", "apktool.yml"}));
        QFile ignore(folder + "/.gitignore");
        QVERIFY(ignore.open(QIODevice::ReadOnly));
        QCOMPARE(ignore.readAll(), "local-only\n");
        ignore.close();
        worker.decompile();
        QCOMPARE(completed.count(), 1);
        QVERIFY(completed.takeFirst().at(2).toStringList().last().contains("already existed"));
    }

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
