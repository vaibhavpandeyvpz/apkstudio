#include "devicemanager.h"
#include "deviceselectiondialog.h"
#include "packages.h"
#include "processutils.h"
#include "versionresolveworker.h"
#include "mainwindow.h"
#include "splashwindow.h"
#include "tooldownloadworker.h"
#include <QLineEdit>
#include <QScopeGuard>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QtTest>

class DeviceTests : public QObject
{
    Q_OBJECT
    QTemporaryDir settings;
    const QString serial = "test-serial";
    const QString package = "org.example.app";
    const QString log = settings.filePath("actions.log");

    static void mode(const char *value) { qputenv("TEST_DEVICE_MODE", value); }
    static QPushButton *button(QWidget &widget, const QString &name)
    {
        for (auto b : widget.findChildren<QPushButton *>())
            if (b->text().startsWith(name)) return b;
        return nullptr;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(settings.isValid());
        QCoreApplication::setOrganizationName("StudioTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
        qputenv("TEST_DEVICE_LOG", log.toUtf8());
    }
    void init()
    {
        mode("");
        QFile::remove(log);
        QSettings().clear();
        QSettings().setValue("adb_exe", TEST_ADB);
        QVERIFY(QFileInfo(TEST_ADB).isExecutable());
        QCOMPARE(ProcessUtils::adbExe(), QString(TEST_ADB));
    }

    void versionDetection()
    {
        VersionResolveWorker worker;
        QSignalSpy versions(&worker, &VersionResolveWorker::versionResolved);
        QSignalSpy finished(&worker, &VersionResolveWorker::finished);
        worker.resolve();
        QCOMPARE(finished.size(), 1);
        QMap<QString, QString> found;
        for (const auto &entry : versions)
            found.insert(entry.first().toString(), entry.last().toString());
        QCOMPARE(found.value("adb"), "1.0.41");
        QCOMPARE(found.value("platform_tools"), "36.0.0");
        if (qEnvironmentVariableIsSet("APKSTUDIO_APKTOOL")) {
            QVERIFY(!found.value("java").isEmpty());
            QVERIFY(!found.value("apktool").isEmpty());
        }
        if (qEnvironmentVariableIsSet("APKSTUDIO_SIGNER")) QVERIFY(!found.value("uas").isEmpty());
    }

    void startupAfterFailedProbes()
    {
        // Existing paths with non-Java executables exercise failed version probes
        // without invoking a user's tools or prompting for installation.
        for (auto key : { "java_exe", "jadx_exe", "apktool_jar", "uas_jar" })
            QSettings().setValue(key, TEST_ADB);
        QSettings().setValue("file_associations_offered", true);
        SplashWindow splash;
        QScopedPointer<MainWindow> window;
        connect(&splash, &SplashWindow::ready, this, [&](MainWindow *ready) { window.reset(ready); });
        splash.show();
        QTRY_VERIFY_WITH_TIMEOUT(!window.isNull(), 15000);
        QVERIFY(window->isVisible());
        QVERIFY(!splash.isVisible());
    }

    void toolUpgradeGuards()
    {
        QVERIFY(ToolDownloadWorker::matchesVersion(ToolDownloadWorker::Adb, TEST_ADB, "36.0.0"));
        QVERIFY(!ToolDownloadWorker::matchesVersion(ToolDownloadWorker::Adb, TEST_ADB, "6.0.0"));
        for (const auto url :
            { "", "file:///tools/adb.zip", "http://example.invalid/adb.zip", "https://example.invalid/" }) {
            ToolDownloadWorker download(ToolDownloadWorker::Adb);
            QSignalSpy failed(&download, &ToolDownloadWorker::failed);
            QSignalSpy installed(&download, &ToolDownloadWorker::finished);
            download.setUpgrade({ "37.0.0", url, { } });
            download.download();
            QCOMPARE(failed.size(), 1);
            QVERIFY(installed.isEmpty());
            QCOMPARE(ProcessUtils::adbExe(), QString(TEST_ADB));
        }
    }

    void devicePicker()
    {
        DeviceSelectionDialog dialog;
        auto tree = dialog.findChild<QTreeWidget *>();
        auto install = button(dialog, "Install");
        QVERIFY(tree && install);
        QVERIFY(!install->isEnabled());
        QTRY_COMPARE(tree->topLevelItemCount(), 4);
        QCOMPARE(dialog.selectedDeviceSerial(), serial);
        QCOMPARE(tree->currentItem()->text(1), "Pixel 8");
        QCOMPARE(tree->currentItem()->text(2), "34");
        QCOMPARE(tree->currentItem()->text(3), "14");
        for (int i = 0; i < 3; ++i) {
            tree->setCurrentItem(tree->topLevelItem(i));
            QVERIFY(!install->isEnabled());
        }
        tree->setCurrentItem(tree->topLevelItem(3));
        QVERIFY(install->isEnabled());
        install->click();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
        QCOMPARE(QSettings().value("last_device").toString(), serial);
    }

    void unreadableDeviceList()
    {
        mode("bad-list");
        const auto result = DeviceListWorker::query(true).result();
        QVERIFY(result.devices.isEmpty());
        QVERIFY(result.error.contains("unreadable"));
    }

    void managerActionStates()
    {
        DeviceManager manager;
        auto tree = manager.findChild<QTreeWidget *>("Devices");
        auto apps = manager.findChild<QPushButton *>("InstalledApps");
        auto browse = manager.findChild<QPushButton *>("BrowseDevice");
        QVERIFY(tree && apps && browse);
        manager.show();
        QTRY_COMPARE(tree->topLevelItemCount(), 4);
        for (const auto &id : QStringList { "locked", "idle", "rescue", serial }) {
            const auto matches = tree->findItems(id, Qt::MatchExactly);
            QCOMPARE(matches.size(), 1);
            tree->setCurrentItem(matches.first());
            QCOMPARE(apps->isEnabled(), id == serial);
            QCOMPARE(browse->isEnabled(), id == serial || id == "rescue");
        }
        QSignalSpy requests(&manager, &DeviceManager::applicationsRequested);
        manager.setBusy(true);
        QVERIFY(!apps->isEnabled());
        apps->click();
        QCOMPARE(requests.size(), 0);
        manager.setBusy(false);
        apps->click();
        QCOMPARE(requests.size(), 1);
        QCOMPARE(requests.first().first().toString(), serial);
    }

    void deviceExplorer()
    {
        DeviceManager manager;
        manager.show();
        auto tree = manager.findChild<QTreeWidget *>("Devices");
        auto browse = manager.findChild<QPushButton *>("BrowseDevice");
        QVERIFY(tree && browse);
        QTRY_COMPARE(tree->topLevelItemCount(), 4);
        const auto online = tree->findItems(serial, Qt::MatchExactly);
        QCOMPARE(online.size(), 1);
        tree->setCurrentItem(online.first());
        browse->click();
        auto explorer = manager.findChild<QDialog *>("DeviceExplorer");
        QVERIFY(explorer);
        auto files = explorer->findChild<QTreeWidget *>("ExplorerTree");
        auto path = explorer->findChild<QLineEdit *>("RemotePath");
        QVERIFY(files && path);
        QTRY_COMPARE(files->topLevelItemCount(), 2);
        QCOMPARE(path->text(), "/sdcard");
        const auto folders = files->findItems("Music", Qt::MatchExactly);
        QCOMPARE(folders.size(), 1);
        auto music = folders.first();
        music->setExpanded(true);
        QTRY_COMPARE(music->childCount(), 1);
        auto track = music->child(0);
        QCOMPARE(track->text(0), "sample track.ogg");
        QAction *pull = nullptr;
        for (auto action : explorer->findChildren<QAction *>())
            if (action->text().startsWith("Pull files")) pull = action;
        QVERIFY(pull);
        files->setCurrentItem(music);
        QVERIFY(!pull->isEnabled());
        files->setCurrentItem(track);
        QVERIFY(pull->isEnabled());
        manager.setBusy(true);
        QVERIFY(!pull->isEnabled());
        manager.setBusy(false);
        path->setText("relative");
        emit path->returnPressed();
        QCOMPARE(files->topLevelItemCount(), 2);
        path->setText("/denied");
        emit path->returnPressed();
        const auto labels = explorer->findChildren<QLabel *>();
        QTRY_VERIFY(std::any_of(labels.cbegin(), labels.cend(),
            [](QLabel *label) { return label->text().contains("Permission denied"); }));
        QCOMPARE(files->topLevelItemCount(), 0);
        QVERIFY(!pull->isEnabled());
        explorer->reject();
    }

    void pullBrowser()
    {
        DeviceManager manager;
        manager.show();
        auto tree = manager.findChild<QTreeWidget *>("Devices");
        auto pull = button(manager, "Pull files");
        QVERIFY(tree && pull);
        QTRY_COMPARE(tree->topLevelItemCount(), 4);
        const auto online = tree->findItems(serial, Qt::MatchExactly);
        QCOMPARE(online.size(), 1);
        tree->setCurrentItem(online.first());
        QVERIFY(pull->isEnabled());
        bool inspected = false;
        QTimer::singleShot(0, &manager, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto cancel = qScopeGuard([dialog] { dialog->reject(); });
            auto list = dialog->findChild<QTreeWidget *>("DeviceFiles");
            auto path = dialog->findChild<QLineEdit *>("DevicePath");
            auto save = button(*dialog, "Save as");
            QVERIFY(list && path && save);
            QTRY_COMPARE(list->topLevelItemCount(), 2);
            QCOMPARE(list->topLevelItem(0)->text(0), "Music");
            list->setCurrentItem(list->topLevelItem(0));
            QVERIFY(!save->isEnabled());
            list->setCurrentItem(list->topLevelItem(1));
            QCOMPARE(path->text(), "/sdcard/Download/sample data.txt");
            QVERIFY(save->isEnabled());
            path->selectAll();
            QTest::keyClicks(path, "relative");
            QVERIFY(!save->isEnabled());
            inspected = true;
        });
        pull->click();
        QVERIFY(inspected);
        QVERIFY(!QFileInfo::exists(log));
    }

