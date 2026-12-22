#include "apksignworker.h"
#include "keystoregeneratedialog.h"
#include "keystoregenerateworker.h"
#include "packages.h"
#include "signingconfigdialog.h"
#include <QCheckBox>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>
#include <QtTest>

static void isolateSettings(const QString &root)
{
    QCoreApplication::setOrganizationName("StudioTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root);
}

class WorkflowTests : public QObject
{
    Q_OBJECT
    QTemporaryDir settings;
    QString apk;
    QJsonObject result;
    QByteArray diagnostics;

    static QByteArray contents(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return { };
        return file.readAll();
    }

    // Run the real dispatcher in a child so stdout, stderr and exit codes are observable.
    void cli(QStringList args, int expected = 0)
    {
        QSettings().sync();
        QProcess process;
        process.start(
            QCoreApplication::applicationFilePath(), QStringList { "--test-cli", settings.path() } + args);
        QVERIFY2(process.waitForStarted(), qPrintable(process.errorString()));
        QVERIFY2(process.waitForFinished(120000), qPrintable(process.errorString()));
        const auto out = process.readAllStandardOutput();
        diagnostics = process.readAllStandardError();
        QCOMPARE(process.exitStatus(), QProcess::NormalExit);
        QVERIFY2(process.exitCode() == expected, diagnostics.constData());
        if (expected) {
            QVERIFY(out.isEmpty());
            QVERIFY(!diagnostics.trimmed().isEmpty());
        } else {
            const auto doc = QJsonDocument::fromJson(out);
            QVERIFY2(doc.isObject(), out.constData());
            result = doc.object();
        }
    }

    static QAbstractButton *acceptButton(QDialog &dialog)
    {
        const auto box = dialog.findChild<QDialogButtonBox *>();
        if (box)
            for (auto button : box->buttons())
                if (box->buttonRole(button) == QDialogButtonBox::AcceptRole) return button;
        return nullptr;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(settings.isValid());
        isolateSettings(settings.path());
        apk = QFINDTESTDATA("fixtures/hello/hello.apk");
        QVERIFY(!apk.isEmpty());
    }
    void init() { QSettings().clear(); }

    void missingArguments_data()
    {
        QTest::addColumn<QString>("command");
        for (auto name : { "unknown", "inspect", "apps", "pull", "extract", "install", "merge", "decode", "build",
                 "dex-open", "dex-build" })
            QTest::newRow(name) << QString(name);
    }
    void missingArguments()
    {
        QFETCH(QString, command);
        cli({ command }, 1);
        QVERIFY(diagnostics.contains("APK Studio --cli COMMAND"));
    }

    void invalidInputs()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto out = dir.filePath("output");
        const auto missing = dir.filePath("missing.apk");
        cli({ "decode", missing, out }, 1);
        QVERIFY(diagnostics.contains("Cannot read"));
        cli({ "extract", missing, out }, 1);
        cli({ "dex-build", dir.path(), out + ".dex" }, 1);
        cli({ "dex-open", missing, out }, 1);
        cli({ "inspect", dir.path() }, 1);
        cli({ "build", dir.path(), "--unexpected" }, 1);
        QVERIFY(QDir(dir.path()).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot));
        for (auto cmd : { "extract", "decode", "dex-open", "dex-build" }) {
            cli({ cmd, missing, dir.path() }, 1);
            QVERIFY(diagnostics.contains("Output already exists"));
        }
    }

    void deviceCommands()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QFileInfo(TEST_ADB).isExecutable());
        QSettings().setValue("adb_exe", TEST_ADB);
        qputenv("TEST_DEVICE_APK", apk.toUtf8());
        qputenv("TEST_DEVICE_LOG", dir.filePath("calls").toUtf8());
        const auto target = dir.filePath("app");
        cli({ "apps", "test-serial", "--system" });
        const auto rows = result["applications"].toArray();
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().toObject()["package"].toString(), "org.example.system");
        cli({ "pull", "test-serial", "org.example.app", target });
        QCOMPARE(contents(target + "/base.apk"), contents(apk));
        cli({ "install", "test-serial", apk });
        QCOMPARE(result["device"].toString(), "test-serial");
        cli({ "apps", "missing-device" }, 1);
        cli({ "pull", "test-serial", "org.example.app", target }, 1);
        cli({ "install", "missing-device", apk }, 1);
    }

    void archiveRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto archive = dir.filePath("test bundle.apks");
        const auto out = dir.filePath("new folder");
        const auto original = contents(apk);
        QVERIFY(!original.isEmpty());
        QZipWriter zip(archive);
        zip.addFile("splits/base.apk", original);
        zip.addFile("metadata.txt", QByteArray("ignored"));
        zip.close();
        QCOMPARE(zip.status(), QZipWriter::NoError);
        cli({ "extract", archive, out });
        QCOMPARE(result["output"].toString(), out);
        QCOMPARE(QDir(out).entryList(QDir::Files), QStringList { "part-1.apk" });
        QCOMPARE(contents(out + "/part-1.apk"), original);
        cli({ "inspect", out });
        const auto parts = result["apks"].toArray();
        QCOMPARE(parts.size(), 1);
        QCOMPARE(parts.first().toObject()["package"].toString(), "studio.fixture.hello");
        cli({ "extract", archive, out }, 1);
        QCOMPARE(contents(out + "/part-1.apk"), original);
    }

    void malformedArchive()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto archive = dir.filePath("invalid.apks");
        const auto out = dir.filePath("extract");
        QZipWriter zip(archive);
        zip.addFile("part.apk", QByteArray("incomplete"));
        zip.addFile("empty.apk", QByteArray());
        zip.close();
        cli({ "extract", archive, out }, 1);
        QVERIFY(diagnostics.contains("empty.apk"));
        QVERIFY(!QFileInfo::exists(out));
        QCOMPARE(QDir(dir.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot),
            QStringList { "invalid.apks" });
    }

    void dexRoundTrip()
    {
        if (!qEnvironmentVariableIsSet("APKSTUDIO_APKTOOL")) QSKIP("Set APKSTUDIO_APKTOOL.");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto input = dir.filePath("original.dex");
        const auto folder = dir.filePath("dex project");
        const auto output = dir.filePath("assembled.dex");
        const auto original = QZipReader(apk).fileData("classes.dex");
        QString error;
        QVERIFY(original.startsWith("dex\n"));
        QVERIFY(Packages::saveNew(input, original, error));
        cli({ "dex-open", input, folder });
        QCOMPARE(contents(folder + "/.apkstudio-dex"), QByteArray("original.dex"));
        QVERIFY(QDir(folder + "/smali").exists());
        cli({ "dex-build", folder, output });
        QVERIFY(contents(output).startsWith("dex\n"));
        cli({ "dex-open", output, dir.filePath("roundtrip") });
        QCOMPARE(contents(input), original);
    }

    void signingForms()
    {
        KeystoreGenerateDialog keys;
        const auto generate = acceptButton(keys);
        QVERIFY(generate && !generate->isEnabled());
        const auto edits = keys.findChildren<QLineEdit *>(QString(), Qt::FindDirectChildrenOnly);
        QCOMPARE(edits.size(), 4);
        int masked = 0;
        for (auto edit : edits) {
            if (edit->echoMode() == QLineEdit::Password) ++masked;
            edit->setText("example");
        }
        QCOMPARE(masked, 2);
        QVERIFY(generate->isEnabled());
        for (auto edit : edits) {
            edit->clear();
            QVERIFY(!generate->isEnabled());
            edit->setText("example");
        }
        QSettings().setValue("signing_alias", "original");
        for (bool save : { false, true }) {
            SigningConfigDialog dialog;
            auto check = dialog.findChild<QCheckBox *>();
            QVERIFY(check && check->isChecked());
            check->setChecked(false);
            auto alias = dialog.findChild<SigningConfigWidget *>();
            QVERIFY(alias && alias->alias() == "original");
            for (auto edit : alias->findChildren<QLineEdit *>())
                if (edit->text() == "original") edit->setText("changed");
            auto sign = acceptButton(dialog);
            QVERIFY(sign);
            if (save)
                sign->click();
            else
                dialog.reject();
            QCOMPARE(QSettings().value("signing_alias").toString(), save ? "changed" : "original");
            QCOMPARE(QSettings().value("signing_zipalign", true).toBool(), !save);
        }
    }

    void signingAndMerge()
    {
        if (!qEnvironmentVariableIsSet("APKSTUDIO_SIGNER") || !qEnvironmentVariableIsSet("APKSTUDIO_APKTOOL"))
            QSKIP("Set APKSTUDIO_APKTOOL and APKSTUDIO_SIGNER.");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto key = dir.filePath("keys/test.p12");
        const auto base = dir.filePath("base.apk");
        const auto pass = QUuid::createUuid().toString(QUuid::Id128);
        KeystoreGenerateWorker worker(key, pass, "test", pass, 30, "RSA", 2048);
        QSignalSpy generated(&worker, &KeystoreGenerateWorker::generateFinished);
        QSignalSpy failed(&worker, &KeystoreGenerateWorker::generateFailed);
        QSignalSpy finished(&worker, &KeystoreGenerateWorker::finished);
        worker.generate();
        if (!failed.isEmpty()) QFAIL(qPrintable(failed.first().first().toString()));
        QCOMPARE(generated.size(), 1);
        QCOMPARE(generated.first().first().toString(), key);
        const auto keyBytes = contents(key);
        QVERIFY(!keyBytes.isEmpty());
        worker.generate();
        QCOMPARE(failed.size(), 1);
        QCOMPARE(finished.size(), 2);
        QCOMPARE(contents(key), keyBytes);

        const auto original = contents(apk);
        QVERIFY(QFile::copy(apk, base));
        QSettings conf;
        conf.setValue("signing_keystore", key);
        QString error;
        QVERIFY(!ApkSignWorker::signExisting(base, error));
        QCOMPARE(contents(base), contents(apk));
        conf.setValue("signing_alias", "test");
        conf.setValue("signing_keystore_password", pass);
        conf.setValue("signing_alias_password", pass);
        conf.sync();
        QVERIFY2(ApkSignWorker::signExisting(base, error), qPrintable(error));
        Packages::Part part;
        QVERIFY2(Packages::inspect(base, part, error), qPrintable(error));
        QVERIFY2(!part.certificate.isEmpty(), qPrintable(part.details["verificationError"].toString()));
        QVERIFY(part.signer.contains("CN=APK Studio"));
        const auto merged = dir.filePath("merged.apk");
        cli({ "merge", merged, base, base }, 1);
        QVERIFY(!QFileInfo::exists(merged));

        // Build an asset-only configuration split with the original package and version.
        const auto decoded = dir.filePath("decoded");
        cli({ "decode", apk, decoded });
        const auto split = dir.filePath("split");
        QVERIFY(QDir().mkpath(split + "/assets"));
        QVERIFY(QFile::copy(decoded + "/apktool.yml", split + "/apktool.yml"));
        const auto manifest
            = QString("<manifest xmlns:android=\"http://schemas.android.com/apk/res/android\" "
                      "package=\"%1\" split=\"config.en\"><application android:hasCode=\"false\"/></manifest>")
                  .arg(part.package);
        QVERIFY(Packages::saveNew(split + "/AndroidManifest.xml", manifest.toUtf8(), error));
        QVERIFY(Packages::saveNew(split + "/assets/probe.txt", "merged", error));
        cli({ "build", split, "--sign" });
        const auto config = result["output"].toString();
        QVERIFY(QFileInfo(config).isFile());
        cli({ "merge", merged, base, config });
        QCOMPARE(contents(apk), original);
        QCOMPARE(QZipReader(merged).fileData("assets/probe.txt"), QByteArray("merged"));
        Packages::Part check;
        QVERIFY2(Packages::inspect(merged, check, error), qPrintable(error));
        QCOMPARE(check.package, part.package);
        QCOMPARE(check.version, part.version);
        QCOMPARE(check.certificate, part.certificate);
        QVERIFY(check.split.isEmpty());
    }
};

int main(int argc, char **argv)
{
    if (argc >= 3 && QByteArray(argv[1]) == "--test-cli") {
        QCoreApplication app(argc, argv);
        isolateSettings(app.arguments().at(2));
        return Packages::cli(app.arguments().mid(3));
    }
    QApplication app(argc, argv);
    WorkflowTests suite;
    return QTest::qExec(&suite, argc, argv);
}
#include "workflowtests.moc"
