#include "applicationproject.h"
#include "mainwindow.h"
#include "studio.h"
#include <QAction>
#include <QDialog>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QTemporaryDir>
#include <QTest>
#include <QStandardPaths>

using namespace Application;

namespace {
bool write(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    return QDir().mkpath(QFileInfo(path).absolutePath()) && f.open(QFile::WriteOnly) && f.write(bytes) == bytes.size();
}
QByteArray bytes(const QString &path)
{
    QFile f(path);
    return f.open(QFile::ReadOnly) ? f.readAll() : QByteArray();
}
}

class ApplicationTests : public QObject
{
    Q_OBJECT
    QTemporaryDir temp;
    QString root, error;
    Project project;

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(temp.isValid());
        QCoreApplication::setOrganizationName("ApkStudioTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
        Studio::initialize();
    }

    void init()
    {
        root = temp.filePath(QString::fromLatin1(QTest::currentTestFunction()));
        QVERIFY(write(root + "/apktool.yml", "version: 3.0.3\nversionInfo:\n  versionCode: 7\n  versionName: 'Original' # preserve\n"));
        QVERIFY(write(root + "/AndroidManifest.xml",
            "<manifest xmlns:a=\"http://schemas.android.com/apk/res/android\" package=\"example.app\">\r\n"
            "<application a:label=\"@string/title\" a:networkSecurityConfig=\"@xml/policy\">\r\n"
            "<activity a:name=\"example.app.Main\"/></application></manifest>"));
        QVERIFY(write(root + "/res/values/text.xml", "<resources>\r\n<!-- keep -->\r\n<string name=\"title\">ABC</string>\r\n"
            "<string name=\"styled\"><b>Rich</b></string>\r\n<integer name=\"max\">7</integer></resources>"));
        QVERIFY(write(root + "/res/values-es/name.xml", "<resources><string name=\"title\">Hola</string></resources>"));
        QVERIFY(write(root + "/res/xml/policy.xml", "<network-security-config><domain-config cleartextTrafficPermitted=\"false\">"
            "<domain>example.org</domain><pin-set expiration=\"2001-01-01\"/></domain-config></network-security-config>"));
        QVERIFY2(load(root, project, error), qPrintable(error));
    }

    void damagedTextIsNeverRewritten()
    {
        const auto strings = root + "/res/values/text.xml";
        const auto invalid = bytes(strings).replace("ABC", QByteArray(1, char(0xff)));
        QVERIFY(write(strings, invalid));
        QVERIFY(load(root, project, error));
        QVERIFY(!project.warnings.isEmpty());
        QVERIFY(!project.originals.contains("res/values/text.xml"));
        const auto manifest = root + "/AndroidManifest.xml";
        QVERIFY(write(manifest, bytes(manifest).replace("Main", QByteArray(1, char(0xff)))));
        QVERIFY(!load(root, project, error));
        QVERIFY(error.contains("UTF-8"));
        QCOMPARE(bytes(strings), invalid);
    }

    void resourcesAndRestore()
    {
        QCOMPARE(project.label(), "ABC");
        QCOMPARE(project.settings["versionName"], "Original");
        QCOMPARE(project.policies.last().scope, "example.org");
        QVERIFY(project.policies.last().detail.contains("expired"));
        Edits edits;
        edits.label = "A & B's";
        edits.settings["versionName"] = "Don't";
        edits.settings["versionCode"] = "8";
        Plan changes;
        QVERIFY2(plan(project, edits, changes, error), qPrintable(error));
        QCOMPARE(changes.changes.size(), 2);
        QVERIFY(changes.changes.value("res/values/text.xml").after.contains("<!-- keep -->\r\n<string name=\"title\">A &amp; B\\'s</string>"));
        QVERIFY(changes.changes.value("apktool.yml").after.contains("'Don''t' # preserve"));
        edits.translations = true;
        QVERIFY2(plan(project, edits, changes, error), qPrintable(error));
        QCOMPARE(changes.changes.size(), 3);
        QVERIFY2(apply({changes}, error), qPrintable(error));
        Plan undo;
        QVERIFY2(restorePlan(root, undo, error), qPrintable(error));
        QVERIFY2(apply({undo}, error), qPrintable(error));
        for (auto it = project.originals.cbegin(); it != project.originals.cend(); ++it)
            QCOMPARE(bytes(root + '/' + it.key()), it.value());
        QVERIFY(!hasBackup(root));
    }