    void inventory()
    {
        QList<Packages::Installed> rows;
        QString error;
        QVERIFY2(Packages::inventory(serial, rows, error), qPrintable(error));
        QCOMPARE(rows.size(), 2);
        const auto &app = rows.first();
        QCOMPARE(app.package, package);
        QCOMPARE(app.user, "10");
        QCOMPARE(app.version, "42");
        QCOMPARE(app.installed, "2026-01-01");
        QCOMPARE(app.versionName, "1.2");
        QVERIFY(!app.disabled && !app.system);
        QVERIFY(rows.last().disabled && rows.last().system);
        mode("large");
        const auto details = Packages::appDetails(serial, app, error);
        QCOMPARE(details.details["paths"].toArray().size(), 2);
        QVERIFY(error.contains("96 MiB"));
        mode("legacy");
        rows.clear();
        QVERIFY(Packages::apps(serial, false, rows, error));
        QCOMPARE(rows.size(), 1);
        QVERIFY(rows.first().version.isEmpty());
        mode("invalid-user");
        QVERIFY(!Packages::inventory(serial, rows, error));
        QVERIFY(rows.isEmpty());
        mode("bad-apps");
        QVERIFY(!Packages::inventory(serial, rows, error));
        QVERIFY(error.contains("Permission denied"));
    }

