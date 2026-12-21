#include <QAction>
#include <QFile>
#include <QInputDialog>
#include <QComboBox>
#include <QDateTime>
#include <QCompleter>
#include "builddialog.h"
#include "frameworkdialog.h"
#include "binarysettingswidget.h"
#include "toolupdates.h"
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include "apkdecompiledialog.h"
#include "smalinavigationdialog.h"
#include "findinfilesdialog.h"
#include "hexedit.h"
#include "mainwindow.h"
#include "studio.h"
#include "sourcecodeedit.h"

class EditorTests : public QObject
{
    Q_OBJECT
    QTemporaryDir temp;

    static void writeFile(const QString &path, const QByteArray &bytes)
    {
        QFile file(path);
        QVERIFY(file.open(QFile::WriteOnly));
        QCOMPARE(file.write(bytes), bytes.size());
    }

    static void answer(QMessageBox::StandardButton button)
    {
        QTimer::singleShot(0, qApp, [button] {
            auto box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(box);
            QVERIFY(box->button(button));
            box->button(button)->click();
        });
    }

private slots:
    void initTestCase()
    {
        QVERIFY(temp.isValid());
        QCoreApplication::setOrganizationName("ApkStudioTests");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
        QVERIFY(QSettings().fileName().startsWith(temp.path()));
        Studio::initialize();
    }

    void init()
    {
        QSettings().clear();
    }

    void nativeSmaliAnalysis()
    {
        const auto path = temp.filePath("Code.smali");
        const QString code = ".class public LCode;\n.field public arr:[I\n"
            ".method public run()V\n.locals 1\n"
            "const-string v0, \"goto :not_code\"\n"
            "goto :done\n:done\nreturn-void\n.end method\n";
        writeFile(path, code.toUtf8());
        const auto valid = Smali::analyze(path, code);
        QVERIFY(valid.diagnostics.isEmpty());
        QVERIFY(valid.completions.contains("LCode;->run()V"));
        QVERIFY(valid.completions.contains("arr:[I"));
        QVERIFY(valid.completions.contains(":done"));
        QVERIFY(Smali::completionPrefix("    # comment").isEmpty());
        QVERIFY(Smali::completionPrefix("const-string v0, \"key").isEmpty());
        QCOMPARE(Smali::completionPrefix("    invoke-vir"), "invoke-vir");
        SourceCodeEdit editor;
        QVERIFY(editor.open(path));
        editor.appendPlainText(".method public run()V\n.locals 1\n.registers 2\ngoto :unknown\n");
        const auto errors = editor.diagnostics();
        QCOMPARE(errors.size(), 4);
        QCOMPARE(errors.first().location.lineNumber, 11);
        QCOMPARE(errors.last().message, "Unknown branch label");
        QVERIFY(editor.extraSelections().size() >= errors.size());
        editor.setPlainText(code);
        QVERIFY(editor.diagnostics().isEmpty());
        editor.show();
        QTest::keyClick(&editor, Qt::Key_End, Qt::ControlModifier);
        QTest::keyClicks(&editor, "    invoke-virt");
        auto completer = editor.findChild<QCompleter *>();
        QVERIFY(completer);
        QCOMPARE(completer->currentCompletion(), "invoke-virtual");
        QTest::keyClick(completer->popup(), Qt::Key_Return);
        QVERIFY(editor.toPlainText().endsWith("    invoke-virtual"));
    }