    void protectExternalEdits()
    {
        Edits edits;
        edits.values[project.valueIndex("@string/styled")] = "Test";
        Plan changes;
        QVERIFY(!plan(project, edits, changes, error));
        edits.values.clear();
        edits.label = "New";
        QVERIFY(plan(project, edits, changes, error));
        const auto file = root + "/res/values/text.xml";
        QVERIFY(write(file, "local edit"));
        QVERIFY(!apply({changes}, error));
        QVERIFY(write(file, project.originals["res/values/text.xml"]));
        QVERIFY(apply({changes}, error));
        QVERIFY(write(file, "newer edit"));
        QVERIFY(!restorePlan(root, changes, error));
        QCOMPARE(bytes(file), "newer edit");
        QVERIFY(!safePath(project.root, "res/../other"));
        QVERIFY(!safePath(project.root, "smali_classes2/../../Test.smali"));
    }

    void multidex()
    {
        const auto path = root + "/smali_classes2/example/app/Main.smali";
        const auto source = ".class public Lexample/app/Main;\n.super Lexample/app2/Other;\n";
        QVERIFY(write(path, source));
        QVERIFY(write(root + "/smali/client/Test.smali", ".class Lclient/Test;\n.super Lexample/app/Main;\n"));
        Edits edits;
        edits.package = "org.sample.newid";
        Plan changes;
        QVERIFY2(plan(project, edits, changes, error), qPrintable(error));
        QVERIFY(changes.changes["AndroidManifest.xml"].after.contains("org.sample.newid.Main"));
        QVERIFY(changes.changes["smali/client/Test.smali"].after.contains("Lorg/sample/newid/Main;"));
        auto target = "smali_classes2/org/sample/newid/Main.smali";
        QVERIFY(changes.changes[target].after.contains("Lexample/app2/Other;"));
        QVERIFY(apply({changes}, error));
        QVERIFY(!QFileInfo::exists(path));
        QVERIFY(restorePlan(root, changes, error));
        QVERIFY(apply({changes}, error));
        QCOMPARE(bytes(path), source);
        QVERIFY(write(root + "/" + target, "collision"));
        QVERIFY(!plan(project, edits, changes, error));
    }

    void translationAndValidation()
    {
        Edits edits;
        Plan changes;
        edits.settings["versionCode"] = "0";
        QVERIFY(!plan(project, edits, changes, error));
        edits.settings.clear();
        const auto file = root + "/res/values-es/other.xml";
        QVERIFY(write(file, "<resources><string name=\"other\">Otro</string></resources>"));
        QVERIFY(write(root + "/res/values-es/name.xml", "<resources/>"));
        QVERIFY(load(root, project, error));
        edits.translationsToAdd["es"]["title"] = "A & B";
        QVERIFY2(plan(project, edits, changes, error), qPrintable(error));
        QVERIFY(changes.changes.value("res/values-es/other.xml").after.contains("A &amp; B"));
        edits.translationsToAdd["es"]["other"] = "duplicate";
        QVERIFY(!plan(project, edits, changes, error));
    }

    void launcherOverrides()
    {
        const auto path = root + "/AndroidManifest.xml";
        auto xml = bytes(path);
        xml.replace("<activity a:name=\"example.app.Main\"/>",
            "<activity a:name=\".Main\" a:label=\"Home\"><intent-filter>"
            "<action a:name=\"android.intent.action.MAIN\"/><category a:name=\"android.intent.category.LAUNCHER\"/>"
            "</intent-filter></activity><activity a:name=\".Next\" a:exported=\"true\"/>");
        QVERIFY(write(path, xml));
        QVERIFY(load(root, project, error));
        Edits edits;
        Plan changes;
        edits.label = "New";
        QVERIFY(plan(project, edits, changes, error));
        QVERIFY(!changes.changes.contains("AndroidManifest.xml"));
        edits.syncLauncher = true;
        QVERIFY(plan(project, edits, changes, error));
        QVERIFY(changes.changes.value("AndroidManifest.xml").after.contains("a:name=\".Main\" a:label=\"@string/title\""));
        edits.launcher = project.manifest.size() - 1;
        edits.permissions.append("android.permission.VIBRATE");
        QVERIFY2(plan(project, edits, changes, error), qPrintable(error));
        const auto result = changes.changes.value("AndroidManifest.xml").after;
        QVERIFY(result.contains("android.permission.VIBRATE"));
        QCOMPARE(result.count("android.intent.category.LAUNCHER"), 1);
        QVERIFY(result.indexOf("android.intent.category.LAUNCHER") > result.indexOf(".Next"));
    }