    void deviceActions_data()
    {
        QTest::addColumn<QString>("operation");
        for (const char *op : { "enable", "disable", "stop", "launch", "uninstall" })
            QTest::newRow(op) << QString(op);
    }
    void deviceActions()
    {
        QFETCH(QString, operation);
        Packages::Installed app;
        app.package = package;
        app.user = "10";
        QString error;
        QVERIFY2(Packages::deviceAction(serial, app, operation, error), qPrintable(error));
        mode("denied");
        QVERIFY(!Packages::deviceAction(serial, app, operation, error));
        QVERIFY(error.contains("permission denied"));
    }

    void rejectedActionsNeverExecute()
    {
        Packages::Installed app;
        app.package = package;
        app.system = true;
        app.user = "10";
        QString error;
        QVERIFY(!Packages::deviceAction(serial, app, "uninstall", error));
        mode("wrong-launcher");
        QVERIFY(!Packages::deviceAction(serial, app, "launch", error));
        app.user = "0";
        QVERIFY(!Packages::deviceAction(serial, app, "disable", error));
        app.user = "10";
        app.package = "not a package";
        QVERIFY(!Packages::deviceAction(serial, app, "stop", error));
        QVERIFY(!QFileInfo::exists(log));
    }

    void splitInstallation()
    {
        Packages::Part base;
        base.path = "test folder/base.apk";
        base.package = package;
        base.version = "42";
        base.certificate = "one";
        auto split = base;
        split.split = "config.en";
        split.path = "test folder/config.en.apk";
        QString error;
        QVERIFY(Packages::install(serial, { base }, error));
        QVERIFY(Packages::install(serial, { base, split }, error));
        split.certificate = "two";
        QVERIFY(!Packages::install(serial, { base, split }, error));
        QFile commands(log);
        QVERIFY(commands.open(QIODevice::ReadOnly));
        QCOMPARE(commands.readAll(),
            QByteArray("install -r test folder/base.apk\ninstall-multiple -r test folder/base.apk test "
                       "folder/config.en.apk\n"));
        mode("denied");
        QVERIFY(!Packages::install(serial, { base }, error));
        QVERIFY(!error.isEmpty());
    }

    void pullIsAtomic()
    {
        const auto apk = QFINDTESTDATA("fixtures/hello/hello.apk");
        QVERIFY(!apk.isEmpty());
        qputenv("TEST_DEVICE_APK", apk.toUtf8());
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto target = dir.filePath("pulled files");
        QString error;
        auto pull
            = [&] { return Packages::pull(serial, package, target, [](int, const QString &) { }, error, "10"); };
        for (auto scenario : { "duplicate", "incomplete" }) {
            mode(scenario);
            QVERIFY(!pull());
            QVERIFY(!error.isEmpty());
            QVERIFY(QDir(dir.path()).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot));
        }
        mode("");
        QVERIFY2(pull(), qPrintable(error));
        QVERIFY(!pull());
        for (const auto name : { "base.apk", "config.en.apk" })
            QCOMPARE(QFileInfo(QDir(target).filePath(name)).size(), QFileInfo(apk).size());
    }
};

QTEST_MAIN(DeviceTests)
#include "devicetests.moc"