    void callHierarchyTracksOverloadsAndCycles()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
        const QString path = project.filePath("Caller.smali");
        writeFile(path, ".class LCaller;\n");
        const QString source = ".class LCaller;\n.method run()V\n"
            "    invoke-static {}, LCaller;->run()V\n"
            "    invoke-static {v0}, LCaller;->run(I)V # LCaller;->other()V\n"
            "    # invoke-static {}, LCaller;->missing()V\n.end method\n"
            ".method run(I)V\n    return-void\n.end method";
        QCOMPARE(Smali::methodAt(source, 3, 2), "LCaller;->run()V");
        QCOMPARE(Smali::methodAt(source, 4, 35), "LCaller;->run(I)V");
        const auto graph = Smali::callGraph(project.path(), {{path, source}}).result();
        QCOMPARE(graph.sites.size(), 2);
        QCOMPARE(graph.incoming.count("LCaller;->run(I)V"), 1);
        QCOMPARE(graph.outgoing.count("LCaller;->run()V"), 2);
        CallHierarchyDialog dialog(project.path(), {{path, source}}, "LCaller;->run()V", nullptr);
        auto tree = dialog.findChild<QTreeWidget *>();
        QTRY_COMPARE_WITH_TIMEOUT(tree->topLevelItemCount(), 2, 3000);
        auto outgoing = tree->topLevelItem(1);
        QCOMPARE(outgoing->childCount(), 2);
        QVERIFY(outgoing->child(0)->text(0).contains("recursive"));
        tree->setCurrentItem(outgoing->child(1));
        QCOMPARE(dialog.selectedMatch().lineNumber, 4);
    }

    void buildPresetsAndSettings()
    {
        const auto folder = temp.filePath("project");
        BuildDialog dialog(folder, 3);
        auto preset = dialog.findChild<QComboBox *>();
        preset->setCurrentIndex(1);
        auto boxes = dialog.findChildren<QCheckBox *>();
        boxes.at(1)->setChecked(true);
        boxes.at(2)->setChecked(true);
        dialog.findChild<QLineEdit *>()->setText("--jobs 3 --no-crunch -o \"my app.apk\"");
        QCOMPARE(dialog.arguments(), QStringList({"--jobs", "3", "--no-crunch", "-o", "my app.apk", "-f", "--debuggable"}));
        QTimer::singleShot(0, &dialog, [] {
            auto input = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
            QVERIFY(input);
            input->setTextValue("Local build");
            input->accept();
        });
        for (auto button : dialog.findChildren<QPushButton *>()) {
            if (button->text() == "Save as...") {
                button->click();
            }
        }
        QCOMPARE(preset->currentText(), "Local build");
        emit dialog.findChild<QDialogButtonBox *>()->accepted();
        BuildDialog reopened(folder, 2);
        QVERIFY(reopened.arguments().contains("--debug"));
        QVERIFY(!reopened.arguments().contains("--debuggable"));
        auto selected = reopened.findChild<QComboBox *>();
        QCOMPARE(selected->currentText(), "Local build");
        for (auto button : reopened.findChildren<QPushButton *>()) {
            if (button->text() == "Delete") {
                answer(QMessageBox::Yes);
                button->click();
            }
        }
        QCOMPARE(selected->count(), 2);
        QVERIFY(QSettings().value("build_presets").toMap().isEmpty());
        QVERIFY(QSettings().value("project_build_presets").toMap().isEmpty());
        BuildDialog other(temp.filePath("other"), 3);
        QVERIFY(other.arguments().isEmpty());
        BinarySettingsWidget settings;
        for (auto box : settings.findChildren<QCheckBox *>()) {
            box->setChecked(false);
        }
        settings.save();
        QVERIFY(!QSettings().value("check_tool_updates", true).toBool());
        QVERIFY(reopened.arguments().contains("--use-aapt1"));
        QVERIFY(other.arguments().isEmpty());
    }

    void frameworkCommands()
    {
        QCOMPARE(FrameworkDialog::arguments(3, false, true, {}), QStringList({"list-frameworks", "--all"}));
        QCOMPARE(FrameworkDialog::arguments(3, true, false, {}), QStringList({"clean-frameworks"}));
        QCOMPARE(FrameworkDialog::arguments(3, true, false, "my tag"),
                 QStringList({"clean-frameworks", "--frame-tag", "my tag"}));
        QCOMPARE(FrameworkDialog::arguments(2, false, false, {}), QStringList({"list-frameworks"}));
        QCOMPARE(FrameworkDialog::arguments(2, true, false, {}), QStringList({"empty-framework-dir", "--force"}));
        QVERIFY(FrameworkDialog::arguments(0, true, true, {}).isEmpty());
    }

    void cacheRequiresFreshListingAndConfirmation()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