    void batchChecksEveryProject()
    {
        const auto second = temp.filePath("second");
        for (auto it = project.originals.cbegin(); it != project.originals.cend(); ++it)
            QVERIFY(write(second + "/" + it.key(), it.value()));
        Project other;
        QVERIFY(load(second, other, error));
        Edits edits;
        edits.label = "Batch";
        Plan firstPlan, secondPlan;
        QVERIFY(plan(project, edits, firstPlan, error));
        QVERIFY(plan(other, edits, secondPlan, error));
        const QString file = "res/values/text.xml";
        QVERIFY(write(second + "/" + file, "changed"));
        QVERIFY(!apply({firstPlan, secondPlan}, error));
        QCOMPARE(bytes(root + "/" + file), project.originals.value(file));
        QVERIFY(!hasBackup(root));
        QVERIFY(write(second + "/" + file, other.originals.value(file)));
        QVERIFY2(apply({firstPlan, secondPlan}, error), qPrintable(error));
        QVERIFY(bytes(second + "/" + file).contains("Batch"));
        QVERIFY(bytes(root + "/" + file).contains("Batch"));
        QVERIFY(restorePlan(root, firstPlan, error));
        QVERIFY(restorePlan(second, secondPlan, error));
        QVERIFY(apply({firstPlan, secondPlan}, error));
    }

    void workspaceApplyAndRestore()
    {
        MainWindow window({});
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, root)));
        QAction *action = nullptr;
        for (auto candidate : window.findChildren<QAction *>())
            if (candidate->shortcut() == QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_P)) action = candidate;
        QVERIFY(action && action->isEnabled());
        for (bool undo : {false, true}) {
            bool started = false, reviewed = false;
            QTimer timer;
            QElapsedTimer timeout;
            timeout.start();
            connect(&timer, &QTimer::timeout, &window, [&] {
                auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog) return;
                if (timeout.elapsed() > 8000) { dialog->reject(); return; }
                if (dialog->objectName() == "ApplicationReview") {
                    reviewed = true;
                    dialog->accept();
                } else if (!started && dialog->objectName() == "ApplicationProperties") {
                    started = true;
                    if (!undo) dialog->findChild<QLineEdit *>("ApplicationName")->setText("New title");
                    for (auto button : dialog->findChildren<QPushButton *>()) {
                        if (button->text() != (undo ? "Restore last change…" : "Apply…")) continue;
                        QTimer::singleShot(0, button, &QPushButton::click);
                        break;
                    }
                }
            });
            timer.start(20);
            action->trigger();
            QVERIFY(started && reviewed);
            QCOMPARE(hasBackup(root), !undo);
            QVERIFY(load(root, project, error));
            QCOMPARE(project.label(), undo ? "ABC" : "New title");
        }
    }

    void artwork()
    {
        Edits edits;
        edits.icon.source = QImage(180, 120, QImage::Format_ARGB32);
        edits.icon.source.fill(Qt::green);
        edits.icon.adaptive = edits.icon.round = edits.icon.monochrome = true;
        Plan changes;
        QVERIFY2(plan(project, edits, changes, error), qPrintable(error));
        const auto icon = changes.changes.value("res/drawable-ldpi/studio_launcher.png");
        QCOMPARE(QImage::fromData(icon.after).size(), QSize(36, 36));
        QVERIFY(changes.changes.value("res/drawable-anydpi-v33/studio_launcher.xml").after.contains("monochrome"));
        QVERIFY(changes.changes.value("AndroidManifest.xml").after.contains("a:roundIcon="));
        QVERIFY(apply({changes}, error));
        QVERIFY(restorePlan(root, changes, error));
        QVERIFY(apply({changes}, error));
        QVERIFY(!QFileInfo::exists(root + "/res/drawable-ldpi/studio_launcher.png"));
    }
};
QTEST_MAIN(ApplicationTests)
#include "applicationtests.moc"
