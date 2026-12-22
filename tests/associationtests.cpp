#include "fileassociations.h"
#include "apkdecompiledialog.h"
#include "mainwindow.h"
#include "settingsdialog.h"
#include "sourcecodeedit.h"
#include "studio.h"
#include <QFileOpenEvent>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>

class AssociationTests : public QObject
{
    Q_OBJECT
    QTemporaryDir temp;

    static QString source(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)
            || file.write(".class public LExample;\n.super Ljava/lang/Object;\n") < 0)
            return { };
        return path;
    }
private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        QCoreApplication::setOrganizationName("StudioAssociationTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
        Studio::initialize();
    }
    void init() { QSettings().clear(); }

    void promptOnce_data()
    {
        QTest::addColumn<bool>("closeWindow");
        QTest::newRow("not-now") << false;
        QTest::newRow("close") << true;
    }
    void promptOnce()
    {
        QFETCH(bool, closeWindow);
        int shown = 0;
        QTimer watcher;
        connect(&watcher, &QTimer::timeout, this, [&] {
            auto dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dlg) return;
            ++shown;
            auto skip = dlg->findChild<QPushButton *>("SkipAssociations");
            if (skip && !closeWindow)
                skip->click();
            else
                dlg->close();
            QVERIFY(skip);
            QVERIFY(dlg->findChild<QPushButton *>("ChooseDefaults"));
        });
        watcher.start(10);
        FileAssociations::offer(nullptr);
        FileAssociations::offer(nullptr);
        QCOMPARE(shown, 1);
        SettingsDialog settings;
        settings.show();
        auto nav = settings.findChild<QListWidget *>("SettingsNav");
        QVERIFY(nav);
        auto search = settings.findChild<QLineEdit *>();
        QVERIFY(search);
        search->setText(".aab");
        QCOMPARE(nav->currentItem()->text(), "File associations");
        QVERIFY(settings.findChild<QPushButton *>("ChooseDefaults")->isVisible());
    }

    void desktopEvents()
    {
        QSettings().setValue("file_associations_offered", true);
        auto first = source(temp.filePath("First file.SMALI"));
        auto second = source(temp.filePath("Second.smali"));
        auto third = source(temp.filePath("Third.smali"));
        auto other = source(temp.filePath("Ignored.txt"));
        QVERIFY(!first.isEmpty() && !second.isEmpty() && !third.isEmpty() && !other.isEmpty());
        FileOpenHandler files({ first, first, other, temp.filePath("missing.apk") });
        QFileOpenEvent early(second);
        QVERIFY(QApplication::sendEvent(qApp, &early));
        MainWindow w({ });
        w.show();
        files.attach(&w);
        QTRY_VERIFY(qobject_cast<SourceCodeEdit *>(w.findTabWidget(first)));
        QTRY_VERIFY(w.findTabWidget(second));
        QVERIFY(!w.findTabWidget(other));
        QDialog blocker(&w);
        blocker.setModal(true);
        blocker.show();
        QFileOpenEvent live(QUrl::fromLocalFile(third));
        QVERIFY(QApplication::sendEvent(qApp, &live));
        QTest::qWait(160);
        QVERIFY(!w.findTabWidget(third));
        blocker.reject();
        QTRY_VERIFY(w.findTabWidget(third));
        for (const auto &type : FileAssociations::types())
            QCOMPARE(FileAssociations::isPackage("example." + type.suffix.toUpper()), type.suffix != "smali");
        QVERIFY(!FileAssociations::isPackage("example.apk.zip"));
    }

    void apkLaunch()
    {
        const auto apk = qEnvironmentVariable("APKSTUDIO_TEST_APK");
        if (apk.isEmpty()) QSKIP("Set APKSTUDIO_TEST_APK for the APK launch test.");
        QSettings().setValue("file_associations_offered", true);
        FileOpenHandler files({ apk });
        MainWindow w({ });
        w.show();
        QString opened;
        QTimer watcher;
        connect(&watcher, &QTimer::timeout, this, [&] {
            if (auto dialog = qobject_cast<ApkDecompileDialog *>(QApplication::activeModalWidget())) {
                opened = dialog->apk();
                dialog->reject();
            }
        });
        watcher.start(10);
        connect(&w, &MainWindow::startupFinished, &files, [&] { files.attach(&w); });
        QTRY_COMPARE(QFileInfo(opened).absoluteFilePath(), QFileInfo(apk).absoluteFilePath());
    }

    void bundle()
    {
        QSettings().setValue("file_associations_offered", true);
        auto bundle = temp.filePath("Sample.AAB");
        QZipWriter zip(bundle);
        zip.addFile("BundleConfig.pb", QByteArray());
        const auto apk = qEnvironmentVariable("APKSTUDIO_TEST_APK");
        if (!apk.isEmpty()) {
            QZipReader source(apk);
            const auto dex = source.fileData("classes.dex");
            QVERIFY(!dex.isEmpty());
            zip.addFile("base/dex/classes.dex", dex);
        }
        zip.close();
        QCOMPARE(zip.status(), QZipWriter::NoError);
        FileOpenHandler files({ bundle });
        MainWindow w({ });
        w.show();
        files.attach(&w);
        QTRY_VERIFY(w.findChild<QTabWidget *>("InspectorTabs"));
        auto tabs = w.findChild<QTabWidget *>("InspectorTabs");
        QCOMPARE(tabs->tabText(tabs->currentIndex()), "Contents");
        auto tree = tabs->currentWidget()->findChild<QTreeWidget *>();
        QVERIFY(tree);
        QTRY_VERIFY(tree->topLevelItemCount() > 0);
        if (!apk.isEmpty()) {
            const auto items = tree->findItems("classes.dex", Qt::MatchRecursive | Qt::MatchExactly);
            QCOMPARE(items.size(), 1);
            emit tree->itemActivated(items.first(), 0);
            QCOMPARE(tabs->tabText(tabs->currentIndex()), "DEX");
            QCOMPARE(tabs->currentWidget()->findChild<QComboBox *>()->currentText(), "base/dex/classes.dex");
        }
        for (int i = 0; i < tabs->count(); ++i)
            if (tabs->isTabVisible(i))
                QVERIFY(QStringList({ "Contents", "DEX", "Strings" }).contains(tabs->tabText(i)));
    }

