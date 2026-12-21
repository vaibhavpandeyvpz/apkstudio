#include <QAction>
#include <QFile>
#include <QInputDialog>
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
    }

    void init()
    {
        QSettings().clear();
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
        for (auto box : dialog.findChildren<QCheckBox *>()) {
            if (box->text().contains("Regexp")) {
                box->setChecked(true);
            }
        }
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
            auto input = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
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