#ifdef Q_OS_WIN
        const auto java = dir.filePath("java.cmd");
        writeFile(java, "@echo 1.apk\r\n");
#else
        const auto java = dir.filePath("java");
        writeFile(java, "#!/bin/sh\necho 1.apk\n");
        QVERIFY(QFile::setPermissions(java, QFile::ReadOwner | QFile::ExeOwner));
#endif
        const auto jar = dir.filePath("tool.jar");
        writeFile(jar, "");
        QSettings().setValue("java_exe", java);
        QSettings().setValue("apktool_jar", jar);
        QList<QStringList> commands;
        QObject observer;
        connect(ProcessOutput::instance(), &ProcessOutput::commandStarting, &observer,
                [&](const QString &, const QStringList &args) { commands << args; });
        FrameworkDialog dialog(3);
        QPushButton *clear = nullptr;
        QPushButton *refresh = nullptr;
        for (auto button : dialog.findChildren<QPushButton *>()) {
            if (button->text() == "Clear cache...") {
                clear = button;
            } else if (button->text() == "Refresh") {
                refresh = button;
            }
        }
        QVERIFY(refresh && clear);
        QTRY_VERIFY(clear->isEnabled());
        QCOMPARE(commands.size(), 1);
        dialog.findChild<QComboBox *>()->setCurrentIndex(1);
        QVERIFY(!clear->isEnabled());
        QVERIFY(!refresh->isEnabled());
        dialog.findChild<QLineEdit *>()->setText("sample");
        refresh->click();
        QTRY_VERIFY(clear->isEnabled());
        QCOMPARE(commands.size(), 2);
        answer(QMessageBox::Cancel);
        clear->click();
        QCOMPARE(commands.size(), 2);
        answer(QMessageBox::Yes);
        clear->click();
        QTRY_VERIFY(clear->isEnabled());
        QCOMPARE(commands.size(), 4);
        QCOMPARE(commands.at(2).mid(3), QStringList({"clean-frameworks", "--frame-tag", "sample"}));
        QCOMPARE(commands.at(3), commands.at(1));
    }

    void automaticUpdatePreference()
    {
        QWidget window;
        ToolUpdates updates(&window);
        QSettings settings;
        settings.setValue("check_tool_updates", false);
        updates.check({{"apktool", "3.0.0"}}, false);
        QVERIFY(!settings.contains("last_tool_check"));
        settings.setValue("check_tool_updates", true);
        const auto last = QDateTime::currentSecsSinceEpoch() - 3600;
        settings.setValue("last_tool_check", last);
        updates.check({{"apktool", "3.0.0"}}, false);
        QCOMPARE(settings.value("last_tool_check").toLongLong(), last);
    }

    void toolVersionFeeds()
    {
        using Tool = ToolDownloadWorker;
        QCOMPARE(ToolUpdates::parseRelease(Tool::Apktool, R"({"tag_name":"v3.0.2"})", 0), QVersionNumber(3, 0, 2));
        QVERIFY(ToolUpdates::parseRelease(Tool::Jadx, R"({"tag_name":"1.0","prerelease":true})", 0).isNull());
        QVERIFY(ToolUpdates::parseRelease(Tool::UberApkSigner, "invalid", 0).isNull());
        QVERIFY(ToolUpdates::version("1.10.0") > ToolUpdates::version("1.9.2"));
        QCOMPARE(ToolUpdates::parseRelease(Tool::Java, "microsoft-jdk-21.0.5-linux microsoft-jdk-17.0.7-linux", 17),
                 QVersionNumber(17, 0, 7));
        const QByteArray xml = R"(<sdk><remotePackage path="platform-tools"><revision><major>38</major></revision>
            <channelRef ref="channel-2"/></remotePackage><remotePackage path="platform-tools">
            <revision><major>37</major><minor>0</minor><micro>2</micro></revision>
            <channelRef ref="channel-0"/></remotePackage></sdk>)";
        QCOMPARE(ToolUpdates::parseRelease(Tool::Adb, xml, 0), QVersionNumber(37, 0, 2));
    }

    void decompileOptions()
    {
        ApkDecompileDialog dialog(temp.filePath("app.apk"));
        const auto defaults = dialog.options();
        QVERIFY(defaults.smali && defaults.resources);
        QVERIFY(!defaults.java && !defaults.snapshot);
        auto boxes = dialog.findChildren<QCheckBox *>();
        auto fields = dialog.findChildren<QLineEdit *>();
        auto java = boxes.at(2);
        auto jadx = fields.last();
        QVERIFY(!jadx->isEnabled());
        java->setChecked(true);
        QVERIFY(jadx->isEnabled());
        boxes.at(3)->setChecked(true);
        boxes.at(4)->setChecked(true);
        jadx->setText("--deobf --class \"a b\"");
        QCOMPARE(dialog.options().jadxArguments, QStringList({"--deobf", "--class", "a b", "--show-bad-code"}));
        java->setChecked(false);
        QVERIFY(dialog.options().jadxArguments.isEmpty());
        boxes.last()->setChecked(true);
        QVERIFY(dialog.options().snapshot);
        fields.at(1)->setText(temp.path());
        QVERIFY(!dialog.options().snapshot);
        QVERIFY(!boxes.last()->isEnabled());
    }

    void smaliDescriptors()
    {
        const QString code = ".class public Ldemo/Outer$Inner;\n"
                             "  .field private static counter:I = 0x1\n"
                             ".method public constructor <init>([Ldemo/B;I)V\n"
                             "invoke-direct {v0}, Ldemo/Outer$Inner;-><init>([Ldemo/B;I)V\n"
                             "sget v0, Ldemo/Outer$Inner;->counter:I # Ldemo/B;\n"
                             "const-string v1, \"\\\"Ldemo/B;\"";
        const QString owner = "Ldemo/Outer$Inner;";
        const auto symbols = Smali::symbols("example.smali", code);
        QCOMPARE(symbols.size(), 3);
        QCOMPARE(Smali::symbolAt(code, 1, 16), owner);
        QCOMPARE(Smali::symbolAt(code, 2, 26), owner + "->counter:I");
        QCOMPARE(Smali::symbolAt(code, 3, 29), owner + "-><init>([Ldemo/B;I)V");
        QCOMPARE(Smali::symbolAt(code, 4, 24), owner);
        QCOMPARE(Smali::symbolAt(code, 4, 41), owner + "-><init>([Ldemo/B;I)V");
        QCOMPARE(Smali::symbolAt(code, 4, 52), "Ldemo/B;");
        QCOMPARE(Smali::symbolAt(code, 5, 32), owner + "->counter:I");
        QVERIFY(Smali::symbolAt(code, 5, 44).isEmpty());
        QVERIFY(Smali::symbolAt(code, 6, 22).isEmpty());
    }

    void smaliCrossDexNavigation()
    {
        QTemporaryDir project, other;
        QVERIFY(project.isValid() && other.isValid());
        const QString target = project.filePath("smali_classes2/pkg/Target.smali");
        const QString caller = project.filePath("smali/Caller.smali");
        QVERIFY(QDir().mkpath(QFileInfo(target).absolutePath()));
        QVERIFY(QDir().mkpath(QFileInfo(caller).absolutePath()));
        writeFile(target, ".class public Lpkg/Target;\n.method public foo(I)V\n.method public foo()V\n");
        writeFile(other.filePath("Target.smali"), ".class Lpkg/Target;\n.method foo()V\n");
        writeFile(caller, ".class LCaller;\ninvoke-static {}, Lpkg/Target;->foo()V\n"
                          "invoke-static {v0}, Lpkg/Target;->foo(I)V\n"
                          "# Lpkg/Target;->foo()V\nconst-string v1, \"Lpkg/Target;->foo()V\"\n");
        MainWindow window({});
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, project.path())));
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, other.path())));
        window.openFile(caller);
        auto editor = qobject_cast<SourceCodeEdit *>(window.findTabWidget(caller));
        QVERIFY(editor);
        QVERIFY(editor->find("foo"));
        auto invoke = [&](const QString &name) {
            for (auto action : window.findChildren<QAction *>()) {
                if (action->text() == name) {
                    QVERIFY(action->isEnabled());
                    action->trigger();
                    return;
                }
            }
            QFAIL("Missing navigation command");
        };
        QTimer::singleShot(4000, &window, [&window] {
            if (auto dialog = window.findChild<SmaliNavigationDialog *>()) {
                dialog->reject();
            }
        });
        invoke("Go to definition");
        auto definition = qobject_cast<SourceCodeEdit *>(window.findTabWidget(target));
        QVERIFY(definition);
        QCOMPARE(definition->textCursor().selectedText(), "foo()V");
        QCOMPARE(definition->textCursor().blockNumber(), 2);
        editor->appendPlainText("invoke-static {}, Lpkg/Target;->foo()V");
        QTimer::singleShot(0, &window, [] {
            auto dialog = qobject_cast<SmaliNavigationDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto list = dialog->findChild<QListView *>();
            QTRY_COMPARE_WITH_TIMEOUT(list->model()->rowCount(), 2, 2000);
            list->setCurrentIndex(list->model()->index(1, 0));
            dialog->accept();
        });
        invoke("Find references");
        QCOMPARE(editor->textCursor().selectedText(), "foo()V");
        QCOMPARE(editor->textCursor().blockNumber(), editor->blockCount() - 1);
        QVERIFY(editor->document()->isModified());
        window.openFile(target);
        QTimer::singleShot(0, &window, [] {
            auto dialog = qobject_cast<SmaliNavigationDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            auto filter = dialog->findChild<QLineEdit *>();
            filter->setText("FOO(I)");
            QTest::keyClick(filter, Qt::Key_Return);
        });
        invoke("Go to symbol...");
        QCOMPARE(definition->textCursor().selectedText(), "foo(I)V");
        invoke("Go back");
        QCOMPARE(definition->textCursor().selectedText(), "foo()V");
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionClose"));
        invoke("Go back");
        QCOMPARE(editor->textCursor().selectedText(), "foo");
        QCOMPARE(editor->textCursor().blockNumber(), 1);
    }

    void replaceAllIsOneUndoStep()
    {
        QPlainTextEdit edit("aa aa\nAA");
        FindReplaceDialog dialog(true);
        dialog.setTextEdit(&edit);
        auto fields = dialog.findChildren<QLineEdit *>();
        QCOMPARE(fields.size(), 2);
        fields[0]->setText("aa");
        fields[1]->setText("aaa");
        QVERIFY(QMetaObject::invokeMethod(&dialog, "handleReplaceAll"));
        QCOMPARE(edit.toPlainText(), "aaa aaa\naaa");
        edit.undo();
        QCOMPARE(edit.toPlainText(), "aa aa\nAA");

        edit.selectAll();
        fields[0]->setText("missing");
        QVERIFY(QMetaObject::invokeMethod(&dialog, "handleReplace"));
        QCOMPARE(edit.toPlainText(), "aa aa\nAA");
    }

    void regexMovesForwardAndRejectsInvalidPatterns()
    {
        QPlainTextEdit edit("a1 a2");
        FindReplaceDialog dialog(true);
        dialog.setTextEdit(&edit);
        auto regexp = dialog.findChild<QCheckBox *>("RegularExpression");
        QVERIFY(regexp);
        regexp->setChecked(true);
        auto field = dialog.findChild<QLineEdit *>();
        field->setText("a\\d");
        QVERIFY(QMetaObject::invokeMethod(&dialog, "handleFind"));
        QCOMPARE(edit.textCursor().selectedText(), "a1");
        QVERIFY(QMetaObject::invokeMethod(&dialog, "handleFind"));
        QCOMPARE(edit.textCursor().selectedText(), "a2");
        field->setText("[");
        QVERIFY(QMetaObject::invokeMethod(&dialog, "handleReplaceAll"));
        QCOMPARE(edit.toPlainText(), "a1 a2");
    }

    void findInFilesOpensExactMatch()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
        const QString path = project.filePath("file.json");
        writeFile(path, "first\nprefixfoo foo FOO");
        MainWindow window({});
        FindInFilesDialog dialog(&window);
        dialog.setSearchRoot(project.path());
        dialog.findChild<QLineEdit *>()->setText("foo");
        for (auto box : dialog.findChildren<QCheckBox *>()) {
            if (box->text().contains("Whole")) {
                box->setChecked(true);
            }
        }
        QVERIFY(QMetaObject::invokeMethod(&dialog, "handleSearch"));
        auto results = dialog.findChild<QListWidget *>();
        QCOMPARE(results->count(), 3); // One file header and two matches
        emit results->itemClicked(results->item(2));
        auto editor = qobject_cast<SourceCodeEdit *>(window.findTabWidget(path));
        QVERIFY(editor);
        QCOMPARE(editor->textCursor().selectedText(), "FOO");
        QCOMPARE(editor->textCursor().blockNumber(), 1);
    }

    void closeProtectsChangesAndPreservesEncoding()
    {
        const auto path = temp.filePath("file.txt");
        writeFile(path, "\xef\xbb\xbf" "abc\r\n");
        MainWindow window({});
        window.openFile(path);
        auto editor = qobject_cast<SourceCodeEdit *>(window.findTabWidget(path));
        QVERIFY(editor);
        editor->insertPlainText("X");
        answer(QMessageBox::Cancel);
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionClose"));
        QCOMPARE(window.findTabWidget(path), editor);
        answer(QMessageBox::Save);
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionClose"));
        QVERIFY(!window.findTabWidget(path));
        QFile file(path);
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("\xef\xbb\xbf" "Xabc\r\n"));
    }

    void failedSaveKeepsTabOpen()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
        const auto path = project.filePath("test.txt");
        writeFile(path, "before");
        MainWindow window({});
        window.openFile(path);
        auto editor = qobject_cast<SourceCodeEdit *>(window.findTabWidget(path));
        QVERIFY(editor);
        editor->insertPlainText("after");
        QVERIFY(QFile::remove(path));
        QVERIFY(QDir().mkdir(path));
        answer(QMessageBox::Ok);
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionSave"));
        QVERIFY(editor->document()->isModified());
        answer(QMessageBox::Cancel);
        QVERIFY(!window.close());
        QCOMPARE(window.findTabWidget(path), editor);
    }

    void binaryRoundTrip()
    {
        const auto path = temp.filePath("data.bin");
        HexEdit editor;
        QVERIFY(!editor.open(path));
        writeFile(path, QByteArray::fromHex("00ff42"));
        QVERIFY(editor.open(path));
        auto document = editor.findChild<QHexView *>()->hexDocument();
        document->replace(1, uchar(0x10));
        QVERIFY(editor.isModified());
        QVERIFY(editor.save());
        QVERIFY(!editor.isModified());
        QFile file(path);
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray::fromHex("001042"));
    }

    void buildCancellationDoesNotStartWorker()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
        writeFile(project.filePath("apktool.yml"), "version: 2");
        MainWindow window({});
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, project.path())));
        QTimer::singleShot(0, &window, [] {
            auto input = qobject_cast<BuildDialog *>(QApplication::activeModalWidget());
            QVERIFY(input);
            input->reject();
        });
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionBuild"));
        QVERIFY(!window.findChild<QProgressDialog *>());
    }

    void replaceActionSwitchesDialogsAndReleasesClosedTabs()
    {
        const auto path = temp.filePath("switch.txt");
        writeFile(path, "hello");
        MainWindow window({});
        window.openFile(path);
        QPointer<QWidget> editor = window.findTabWidget(path);
        QVERIFY(editor);
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionFind"));
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionReplace"));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        auto dialog = window.findChild<FindReplaceDialog *>();
        QVERIFY(dialog);
        QVERIFY(dialog->isReplaceMode());
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionClose"));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(editor.isNull());
        QVERIFY(!dialog->findChild<QDialogButtonBox *>()->isEnabled());
    }

    void searchUsesActiveProject()
    {
        QTemporaryDir first, second;
        QVERIFY(first.isValid() && second.isValid());
        writeFile(first.filePath("one.txt"), "match");
        writeFile(second.filePath("two.txt"), "match");
        MainWindow window({});
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, first.path())));
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, second.path())));
        auto tree = window.findChild<QTreeWidget *>();
        tree->setCurrentItem(tree->topLevelItem(1)->child(0));
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionFindInFiles"));
        auto dialog = window.findChild<FindInFilesDialog *>();
        QVERIFY(dialog);
        dialog->findChild<QLineEdit *>()->setText("match");
        QVERIFY(QMetaObject::invokeMethod(dialog, "handleSearch"));
        auto results = dialog->findChild<QListWidget *>();
        QCOMPARE(results->count(), 2);
        QVERIFY(results->item(0)->text().startsWith("one.txt"));
    }

    void fileTypesAndSaveAll()
    {
        const auto path = temp.filePath("edit.md");
        const auto picture = temp.filePath("image.png");
        QVERIFY(!SourceCodeEdit::isTextFile("file.jav"));
        writeFile(path, "text");
        QImage image(2, 2, QImage::Format_RGB32);
        image.fill(Qt::white);
        QVERIFY(image.save(picture));
        MainWindow window({});
        window.openFile(path);
        auto editor = qobject_cast<SourceCodeEdit *>(window.findTabWidget(path));
        QVERIFY(editor);
        editor->insertPlainText("new ");
        window.openFile(picture);
        QVERIFY(window.findTabWidget(picture));
        bool enabled = false;
        for (auto action : window.findChildren<QAction *>()) {
            if (action->text() == "Save all") {
                enabled = action->isEnabled();
            }
        }
        QVERIFY(enabled);
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionSaveAll"));
        QVERIFY(!editor->document()->isModified());
        QFile file(path);
        QVERIFY(file.open(QFile::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("new text"));
    }

    void indentAndMoveStayInsideDocument()
    {
        SourceCodeEdit edit;
        edit.setPlainText("one\ntwo\nthree");
        auto cursor = edit.textCursor();
        cursor.setPosition(4, QTextCursor::KeepAnchor);
        edit.setTextCursor(cursor);
        QTest::keyClick(&edit, Qt::Key_Tab);
        QCOMPARE(edit.toPlainText(), "    one\ntwo\nthree");
        QTest::keyClick(&edit, Qt::Key_Backtab, Qt::ShiftModifier);
        QCOMPARE(edit.toPlainText(), "one\ntwo\nthree");
        const auto modifiers = Qt::ControlModifier | Qt::ShiftModifier;
        QTest::keyClick(&edit, Qt::Key_Up, modifiers);
        QCOMPARE(edit.toPlainText(), "one\ntwo\nthree");
        QTest::keyClick(&edit, Qt::Key_Down, modifiers);
        QCOMPARE(edit.toPlainText(), "two\none\nthree");
        edit.gotoLine(3);
        QTest::keyClick(&edit, Qt::Key_Down, modifiers);
        QCOMPARE(edit.toPlainText(), "two\none\nthree");
        QTest::keyClick(&edit, Qt::Key_Up, modifiers);
        QCOMPARE(edit.toPlainText(), "two\nthree\none");
    }

    void workspaceNavigation()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
        QVERIFY(QDir(project.path()).mkdir("src"));
        const QString path = project.filePath("src/Main.smali");
        writeFile(path, ".class public LMain;\n");
        writeFile(project.filePath("apktool.yml"), "version: 3\n");
        MainWindow window({});
        window.show();
        auto rail = window.findChild<QToolBar *>("ToolWindows");
        auto top = window.findChild<QToolBar *>("MainToolbar");
        auto panel = window.findChild<QDockWidget *>("ProjectsDock");
        auto tree = panel->findChild<QTreeWidget *>();
        auto filter = panel->findChild<QLineEdit *>();
        auto recent = window.findChild<QListWidget *>("Recent");
        QVERIFY(rail && top && tree && filter && recent);
        QVERIFY(panel->isHidden());
        QVERIFY(rail->actions().contains(panel->toggleViewAction()));
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, project.path())));
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, project.path())));
        QCOMPARE(tree->topLevelItemCount(), 1);
        QCOMPARE(recent->count(), 1);
        QVERIFY(!panel->isHidden());
        auto src = tree->topLevelItem(0)->child(0);
        QVERIFY(!src->isExpanded());
        filter->setText("Main");
        QVERIFY(src->isExpanded());
        filter->clear();
        QVERIFY(!src->isExpanded());
        filter->setText("apktool");
        QVERIFY(src->isHidden());

        // Quick open searches the full project, independent of the tree filter.
        auto picker = top->findChild<QToolButton *>("QuickAccess");
        QVERIFY(picker);
        QVERIFY(!picker->accessibleName().isEmpty());
        QCOMPARE(picker->defaultAction()->shortcut(), QKeySequence(Qt::CTRL | Qt::Key_P));
        const auto choose = [](const QString &text) {
            QTimer::singleShot(0, qApp, [text] {
                auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                auto query = dialog->findChild<QLineEdit *>();
                query->setText(text);
                if (!dialog->findChild<QTreeWidget *>()->currentItem()) {
                    dialog->reject();
                    QFAIL("Expected a matching entry");
                }
                QTest::keyClick(query, Qt::Key_Return);
            });
        };
        choose("src/main");
        picker->click();
        QVERIFY(window.findTabWidget(path));
        choose("> reveal in project");
        picker->click();
        QVERIFY(filter->text().isEmpty());
        QCOMPARE(tree->currentItem()->text(0), QString("Main.smali"));
        QVERIFY(src->isExpanded());
    }

    void liveAppearanceKeepsEdits()
    {
        auto path = temp.filePath("theme.xml");
        writeFile(path, "<root/>");
        MainWindow window({});
        window.openFile(path);
        auto editor = qobject_cast<SourceCodeEdit *>(window.findTabWidget(path));
        auto tabs = window.findChild<QTabWidget *>("Editors");
        QVERIFY(editor && tabs);
        editor->insertPlainText(" ");
        const int pos = editor->textCursor().position();
        QVERIFY(tabs->tabText(0).endsWith('*'));
        const auto icon = tabs->tabIcon(0);
        QVERIFY(!icon.pixmap(20).isNull());
        const bool dark = Studio::dark();
        const auto before = icon.pixmap(20).toImage();
        QSettings().setValue("editor_font_size", 14);
        Studio::applyTheme(!dark);
        editor->applyAppearance();
        QVERIFY(before != icon.pixmap(20).toImage());
        QCOMPARE(editor->font().pointSize(), 14);
        QCOMPARE(editor->textCursor().position(), pos);
        QVERIFY(editor->document()->isModified());
        QCOMPARE(editor->toPlainText(), QString(" <root/>"));
        editor->undo();
        QCOMPARE(editor->toPlainText(), QString("<root/>"));
        QCOMPARE(tabs->tabText(0), QString("theme.xml"));
        Studio::applyTheme(dark);
    }

    void editorNavigation()
    {
        SourceCodeEdit edit;
        edit.setPlainText("first\n \nlast");
        edit.gotoLine(2);
        QTest::keyClick(&edit, Qt::Key_End);
        QCOMPARE(edit.textCursor().positionInBlock(), 1);
        QTest::keyClick(&edit, Qt::Key_Home, Qt::ControlModifier);
        QVERIFY(edit.textCursor().atStart());
        QTest::keyClick(&edit, Qt::Key_End, Qt::ControlModifier);
        QVERIFY(edit.textCursor().atEnd());
    }
};

QTEST_MAIN(EditorTests)
#include "editortests.moc"