#ifdef Q_OS_WIN
    void windowsChoices()
    {
        // Never register the test binary or change actual Windows defaults.
        QSettings software(temp.filePath("software.ini"), QSettings::IniFormat);
        software.setValue("Classes/.apk/Default", "Existing");
        const auto path = QString("C:/My Apps/ApkStudio.exe");
        QVERIFY(FileAssociations::registerWindows(software, path));
        QCOMPARE(
            software.value("RegisteredApplications/APK Studio").toString(), "Software\\APKStudio\\Capabilities");
        QCOMPARE(software.value("Classes/.apk/Default").toString(), "Existing");
        for (const auto &type : FileAssociations::types()) {
            const auto id = "APKStudio." + type.suffix;
            QCOMPARE(software.value("APKStudio/Capabilities/FileAssociations/." + type.suffix).toString(), id);
            QVERIFY(software.contains("Classes/." + type.suffix + "/OpenWithProgids/" + id));
            QCOMPARE(software.value("Classes/" + id + "/shell/open/command/Default").toString(),
                "\"C:\\My Apps\\ApkStudio.exe\" \"%1\"");
        }
    }
#elif defined(Q_OS_LINUX)
    void desktopEntry()
    {
        QVERIFY(FileAssociations::installDesktopFiles(temp.path(), "/My Apps/100% AppImage").isEmpty());
        QFile desktop(temp.filePath("applications/apkstudio.desktop"));
        QFile xml(temp.filePath("mime/packages/apkstudio.xml"));
        QVERIFY(desktop.open(QIODevice::ReadOnly));
        QVERIFY(xml.open(QIODevice::ReadOnly));
        const auto entry = desktop.readAll();
        const auto types = xml.readAll();
        QVERIFY(entry.contains("Exec=\"/My Apps/100%% AppImage\" %F"));
        for (const auto &type : FileAssociations::types()) {
            QVERIFY(entry.contains(type.mime.toUtf8() + ';'));
            QVERIFY(types.contains("*." + type.suffix.toUtf8() + '"'));
        }
        QVERIFY(!FileAssociations::installDesktopFiles(temp.path(), "/bad\nname").isEmpty());
    }
#endif
};

QTEST_MAIN(AssociationTests)
#include "associationtests.moc"
