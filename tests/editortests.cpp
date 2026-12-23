#include <QAction>
#include <QMenu>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QElapsedTimer>
#include <QProgressDialog>
#include <QProgressBar>
#include <QScrollArea>
#include <QStatusBar>
#include "manifest.h"
#include "resourcepreview.h"
#include "applicationproject.h"
#include "sourceinsight.h"
#include "apkanalysis.h"
#include <QDialogButtonBox>
#include <QKeySequenceEdit>
#include <QJsonArray>
#include "tooltask.h"
#include <QTextBlock>
#include <QSignalSpy>
#include <QFutureWatcher>
#include <QFile>
#include <QInputDialog>
#include <QComboBox>
#include <QDateTime>
#include <QCompleter>
#include "builddialog.h"
#include "frameworkdialog.h"
#include "binarysettingswidget.h"
#include "appearancesettingswidget.h"
#include <QClipboard>
#include <QScopeGuard>
#include "toolupdates.h"
#include "tooldownloaddialog.h"
#include <QToolButton>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QTableView>
#include <QTabBar>
#include <QScrollBar>
#include <QStyleOptionToolButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QWheelEvent>
#include "apkdecompiledialog.h"
#include "smalinavigationdialog.h"
#include "findinfilesdialog.h"
#include "hexedit.h"
#include "imageviewerwidget.h"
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

    void tabFeedback()
    {
        QScopedPointer<QTabWidget> tabs(Studio::tabs());
        auto bar = tabs->tabBar();
        tabs->resize(530, 220);
        for (const auto &name : {"Overview", "Resources", "DEX"}) tabs->addTab(new QWidget, name);
        tabs->show();
        auto mark = bar->findChild<QWidget *>("AccentMark");
        QVERIFY(mark);
        QVERIFY(mark->testAttribute(Qt::WA_TransparentForMouseEvents));
        QTRY_VERIFY(mark->isVisible());
        const auto aligned = [&] {
            const auto r = bar->tabRect(bar->currentIndex());
            return mark->geometry() == QRect(r.left()+1, r.bottom()-1, r.width()-2, 2);
        };
        QTRY_VERIFY(aligned());
        tabs->setCurrentIndex(1);
        tabs->setCurrentIndex(2);
        QTRY_VERIFY(aligned());
        tabs->setTabText(0, "Package overview");
        QTRY_VERIFY(aligned());
        qApp->setProperty("reducedMotion", true);
        tabs->setCurrentIndex(0);
        const bool instant = aligned();
        qApp->setProperty("reducedMotion", false);
        QVERIFY(instant);
        tabs->clear();
        QTRY_VERIFY(!mark->isVisible());
    }

    void appearancePreview()
    {
        AppearanceSettingsWidget appearance;
        appearance.show();
        auto preview = appearance.findChild<QWidget *>("EditorSample");
        auto accent = appearance.findChild<QComboBox *>("Accent");
        QVERIFY(preview && accent);
        auto image = preview->grab().toImage();
        accent->setCurrentIndex(1);
        QVERIFY(image != preview->grab().toImage());
        QVERIFY(!QSettings().contains("accent"));
        appearance.save();
        QCOMPARE(QSettings().value("accent").toInt(), 1);
    }

    void iconLabelAlignment()
    {
        // Measure the painted glyphs, since the layout rectangles are already
        // centered even when the text baseline is visibly too low.
        if (!QFontMetrics(QApplication::font()).inFont('H')) QSKIP("No font available for measuring capitals");
        const auto icon = Studio::icon("image");
        QPushButton button(icon, "H");
        button.ensurePolished();
        button.resize(button.sizeHint());
        QTabWidget tabs;
        tabs.setObjectName("InspectorTabs");
        tabs.addTab(new QWidget, icon, "H");
        tabs.setAttribute(Qt::WA_DontShowOnScreen);
        tabs.resize(280, 96);
        tabs.show();

        for (QWidget *control : QList<QWidget *>{&button, tabs.tabBar()}) {
            const auto image = control->grab().toImage();
            const int inset = qCeil(3 * image.devicePixelRatio());
            const bool dark = Studio::dark();
            // Ignore the border and tab underline. The first blank column
            // between the two shapes separates the icon from the capital H.
            QRect first, second;
            bool gap = false;
            for (int x = inset; x < image.width() - inset; ++x) {
                QRect column;
                for (int y = inset; y < image.height() - inset; ++y) {
                    const int value = qGray(image.pixel(x, y));
                    if (dark ? value > 110 : value < 155) column |= QRect(x, y, 1, 1);
                }
                if (!first.isEmpty() && column.isEmpty()) gap = true;
                (gap ? second : first) |= column;
            }
            QVERIFY(!first.isEmpty() && !second.isEmpty());
            const qreal delta = qAbs(QRectF(first).center().y() - QRectF(second).center().y());
            QVERIFY2(delta <= image.devicePixelRatio(), control->metaObject()->className());
        }
    }

    void resourcePreviews()
    {
        const QMap<QString,QString> values{{"@color/primary","#f362"},{"@color/alias","@color/primary"}};
        QCOMPARE(ResourcePreview::color("@color/alias",values),QColor("#ff336622"));
        auto vector = ResourcePreview::render("<vector xmlns:android=\"http://schemas.android.com/apk/res/android\" "
            "android:viewportWidth=\"24\" android:viewportHeight=\"24\">"
            "<path android:fillColor=\"@color/primary\" android:pathData=\"M2,2 H22 V22 H2 Z\"/></vector>",values,64);
        QCOMPARE(vector.size(),QSize(64,64));
        QCOMPARE(vector.pixelColor(32,32),QColor("#336622"));
        QCOMPARE(vector.pixelColor(0,0).alpha(),0);
        QVERIFY(ResourcePreview::render("<manifest/>").isNull());
        QVERIFY(!ResourcePreview::render("<LinearLayout><TextView/></LinearLayout>").isNull());
    }

    void packagePages_data()
    {
        QTest::addColumn<bool>("earlySearch");
        QTest::newRow("while loading") << true;
        QTest::newRow("after loading") << false;
    }

    void packagePages()
    {
        QFETCH(bool, earlySearch);
        auto file = QFINDTESTDATA("fixtures/hello/hello.apk");
        QVERIFY(!file.isEmpty());
        QTabWidget tabs;
        auto pages = ApkAnalysis::addPages(&tabs);
        auto metadata = QJsonObject{{"dex",QJsonArray{"classes.dex"}}};
        pages->select(file,metadata);
        auto contents = tabs.findChild<QTreeWidget *>();
        QVERIFY(contents);
        auto xml = tabs.findChild<QPlainTextEdit *>("Decoded XML");
        QVERIFY(xml);
        if (!earlySearch) {
            QTRY_VERIFY_WITH_TIMEOUT(contents->topLevelItemCount()>0,10000);
            QTRY_VERIFY_WITH_TIMEOUT(xml->toPlainText().contains("<manifest"),10000);
        }
        const auto loading = tabs.findChildren<QFutureWatcherBase *>();
        auto index = [&](const QString &text) {
            for (int i=0;i<tabs.count();++i) if (tabs.tabText(i)==text) return i;
            return -1;
        };
        tabs.setCurrentIndex(index("Search"));
        auto query = tabs.currentWidget()->findChild<QLineEdit *>();
        auto results = tabs.findChild<QTreeView *>("Package matches");
        QVERIFY(query && results);
        if (earlySearch) {
            query->setText("no-such-match");
            query->returnPressed();
        }
        query->setText("manifest");
        query->returnPressed();
        if (earlySearch) {
            // Deliver any independent search completion before the initial load callbacks.
            for (auto watcher : tabs.findChildren<QFutureWatcherBase *>()) {
                if (loading.contains(watcher)) continue;
                watcher->waitForFinished();
                QCoreApplication::sendPostedEvents(watcher, QEvent::FutureCallOut);
            }
        }
        QTRY_VERIFY_WITH_TIMEOUT(results->model()->rowCount()>0,10000);
        results->setCurrentIndex(results->model()->index(0,0));
        emit results->activated(results->currentIndex());
        QCOMPARE(tabs.currentIndex(),index("XML"));
        QCOMPARE(pages->state().value("xml").toString(), QString("AndroidManifest.xml"));
        QVERIFY(xml->textCursor().block().text().contains("<manifest"));
        tabs.setCurrentIndex(index("DEX"));
        auto classes = tabs.findChild<QTreeView *>("Classes");
        QTRY_VERIFY_WITH_TIMEOUT(classes->model()->rowCount()>0,10000);
        classes->setCurrentIndex(classes->model()->index(0,0));
        auto state = pages->state();
        tabs.setCurrentIndex(index("Strings"));
        auto strings = tabs.findChild<QTreeView *>("DEX strings");
        auto value = tabs.findChild<QPlainTextEdit *>("String value");
        QVERIFY(strings && value);
        QVERIFY(!value->placeholderText().isEmpty());
        auto dex = ApkAnalysis::dex(file, "classes.dex");
        for (int row = 0; row < qMin(100, strings->model()->rowCount()); ++row) {
            auto cell = strings->model()->index(row, 2);
            const auto preview = cell.data().toString();
            QVERIFY(!preview.isEmpty());
            QVERIFY(!preview.contains(QRegularExpression(R"([\x00-\x1f])")));
            if (dex->strings.at(row).isEmpty()) QCOMPARE(preview, "\"\"");
        }
        if (QApplication::platformName() == "offscreen" && dex->strings.size() > 1) {
            strings->setCurrentIndex(strings->model()->index(1, 2));
            QTest::keySequence(strings, QKeySequence(QKeySequence::Copy));
            QCOMPARE(QApplication::clipboard()->text(), dex->strings.at(1));
        }
        pages->select(file,metadata);
        pages->restore(state);
        QTRY_COMPARE(classes->currentIndex().row(),0);
    }

    void resourceManager()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
        const auto fixture = QFileInfo(QFINDTESTDATA("fixtures/hello/AndroidManifest.xml")).dir();
        for (const auto name : {"AndroidManifest.xml", "res/values/strings.xml", "res/values-es/strings.xml",
                                "res/layout/main.xml", "res/drawable/ic_launcher.xml"}) {
            const auto dest = project.filePath(name);
            QVERIFY(QDir().mkpath(QFileInfo(dest).absolutePath()));
            QVERIFY(QFile::copy(fixture.filePath(name), dest));
        }
        writeFile(project.filePath("apktool.yml"), "version: 3\n");
        MainWindow window({});
        window.show();
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, project.path())));
        QAction *open = nullptr;
        for (auto action : window.findChildren<QAction *>())
            if (action->text().startsWith("Resource manager")) open = action;
        QVERIFY(open);
        bool inspected = false;
        QTimer watcher;
        connect(&watcher, &QTimer::timeout, &window, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            if (auto box = qobject_cast<QMessageBox *>(dialog)) {
                if (auto discard = box->button(QMessageBox::Discard)) discard->click();
                else { box->reject(); QFAIL("Unexpected resource manager prompt"); }
                return;
            }
            if (dialog->objectName() != "ResourceManager") return;
            watcher.stop();
            auto close = qScopeGuard([&] { dialog->reject(); watcher.start(); });
            auto tabs = dialog->findChild<QTabWidget *>();
            QVERIFY(tabs);
            QCOMPARE(tabs->count(), 3);
            auto table = qobject_cast<QTableView *>(tabs->widget(0));
            QVERIFY(table);
            auto grid = table->model();
            QCOMPARE(grid->rowCount(), 4);
            QCOMPARE(grid->columnCount(), 3);
            QLineEdit *filter = nullptr;
            for (auto edit : dialog->findChildren<QLineEdit *>())
                if (edit->placeholderText().startsWith("Filter resource")) filter = edit;
            QPushButton *apply = nullptr;
            for (auto button : dialog->findChildren<QPushButton *>())
                if (button->text() == "Apply") apply = button;
            QVERIFY(filter && apply && !apply->isEnabled());
            filter->setText("Toques");
            // Filtering is debounced. Wait for the visible rows rather than sleeping.
            const auto visibleCount = [&] {
                int count = 0;
                for (int i = 0; i < grid->rowCount(); ++i)
                    if (!table->isRowHidden(i)) ++count;
                return count;
            };
            QTRY_COMPARE(visibleCount(), 1);
            for (int i = 0; i < grid->rowCount(); ++i) {
                if (table->isRowHidden(i)) continue;
                const auto key = grid->index(i, 0);
                QCOMPARE(key.data().toString(), "count");
                QVERIFY(!grid->setData(key, "illegal"));
                const auto cell = grid->index(i, 2);
                const auto original = cell.data();
                QVERIFY(grid->setData(cell, "missing placeholder"));
                QVERIFY(cell.data(Qt::ToolTipRole).toString().contains("Check format placeholders"));
                QVERIFY(apply->isEnabled());
                QVERIFY(grid->setData(cell, original));
                QVERIFY(!apply->isEnabled());
            }
            filter->clear();
            tabs->setCurrentIndex(1);
            auto colors = qobject_cast<QTableView *>(tabs->currentWidget());
            QVERIFY(colors);
            QCOMPARE(colors->model()->rowCount(), 1);
            const auto accent = colors->model()->index(0, 1);
            QCOMPARE(accent.data(Qt::DecorationRole).value<QColor>(), QColor("#176944"));
            QVERIFY(colors->model()->setData(accent, "#FFFFFF"));
            QVERIFY(apply->isEnabled());
            inspected = true;
        });
        watcher.start(20);
        open->trigger();
        watcher.stop();
        QVERIFY(inspected);
        QFile values(project.filePath("res/values/strings.xml"));
        QVERIFY(values.open(QIODevice::ReadOnly));
        QVERIFY(values.readAll().contains("#176944"));
    }

    void customization()
    {
        MainWindow window({});
        auto invoke = [&window](const QString &name) {
            for (auto a : window.findChildren<QAction *>())
                if (a->text()==name) { a->trigger(); return true; }
            return false;
        };
        window.show();
        QVERIFY(invoke("Zen mode"));
        QVERIFY(window.property("zen").toBool());
        QVERIFY(invoke("Zen mode"));
        QVERIFY(!window.property("zen").toBool());
        bool defaultsValid=false, conflictDetected=false;
        QTimer::singleShot(0,&window,[&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto save = dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save);
            defaultsValid = save->isEnabled();
            dialog->findChild<QKeySequenceEdit *>()->setKeySequence(QKeySequence::Copy);
            conflictDetected = !save->isEnabled();
            dialog->reject();
        });
        QVERIFY(invoke("Customize workspace…"));
        QVERIFY(defaultsValid);
        QVERIFY(conflictDetected);
        QVERIFY(!QSettings().contains("custom_keys"));
    }

    void workspaceEntryPoints()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
        QDir dir(project.path());
        QStringList recent;
        for (const auto &name : {"one", "two", "three"}) {
            QVERIFY(dir.mkdir(name));
            recent << dir.filePath(name);
        }
        QSettings().setValue("recent_projects", recent);
        MainWindow window({});
        window.resize(760, 600);
        window.show();
        auto list = window.findChild<QListWidget *>("Recent");
        QVERIFY(list);
        QCOMPARE(list->count(), 3);
        QTRY_VERIFY(!list->verticalScrollBar()->isVisible());
        QVERIFY(list->viewport()->rect().contains(list->visualItemRect(list->item(2))));
        QCOMPARE(list->item(2)->text(), "three");
        QCOMPARE(list->item(2)->data(Qt::UserRole).toString(), recent.last());
        list->setCurrentRow(1);
        list->setFocus();
        QTRY_VERIFY(list->hasFocus());
        QTest::keyClick(list, Qt::Key_Delete);
        QCOMPARE(list->count(), 2);
        QVERIFY(QDir(recent[1]).exists());
        QVERIFY(!QSettings().value("recent_projects").toStringList().contains(recent[1]));
        auto start = window.findChild<QToolButton *>("StartApk");
        QVERIFY(start && start->defaultAction());
        QCOMPARE(start->text(), "Open APK");
        auto launch = window.findChild<QWidget *>("Welcome");
        QVERIFY(launch);
        bool inspect = false;
        for (auto button : launch->findChildren<QToolButton *>()) {
            if (button->text() == "Inspect APK") {
                QVERIFY(button->defaultAction()->text().contains("splits"));
                inspect = true;
            }
        }
        QVERIFY(inspect);

        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(project.path())});
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        const QPointF center = window.rect().center();
#else
        const QPoint center = window.rect().center();
#endif
        QDragEnterEvent drag(center, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&window, &drag);
        QVERIFY(drag.isAccepted());
        auto cue = window.findChild<QLabel *>("DropLabel");
        QVERIFY(cue && cue->isVisible());
        QVERIFY(cue->text().contains("Open project folder"));
        QDragLeaveEvent leave;
        QApplication::sendEvent(&window, &leave);
        QVERIFY(!cue->isVisible());

        auto quick = window.findChild<QToolButton *>("QuickAccess");
        QVERIFY(quick);
        QTimer::singleShot(0, &window, [] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([dialog] { dialog->reject(); });
            auto query = dialog->findChild<QLineEdit *>("QuickQuery");
            auto modes = dialog->findChild<QTabBar *>("QuickModes");
            auto results = dialog->findChild<QTreeWidget *>();
            auto empty = dialog->findChild<QLabel *>("QuickEmpty");
            QVERIFY(query && modes && results && empty);
            QTRY_VERIFY(query->hasFocus());
            query->setText("> ");
            QVERIFY(results->topLevelItemCount() > 1);
            QTest::keyClick(query, Qt::Key_PageDown);
            QVERIFY(results->indexOfTopLevelItem(results->currentItem()) > 0);
            QTest::keyClick(query, Qt::Key_PageUp);
            QCOMPARE(results->indexOfTopLevelItem(results->currentItem()), 0);
            QTest::keyClick(query, Qt::Key_Tab, Qt::ControlModifier);
            QCOMPARE(modes->currentIndex(), 0);
            query->setText("> Open APK");
            QCOMPARE(modes->currentIndex(), 4);
            QVERIFY(!results->isColumnHidden(2));
            QVERIFY(results->currentItem());
            QVERIFY(!results->currentItem()->text(2).isEmpty());
            modes->setCurrentIndex(1);
            QCOMPARE(query->text(), "@ Open APK");
            QCOMPARE(query->selectedText(), "Open APK");
            QVERIFY(empty->isVisible());
            QVERIFY(!results->isVisible());
            query->setText(":42");
            QCOMPARE(modes->currentIndex(), 3);
            QVERIFY(empty->text().contains("text file"));
            modes->setCurrentIndex(0);
            QCOMPARE(query->text(), "42");
            QVERIFY(results->isColumnHidden(2));
        });
        quick->click();
    }

    void broadSearchCannotApplyPartialResults()
    {
        QTemporaryDir dir;
        writeFile(dir.filePath("large.txt"), QByteArray(100005, 'x'));
        MainWindow window({});
        FindInFilesDialog search(&window);
        search.setSearchRoot(dir.path());
        search.findLiteral("x");
        search.showReplacement();
        const auto limited = [&] {
            for (auto label : search.findChildren<QLabel *>())
                if (label->text().contains("Narrow the search")) return true;
            return false;
        };
        QTRY_VERIFY_WITH_TIMEOUT(limited(), 10000);
        auto model = search.findChild<QTreeView *>()->model();
        QCOMPARE(model->rowCount(model->index(0, 0)), 100000);
        for (auto button : search.findChildren<QPushButton *>())
            if (button->text() == "Replace checked") QVERIFY(!button->isEnabled());
        search.findLiteral("xxxxx");
        QTRY_COMPARE(model->rowCount(model->index(0, 0)), 20001);
        QVERIFY(!limited());
    }

    void oversizedSearchFileIsReported()
    {
        QTemporaryDir dir;
        QFile file(dir.filePath("oversized.txt"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(QByteArray(4096, 'x')), 4096);
        QVERIFY(file.resize(64 * 1024 * 1024 + 1));
        file.close();
        writeFile(dir.filePath("small.txt"), "x");
        MainWindow window({});
        FindInFilesDialog search(&window);
        search.setSearchRoot(dir.path());
        search.findLiteral("x");
        const auto skipped = [&] {
            for (auto label : search.findChildren<QLabel *>())
                if (label->text().contains("64 MiB skipped: 1")) return true;
            return false;
        };
        QTRY_VERIFY_WITH_TIMEOUT(skipped(), 10000);
        QCOMPARE(search.findChild<QTreeView *>()->model()->rowCount(), 1);
    }

    void imageZoomBounds()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("test.png");
        QImage image(32, 16, QImage::Format_RGB32);
        image.fill(Qt::white);
        QVERIFY(image.save(path));
        ImageViewerWidget viewer;
        QVERIFY(viewer.open(path));
        for (int i = 0; i < 200; ++i) viewer.zoomIn();
        QVERIFY(viewer.widget()->width() <= 32 * 64);
        for (int i = 0; i < 400; ++i) viewer.zoomOut();
        QVERIFY(viewer.widget()->width() >= 16);
        viewer.zoomReset();
        QCOMPARE(viewer.widget()->size(), image.size());
    }

    void damagedTextPreservesBytes()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("text.xml");
        writeFile(path, "clean");
        SourceCodeEdit editor;
        QVERIFY(editor.open(path));
        for (char invalid : {char(0xff), char(0)}) {
            auto bytes = QByteArray(5000, 'x');
            bytes[4900] = invalid;
            writeFile(path, bytes);
            QVERIFY(!editor.reload());
            QCOMPARE(editor.toPlainText(), "clean");
            MainWindow window({});
            window.openFile(path);
            auto hex = qobject_cast<HexEdit *>(window.findTabWidget(path));
            QVERIFY(hex);
            auto view = hex->findChild<QHexView *>();
            QVERIFY(view);
            // Exercise the same watched, atomic save as the File menu.
            auto expected = bytes;
            for (char value : {'a', 'b'}) {
                view->hexDocument()->replace(0, uchar(value));
                QVERIFY(hex->isModified());
                QVERIFY(QMetaObject::invokeMethod(&window, "handleActionSave"));
                QVERIFY(!hex->isModified());
                expected[0] = value;
                QFile file(path);
                QVERIFY(file.open(QFile::ReadOnly));
                QCOMPARE(file.readAll(), expected);
            }
        }
    }

    void sourceNavigationAndRegisterHints()
    {
        const QString smali = ".class public Ldemo/Test;\n.method public run(I)V\n.end method\n"
                              ".method public run(J[Ljava/lang/String;)V\n.param p3, \"names\"\n"
                              "const-string v0, \"test\"\nreturn-void\n.end method";
        const QString java = "class Test {\n    void run(long n, String[] names) {\n    }\n"
                             "    void run(int count) {\n    }\n}";
        QCOMPARE(Insight::counterpart(smali, java, 6, true), 2);
        QCOMPARE(Insight::counterpart(smali, java, 4, false), 2);
        QCOMPARE(Insight::counterpart(smali, java, 2, false), 4);
        QCOMPARE(Insight::counterpart(smali, java + "\nvoid run(int a) {", 2, true), 1);
        const auto lines = smali.split('\n');
        const auto hints = Insight::registerHints(lines);
        QVERIFY(hints.value(3).contains("p3 String[] names"));
        QVERIFY(hints.value(5).contains("String"));
        QVERIFY(Insight::registerHelp(lines, 5, 14).contains("String"));
        QVERIFY(Insight::opcodeHelp("    invoke-virtual/range {v0 .. v1}, LTest;->run(I)V", 7).contains("contiguous"));
        QVERIFY(Insight::opcodeHelp("# const-string v0", 4).isEmpty());
    }

    void resourceIntelligence()
    {
        QTemporaryDir dir;
        const auto root = dir.path();
        QVERIFY(QDir(root).mkpath("res/values"));
        QVERIFY(QDir(root).mkpath("smali"));
        const auto ids = root + "/res/values/public.xml";
        const auto values = root + "/res/values/strings.xml";
        const auto manifest = root + "/AndroidManifest.xml";
        const auto code = root + "/smali/Test.smali";
        writeFile(ids, "<resources><public type='string' name='title' id='0x7f010001'/></resources>");
        writeFile(values, "<resources>\n<string name='title'>A &amp; B</string>\n<color name='ink'>#336699</color></resources>");
        writeFile(manifest, "<!-- @string/title -->\n<app label='@string/title'/>");
        writeFile(code, "const v0, 0x7f010001\n# 0x7f010001\nconst-string v2, \"0x7f010001\"\n");
        QVERIFY(QDir(root).mkpath("sources"));
        const auto java = root + "/sources/Test.java";
        writeFile(java, "/* R.string.title\n R.string.title */\nString s = \"R.string.title\";\n// R.string.title\n");
        QStringList files{ids, values, manifest, code, java};
        const auto catalog = Insight::catalog(root, files, [] { return false; });
        const QString key = "@string/title";
        QCOMPARE(catalog.at("const v0, 0x7f010001", 16), key);
        QCOMPARE(catalog.at("Ldemo/R$string;->title:I", 18), key);
        QCOMPARE(catalog.at("R.string.title", 3), key);
        QCOMPARE(catalog.at("<string name='title'>", 15), key);
        QCOMPARE(catalog.entries.value(key).first().line, 2);
        QVERIFY(catalog.hint(key).contains("A &amp; B"));
        QVERIFY(catalog.hint("@color/ink").contains("data:image/png"));
        QCOMPARE(Insight::uses(catalog, key, files, {}).rows.size(), 2);
        QCOMPARE(Insight::uses(catalog, key, files, {{code, "# removed"}}).rows.size(), 1);
        QVERIFY(Insight::catalog(root, files, [] { return true; }).entries.isEmpty());
    }

    void privateRenamePreview()
    {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("smali"));
        const auto path = dir.filePath("smali/Test.smali");
        const QByteArray source = ".class public LTest;\r\n.field private count:I\r\n.field private total:I\r\n"
            ".method private run()V\r\n    invoke-direct {p0}, LTest;->run()V\r\n"
            "    const-string v0, \"LTest;->run()V\"\r\n    # LTest;->run()V\r\n.end method\r\n"
            ".method public other()V\r\n.end method\r\n";
        writeFile(path, source);
        Application::Plan plan;
        Insight::Hits hits;
        QString error;
        QVERIFY(!Insight::rename(dir.path(), "LTest;->count:I", "total", plan, hits, error));
        QVERIFY(!Insight::rename(dir.path(), "LTest;->other()V", "start", plan, hits, error));
        QVERIFY2(Insight::rename(dir.path(), "LTest;->run()V", "start", plan, hits, error), qPrintable(error));
        QCOMPARE(hits.rows.size(), 2);
        const auto change = plan.changes.value("smali/Test.smali");
        QCOMPARE(change.after.count("start()V"), 2);
        QCOMPARE(change.after.count("run()V"), 2);
        QCOMPARE(change.after.count("\r\n"), source.count("\r\n"));
        QFile untouched(path);
        QVERIFY(untouched.open(QIODevice::ReadOnly));
        QCOMPARE(untouched.readAll(), source);
        untouched.close();
        writeFile(path, source + "# changed");
        QVERIFY(!Application::apply({plan}, error));
    }

    void lineNotesFollowEdits()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath("Test.smali");
        writeFile(path, ".class public LTest;\n.method private run()V\n.end method\n");
        SourceCodeEdit owner, split;
        QVERIFY(owner.open(path));
        split.share(&owner);
        split.setNote(1, "Entry point");
        QCOMPARE(owner.noteAt(1), "Entry point");
        QTextCursor(owner.document()).insertText("# header\n");
        QCOMPARE(split.noteAt(2), "Entry point");
        QVERIFY(owner.save());
        SourceCodeEdit reopened;
        QVERIFY(reopened.open(path));
        QCOMPARE(reopened.noteAt(2), "Entry point");
        QVERIFY(!reopened.toPlainText().contains("Entry point"));
        writeFile(path, ".class public LTest;\n.method private run()V\n.end method\n");
        QVERIFY(reopened.reload());
        QCOMPARE(reopened.noteAt(1), "Entry point");
        reopened.setNote(1, {});
        QVERIFY(reopened.noteAt(1).isEmpty());
    }

    void launcherActivities()
    {
        const auto source = QString::fromUtf8(
            "<manifest xmlns:a=\"http://schemas.android.com/apk/res/android\" package=\"app.demo\">\n"
            "          <application>\n"
            "            <activity a:name=\".Main\"/>\n"
            "            <activity-alias a:name=\".Home\" a:targetActivity=\"Main\">\n"
            "              <intent-filter>\n"
            "                <category a:name=\"android.intent.category.LAUNCHER\"/>\n"
            "                <action a:name=\"android.intent.action.MAIN\"/>\n"
            "              </intent-filter>\n"
            "            </activity-alias>\n"
            "            <activity a:name=\"other.TV\">\n"
            "              <intent-filter><action a:name=\"android.intent.action.MAIN\"/>\n"
            "                <category a:name=\"android.intent.category.LEANBACK_LAUNCHER\"/></intent-filter>\n"
            "            </activity>\n"
            "            <activity a:name=\".No\">\n"
            "              <intent-filter><action a:name=\"android.intent.action.MAIN\"/></intent-filter>\n"
            "              <intent-filter><category a:name=\"android.intent.category.LAUNCHER\"/></intent-filter>\n"
            "            </activity>\n"
            "          </application>\n"
            "        </manifest>");
        const auto entries = Manifest::launchers(source);
        QCOMPARE(entries.size(), 2);
        QCOMPARE(entries[0].name, "app.demo.Home");
        QCOMPARE(entries[0].target, "app.demo.Main");
        QCOMPARE(entries[1].target, "other.TV");
        QVERIFY(Manifest::launchers(source.left(source.size() - 8)).isEmpty());
        QVERIFY(Manifest::launchers(QString(source).replace("<application>", "<application a:enabled=\"false\">")).isEmpty());

        QTemporaryDir project;
        QVERIFY(project.isValid());
        writeFile(project.filePath("AndroidManifest.xml"), QString(source).replace("other.TV", "").toUtf8());
        const auto path = project.filePath("Main.smali");
        writeFile(path, ".class public Lapp/demo/Main;\n");
        MainWindow window({});
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, project.path())));
        for (auto action : window.findChildren<QAction *>()) {
            if (action->text() == "Go to launcher activity") {
                action->trigger();
            }
        }
        QTRY_VERIFY(window.findTabWidget(path));
    }

    void smaliEditing()
    {
        const auto path = temp.filePath("pairs.smali");
        writeFile(path, "");
        SourceCodeEdit editor;
        QVERIFY(editor.open(path));
        QTest::keyClicks(&editor, "(");
        QCOMPARE(editor.toPlainText(), "()");
        QCOMPARE(editor.textCursor().position(), 1);
        QTest::keyClicks(&editor, ")");
        QCOMPARE(editor.toPlainText(), "()");
        QTest::keyClicks(&editor, "{");
        QTest::keyClick(&editor, Qt::Key_Backspace);
        QCOMPARE(editor.toPlainText(), "()");
        QTest::keyClicks(&editor, "[I");
        QCOMPARE(editor.toPlainText(), "()[I");
        editor.setPlainText("value");
        editor.selectAll();
        QTest::keyClicks(&editor, "\"");
        QCOMPARE(editor.toPlainText(), "\"value\"");
        QCOMPARE(editor.textCursor().selectedText(), "value");
        editor.undo();
        QCOMPARE(editor.toPlainText(), "value");
        editor.setPlainText("  one\n  two\nthree");
        auto cursor = editor.textCursor();
        cursor.setPosition(12, QTextCursor::KeepAnchor);
        editor.setTextCursor(cursor);
        QTest::keyClick(&editor, Qt::Key_Slash, Qt::ControlModifier);
        QCOMPARE(editor.toPlainText(), "  # one\n  # two\nthree");
        editor.toggleComment();
        QCOMPARE(editor.toPlainText(), "  one\n  two\nthree");
        editor.undo();
        QCOMPARE(editor.toPlainText(), "  # one\n  # two\nthree");
    }

    void smaliOverviewAndLenses()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
        const auto path = project.filePath("Main.smali");
        const auto caller = project.filePath("Other.smali");
        const auto code = QStringLiteral(".class public LMain;\n.super LBase;\n.implements LFace;\n"
                                         ".field public count:I\n.method public run()V\n.end method\n");
        writeFile(path, code.toUtf8());
        writeFile(caller, ".class public LOther;\n");
        const auto other = QStringLiteral(".class public LOther;\n.super LMain;\n"
            "invoke-static {}, LMain;->run()V\niget v0, v1, LMain;->count:I\n"
            "# LMain;->run()V\nconst-string v0, \"LMain;->run()V\"\n");
        const auto data = Smali::overview(project.path(), {{caller, other}}).result();
        QCOMPARE(data.definitions.value("LMain;->run()V").lineNumber, 5);
        QCOMPARE(data.counts.value("LMain;->run()V"), 1);
        QCOMPARE(data.counts.value("LMain;->count:I"), 1);
        QCOMPARE(data.counts.value("LMain;"), 3);
        QVERIFY(data.parents.contains("LMain;", "LBase;"));
        QVERIFY(data.parents.contains("LMain;", "LFace;"));
        QVERIFY(data.children.contains("LMain;", "LOther;"));
        const auto changed = Smali::overview(project.path(), {{caller, ".class LNew;\n.super LBase;\n"}}, data).result();
        QVERIFY(!changed.definitions.contains("LOther;"));
        QCOMPARE(changed.owners.value(caller), "LNew;");
        QCOMPARE(changed.counts.value("LMain;->run()V"), 0);
        QCOMPARE(changed.counts.value("LBase;"), 2);
        QVERIFY(!changed.children.contains("LMain;", "LOther;"));
        QVERIFY(changed.children.contains("LBase;", "LNew;"));
        TypeHierarchyDialog hierarchy(data, "LMain;", nullptr);
        auto tree = hierarchy.findChild<QTreeWidget *>();
        QCOMPARE(tree->topLevelItem(0)->childCount(), 2);
        tree->setCurrentItem(tree->topLevelItem(1)->child(0));
        QCOMPARE(hierarchy.selectedMatch().filePath, caller);
        SourceCodeEdit edit;
        QVERIFY(edit.open(path));
        edit.resize(600, 420);
        edit.show();
        edit.setOverview(data, true);
        QVERIFY(edit.hoverText(1, 16).contains("Main.smali:1"));
        QVERIFY(edit.hoverText(4, 16).contains("count:I"));
        QVERIFY(edit.hoverText(5, 16).contains("run()V"));
        const auto block = edit.document()->firstBlock();
        edit.viewport()->repaint();
        QApplication::processEvents();
        QVERIFY(edit.lensHeight(block) > 0);
        QSignalSpy clicks(&edit, &SourceCodeEdit::referencesRequested);
        QTest::mouseClick(edit.viewport(), Qt::LeftButton, {}, QPoint(14, edit.lensHeight(block) / 2 + 3));
        QCOMPARE(clicks.size(), 1);
        QCOMPARE(clicks.first().first().toString(), "LMain;");
        edit.setOverview(data, false);
        QCOMPARE(edit.lensHeight(block), 0);
        QCOMPARE(edit.toPlainText(), code);
        QVERIFY(!edit.document()->isModified());
        QVERIFY(!edit.document()->isUndoAvailable());
    }

    void upgradeAssets()
    {
        using Tool = ToolDownloadWorker;
        const auto prefix = "https://github.com/" + Tool::releaseRepository(Tool::Apktool) + "/releases/download/";
        const auto url = prefix + "v3.0.3/apktool_3.0.3.jar";
        const auto json = QString(
            "{\"assets\":[{\"browser_download_url\":\"%1\",\"digest\":\"sha256:abcd\"}]}").arg(url).toUtf8();
        const auto asset = ToolUpdates::release(Tool::Apktool, json, QVersionNumber(3, 0, 3));
        QCOMPARE(asset.url, url);
        QCOMPARE(asset.sha256, "abcd");
        QVERIFY(ToolUpdates::release(Tool::Apktool, json, QVersionNumber(3, 0, 2)).url.isEmpty());
        QVERIFY(ToolUpdates::release(Tool::Jadx, json, QVersionNumber(3, 0, 3)).url.isEmpty());
        QVERIFY(ToolUpdates::release(Tool::Java, {}, QVersionNumber(17, 0, 1)).url.isEmpty());
    }

    void cancelRunningCommand()
    {
        QElapsedTimer time;
        time.start();
        ProcessResult command;
        QTimer::singleShot(150, qApp, [] {
            if (auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                dialog->reject();
            }
        });
        auto result = ToolTask::run(nullptr, "Test process", [&](const ToolTask::Progress &) {
#ifdef Q_OS_WIN
            command = ProcessUtils::runCommand("powershell.exe", {"-NoProfile", "-Command", "Start-Sleep -Seconds 8"}, 10);
#else
            command = ProcessUtils::runCommand("/bin/sh", {"-c", "sleep 8"}, 10);
#endif
            return command.code == 0;
        });
        QCOMPARE(result, ToolTask::Cancelled);
        QCOMPARE(command.code, ProcessResult::Cancelled);
        QVERIFY(time.elapsed() < 5000);
    }

    void inheritedSmaliMembers()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
        const auto base = project.filePath("Base.smali");
        const auto child = project.filePath("Child.smali");
        const auto caller = project.filePath("Use.smali");
        writeFile(base, ".class LBase;\n.implements LFace;\n.field public value:I\n"
                        ".method public run(I)V\n.end method\n.method private hidden()V\n.end method\n"
                        ".method public static utility()V\n.end method\n.method constructor <init>()V\n.end method\n");
        writeFile(project.filePath("Face.smali"), ".class interface abstract LFace;\n.method public abstract run(I)V\n.end method\n");
        writeFile(child, ".class LChild;\n.super LBase;\n");
        writeFile(project.filePath("Leaf.smali"), ".class LLeaf;\n.super LChild;\n.method public run(I)V\n.end method\n");
        writeFile(caller, ".class LUse;\n.method run()V\n.locals 2\n"
                          "invoke-virtual {v0,v1}, LChild;->run(I)V\n"
                          "invoke-interface {v0,v1}, LFace;->run(I)V\n"
                          "invoke-virtual {v0,v1}, LLeaf;->run(I)V\n"
                          "iget v1, v0, LChild;->value:I\n.end method\n");
        const auto index = Smali::overview(project.path(), {}).result();
        QCOMPARE(index.resolve("LChild;->run(I)V"), "LBase;->run(I)V");
        QCOMPARE(index.resolve("LChild;->hidden()V"), "LChild;->hidden()V");
        QCOMPARE(index.resolve("LChild;-><init>()V"), "LChild;-><init>()V");
        QCOMPARE(index.resolve("LLeaf;->run(I)V"), "LLeaf;->run(I)V");
        QCOMPARE(index.counts.value("LBase;->run(I)V"), 1);
        QCOMPARE(index.counts.value("LBase;->value:I"), 1);
        QCOMPARE(index.completions("LB", ""), QStringList{"LBase;"});
        QCOMPARE(index.completions("LChild;->", "invoke-virtual"), QStringList{"LChild;->run(I)V"});
        QCOMPARE(index.completions("LChild;->", "invoke-static"), QStringList{"LChild;->utility()V"});
        QCOMPARE(index.completions("LChild;->", "iget"), QStringList{"LChild;->value:I"});
        const auto definition = Smali::search(project.path(), {}, "LChild;->value:I", Smali::Lookup::Definition).result();
        QCOMPARE(definition.size(), 1);
        QCOMPARE(definition.first().filePath, base);
        const auto refs = Smali::search(project.path(), {}, "LBase;->run(I)V", Smali::Lookup::References, index).result();
        QCOMPARE(refs.size(), 1);
        QCOMPARE(refs.first().lineNumber, 4);
        const auto graph = Smali::callGraph(project.path(), {}, index).result();
        QCOMPARE(graph.incoming.count("LBase;->run(I)V"), 1);
        QCOMPARE(graph.edges("LBase;->run(I)V", true).size(), 2);
        QCOMPARE(graph.edges("LLeaf;->run(I)V", true).size(), 3);
        QCOMPARE(graph.edges("LUse;->run()V", false).size(), 6);
        QVERIFY(graph.edges("LLeaf;->run(I)V", true).first().possible);
        const auto changed = Smali::overview(project.path(), {{child,
            ".class LChild;\n.super LBase;\n.method run(I)V\n.end method\n"}}, index).result();
        QCOMPARE(changed.counts.value("LBase;->run(I)V"), 0);
        QCOMPARE(changed.counts.value("LChild;->run(I)V"), 1);
        SourceCodeEdit editor;
        QVERIFY(editor.open(caller));
        editor.setOverview(index, true);
        QVERIFY(editor.hoverText(4, 33).contains("Base.smali:4"));
        editor.setPlainText("invoke-virtual {v0, v1}, LChild;->ru");
        editor.QPlainTextEdit::moveCursor(QTextCursor::End);
        editor.completeSmali();
        auto popup = editor.findChild<QCompleter *>();
        QCOMPARE(popup->currentCompletion(), "LChild;->run(I)V");
    }

    void semanticDiagnostics()
    {
        const auto valid = Smali::analyze("A.smali", ".class LA;\n.method static f(J[D)J\n.registers 3\n"
            "invoke-static/range {p0 .. p2}, LA;->f(J[D)J\nreturn-wide p0\n.end method\n");
        QVERIFY(valid.diagnostics.isEmpty());
        const auto bad = Smali::analyze("A.smali", ".class LA;\n.method f(D)V\n.registers 2\n.end method\n"
            ".method static g()V\n.locals 1\nconst/4 v1, 0x0\ninvoke-static {v0}, LA;->f(D)V\n"
            "iget-object v0, v0, LA;->flag:Z\nreturn-object v0\n.end method\n");
        QCOMPARE(bad.diagnostics.size(), 5);
        QCOMPARE(bad.diagnostics[0].location.lineNumber, 3);
        QCOMPARE(bad.diagnostics[1].location.lineNumber, 7);
        QCOMPARE(bad.diagnostics[2].location.lineNumber, 8);
        QCOMPARE(bad.diagnostics[3].location.lineNumber, 9);
        QCOMPARE(bad.diagnostics[4].location.lineNumber, 10);
        const auto result = Smali::analyze("A.smali", ".class LA;\n.method f()V\n.locals 1\n"
            "invoke-static {}, LA;->text()Ljava/lang/String;\nmove-result v0\nreturn-void\n.end method\n");
        QCOMPARE(result.diagnostics.size(), 1);
        QVERIFY(result.diagnostics.first().message.contains("move-result-object"));
        QCOMPARE(Smali::completionPrefix(".field values:[Ldemo/Cl"), "Ldemo/Cl");
    }

    void decodeControls()
    {
        for (int major : {2, 3}) {
            ApkDecompileDialog dialog(temp.filePath("app.apk"), nullptr, major);
            QVERIFY(dialog.options().decodeArguments.isEmpty());
            dialog.findChild<QToolButton *>()->click();
            auto boxes = dialog.findChildren<QCheckBox *>();
            for (auto box : boxes) {
                if (box->text().startsWith("Omit") || box->text().startsWith("Skip") || box->text().startsWith("Include")
                        || box->text().startsWith("Disassemble") || box->text().startsWith("Keep")) {
                    box->setChecked(true);
                }
            }
            dialog.findChild<QSpinBox *>()->setValue(3);
            dialog.findChild<QComboBox *>()->setCurrentIndex(1);
            auto args = dialog.options().decodeArguments;
            QVERIFY(args.contains(major == 2 ? "--only-main-classes" : "--all-src"));
            QVERIFY(args.contains(major == 2 ? "dummy" : "greedy"));
            QVERIFY(args.contains("--no-debug-info") && args.contains("--no-assets") && args.contains("--keep-broken-res"));
            QCOMPARE(args.last(), "3");
            for (auto box : boxes) {
                if (box->text().startsWith("Decode manifest")) {
                    box->setChecked(true);
                }
            }
            args = dialog.options().decodeArguments;
            QVERIFY(args.contains("--only-manifest"));
            QVERIFY(!args.contains("--keep-broken-res") && !args.contains("--res-resolve-mode"));
        }
    }

    void tearDownPendingUpdate()
    {
        using Tool = ToolDownloadWorker;
        for (int i = 0; i < 3; ++i) {
            ToolDownloadDialog dialog({Tool::Apktool}, nullptr, {{Tool::Apktool, {"3.0.0", {}, {}}}});
            // Destroy the dialog before its worker has delivered a result.
        }
    }

    void retryToolUpdate()
    {
        using Tool = ToolDownloadWorker;
        QSettings().setValue("apktool_jar", "previous.jar");
        ToolDownloadDialog dialog({Tool::Apktool, Tool::Jadx}, nullptr,
            {{Tool::Apktool, {"3.0.0", {}, {}}}, {Tool::Jadx, {"1.5.0", {}, {}}}});
        dialog.show();
        QPushButton *retry = nullptr, *skip = nullptr;
        for (auto button : dialog.findChildren<QPushButton *>()) {
            if (button->text() == "Retry") {
                retry = button;
            } else if (button->text() == "Skip and continue") {
                skip = button;
            }
        }
        QVERIFY(retry && skip);
        QTRY_VERIFY(retry->isVisible() && skip->isVisible());
        retry->click();
        QTRY_VERIFY(retry->isVisible() && skip->isVisible());
        skip->click();
        QTRY_VERIFY(retry->isVisible() && !skip->isVisible());
        QCOMPARE(QSettings().value("apktool_jar").toString(), "previous.jar");
        QVERIFY(!dialog.wasSuccessful());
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

    void signedBuildOptions()
    {
        QTemporaryDir project;
        QVERIFY(QDir(project.path()).mkdir("dist"));
        const auto base = QDir(project.path()).dirName() + "-signed";
        writeFile(project.filePath("dist/" + base + ".apk"), "previous");
        BuildDialog dialog(project.path(), 3, nullptr, BuildMode::Sign);
        auto buttons = dialog.findChild<QDialogButtonBox *>();
        auto confirm = buttons->buttons().first();
        for (auto button : buttons->buttons()) {
            if (buttons->buttonRole(button) == QDialogButtonBox::AcceptRole) confirm = button;
        }
        QCOMPARE(confirm->text(), "Build and sign");
        QVERIFY(confirm->isEnabled());
        bool preview = false;
        for (auto label : dialog.findChildren<QLabel *>()) {
            if (label->text().endsWith(base + "-2.apk")) preview = true;
        }
        QVERIFY(preview);
        auto copy = dialog.findChild<QToolButton *>("CopyOutput");
        QVERIFY(copy && copy->isEnabled());
        if (QApplication::platformName() == "offscreen") {
            dialog.show();
            copy->click();
            QCOMPARE(QApplication::clipboard()->text(), dialog.findChild<QLabel *>("OutputPath")->text());
            copy->click();
            QCOMPARE(dialog.findChildren<QFrame *>("CopyNotice").size(), 1);
        }
        auto extra = dialog.findChild<QLineEdit *>();
        extra->setText("--output out.apk");
        QVERIFY(!confirm->isEnabled());
        QVERIFY(!copy->isEnabled());
        extra->clear();
        QVERIFY(confirm->isEnabled());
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
        auto java = dialog.findChild<QCheckBox *>("JavaSources");
        auto jadx = dialog.findChild<QLineEdit *>("JadxArguments");
        auto snapshot = dialog.findChild<QCheckBox *>("Snapshot");
        QVERIFY(java && jadx && snapshot);
        QVERIFY(!jadx->isEnabled());
        java->setChecked(true);
        QVERIFY(jadx->isEnabled());
        dialog.findChild<QCheckBox *>("Deobfuscate")->setChecked(true);
        dialog.findChild<QCheckBox *>("ShowBadCode")->setChecked(true);
        jadx->setText("--deobf --class \"a b\"");
        QCOMPARE(dialog.options().jadxArguments, QStringList({"--deobf", "--class", "a b", "--show-bad-code"}));
        java->setChecked(false);
        QVERIFY(dialog.options().jadxArguments.isEmpty());
        snapshot->setChecked(true);
        QVERIFY(dialog.options().snapshot);
        dialog.findChild<QLineEdit *>("OutputFolder")->setText(temp.path());
        QVERIFY(!dialog.options().snapshot);
        QVERIFY(!snapshot->isEnabled());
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
        invoke("Peek definition");
        QTRY_VERIFY(window.findChild<QWidget *>("PeekDefinition"));
        auto peek = window.findChild<QWidget *>("PeekDefinition");
        QVERIFY(peek);
        QVERIFY(peek->findChild<QPlainTextEdit *>()->toPlainText().contains("foo()V"));
        QVERIFY(!window.findTabWidget(target));
        peek->close();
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

    void editorFoldsMarksAndCursors()
    {
        QTemporaryDir folder;
        const auto path = folder.filePath("Main.smali");
        writeFile(path, ".class LMain;\n.method f()V\n.locals 1\nconst-string v0, \"(\"\nreturn-void\n.end method\n");
        SourceCodeEdit editor;
        QVERIFY(editor.open(path));
        editor.resize(680, 410);
        editor.show();
        editor.gotoLine(2);
        editor.toggleFold();
        QVERIFY(!editor.document()->findBlockByNumber(2).isVisible());
        QVERIFY(editor.document()->findBlockByNumber(6).isVisible());
        QVERIFY(!editor.document()->isModified());
        editor.gotoLine(4);
        QVERIFY(editor.textCursor().block().isVisible());
        editor.toggleBookmark();
        editor.gotoLine(1);
        editor.nextBookmark(false);
        QCOMPARE(editor.textCursor().blockNumber(), 3);
        SourceCodeEdit reopened;
        QVERIFY(reopened.open(path));
        reopened.nextBookmark(true);
        QCOMPARE(reopened.textCursor().blockNumber(), 3);
        auto cursor = editor.textCursor();
        cursor.setPosition(editor.document()->findBlockByNumber(1).position() + 9);
        editor.setTextCursor(cursor);
        QVERIFY(editor.extraSelections().size() >= 3);
        editor.setMapVisible(true);
        auto map = editor.findChild<QWidget *>("Minimap");
        QVERIFY(map && map->isVisible());
        QTest::mouseClick(map, Qt::LeftButton, {}, QPoint(15, map->height() - 2));
        QCOMPARE(editor.textCursor().blockNumber(), editor.blockCount() - 1);
        editor.setPlainText("one one one");
        editor.selectNextOccurrence();
        editor.selectNextOccurrence();
        editor.selectNextOccurrence();
        QCOMPARE(editor.cursorCount(), 3);
        QTest::keyClicks(&editor, "xy");
        QCOMPARE(editor.toPlainText(), "xy xy xy");
        QTest::keyClick(&editor, Qt::Key_Escape);
        QCOMPARE(editor.cursorCount(), 1);
        editor.undo();
        QCOMPARE(editor.toPlainText(), "x x x");
        editor.undo();
        QCOMPARE(editor.toPlainText(), "one one one");
        editor.setPlainText("a\nb\nc");
        editor.addCursor(1);
        editor.addCursor(1);
        QCOMPARE(editor.cursorCount(), 3);
        QTest::keyClicks(&editor, "X");
        QCOMPARE(editor.toPlainText(), "Xa\nXb\nXc");
        QTest::keyClick(&editor, Qt::Key_Escape);
        editor.setPlainText("xxx");
        auto first = editor.textCursor();
        first.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        editor.setTextCursor(first);
        editor.selectNextOccurrence();
        editor.selectNextOccurrence();
        QTest::keyClicks(&editor, "ab");
        QCOMPARE(editor.toPlainText(), "ababab");
        QTest::keyClick(&editor, Qt::Key_Backspace);
        QCOMPARE(editor.toPlainText(), "aaa");
    }

    void splitOutlineAndProblems()
    {
        QTemporaryDir folder;
        const auto path = folder.filePath("Main.smali");
        writeFile(path, ".class LMain;\n.method run()V\n.locals 0\nreturn-void\n.end method\n");
        const auto xml = folder.filePath("test.xml");
        writeFile(xml, "<root/>");
        writeFile(folder.filePath("binary.xml"), QByteArray::fromHex("030008000000"));
        MainWindow window({});
        window.show();
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, folder.path())));
        window.openFile(path);
        const auto trigger = [&window](const QString &text) {
            for (auto action : window.findChildren<QAction *>()) {
                if (action->text() == text && action->isEnabled()) {
                    action->trigger();
                    return true;
                }
            }
            return false;
        };
        auto dock = window.findChild<QDockWidget *>("OutlineDock");
        dock->show();
        auto outline = dock->findChild<QListWidget *>();
        QTRY_COMPARE(outline->count(), 2);
        QVERIFY(trigger("Split right"));
        auto other = window.findChild<SourceCodeEdit *>("SplitEditor");
        auto main = qobject_cast<SourceCodeEdit *>(window.findTabWidget(path));
        QVERIFY(other && main);
        QCOMPARE(main->document(), other->document());
        other->gotoLine(3);
        other->insertPlainText("# edited\n");
        QVERIFY(main->toPlainText().contains("# edited"));
        main->undo();
        QVERIFY(!other->toPlainText().contains("# edited"));
        window.openFile(xml);
        QCOMPARE(other->filePath(), path);
        QVERIFY(trigger("Close split"));
        QVERIFY(!window.findChild<SourceCodeEdit *>("SplitEditor"));
        auto problems = window.findChild<QDockWidget *>("ProblemsDock");
        problems->show();
        auto tree = problems->findChild<QTreeWidget *>();
        QTRY_COMPARE(tree->headerItem()->text(0), "Problems (0)");
        auto editor = qobject_cast<SourceCodeEdit *>(window.findTabWidget(xml));
        QCOMPARE(window.findTabWidget(QDir::toNativeSeparators(xml)), editor);
        editor->setPlainText("<bad>");
        QTRY_COMPARE(tree->headerItem()->text(0), "Problems (1)");
        QCOMPARE(tree->topLevelItem(0)->text(1), "test.xml");
        auto filter = problems->findChild<QLineEdit *>("ProblemFilter");
        auto state = problems->findChild<QLabel *>("ProblemStatus");
        QVERIFY(filter && state);
        filter->setText("other-file");
        QVERIFY(state->isVisible());
        QVERIFY(state->text().contains("No matching"));
        filter->setText("TEST.XML");
        QVERIFY(tree->isVisible());
        QVERIFY(!tree->topLevelItem(0)->isHidden());
        filter->clear();
        problems->hide();
        editor->setPlainText("<ok/>");
        QTRY_VERIFY(problems->toggleViewAction()->toolTip().contains("(0)"));
        problems->show();
        QTRY_COMPARE(tree->headerItem()->text(0), "Problems (0)");
    }

    void fileConflictsAndReplacement()
    {
        QTemporaryDir project;
        const auto open = project.filePath("a.txt");
        const auto closed = project.filePath("b.txt");
        writeFile(open, "initial");
        writeFile(closed, "\xef\xbb\xbf" "example\r\nexample\n");
        MainWindow window({});
        window.openFile(open);
        auto edit = qobject_cast<SourceCodeEdit *>(window.findTabWidget(open));
        writeFile(open, "example");
        QTRY_COMPARE(edit->toPlainText(), "example");
        edit->insertPlainText("example ");
        const auto before = edit->toPlainText();
        FindInFilesDialog search(&window);
        search.setSearchRoot(project.path());
        search.showReplacement();
        const auto fields = search.findChildren<QLineEdit *>();
        fields.first()->setText("example");
        fields.last()->setText("changed");
        QVERIFY(QMetaObject::invokeMethod(&search, "handleSearch"));
        auto view = search.findChild<QTreeView *>();
        auto model = view->model();
        QTRY_COMPARE(model->rowCount(), 2);
        const auto first = model->index(0, 0);
        QCOMPARE(model->rowCount(first), 2);
        view->setCurrentIndex(model->index(0, 0, first));
        auto preview = search.findChild<QTextEdit *>();
        QVERIFY(preview->toPlainText().contains("changed changed"));
        model->setData(model->index(1, 0, first), Qt::Unchecked, Qt::CheckStateRole);
        QVERIFY(preview->toPlainText().contains("changed example"));
        QCOMPARE(first.data(Qt::CheckStateRole).toInt(), int(Qt::PartiallyChecked));
        model->setData(first, Qt::Checked, Qt::CheckStateRole);
        model->setData(model->index(0, 0, model->index(1, 0)), Qt::Unchecked, Qt::CheckStateRole);
        answer(QMessageBox::Yes);
        for (auto button : search.findChildren<QPushButton *>()) {
            if (button->text() == "Replace checked") {
                button->click();
            }
        }
        QCOMPARE(edit->toPlainText(), "changed changed");
        edit->undo();
        QCOMPARE(edit->toPlainText(), before);
        QFile disk(closed);
        QVERIFY(disk.open(QIODevice::ReadOnly));
        QCOMPARE(disk.readAll(), QByteArray("\xef\xbb\xbf" "example\r\nchanged\n"));
        writeFile(open, "external");
        QTest::qWait(400);
        QCOMPARE(edit->toPlainText(), before);
        answer(QMessageBox::Cancel);
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionSave"));
        QVERIFY(edit->document()->isModified());
        QFile saved(open);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), "external");
    }

    void projectFileOperations()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
        MainWindow window({});
        window.show();
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, project.path())));
        auto tree = window.findChild<QDockWidget *>("ProjectsDock")->findChild<QTreeWidget *>();
        const auto previous = project.filePath("example.txt");
        const auto next = project.filePath("renamed.txt");
        auto name = [&window](const QString &text) {
            QTimer::singleShot(0, &window, [text] {
                auto input = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
                QVERIFY(input);
                input->setTextValue(text);
                input->accept();
            });
        };
        for (auto action : window.findChildren<QAction *>()) {
            if (action->text() == "New file...") {
                name("example.txt");
                action->trigger();
                break;
            }
        }
        auto edit = qobject_cast<SourceCodeEdit *>(window.findTabWidget(previous));
        QVERIFY(edit);
        edit->insertPlainText("hello");
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionSave"));
        auto choose = [&](const QString &command) {
            auto item = tree->currentItem();
            QVERIFY(item && item->parent());
            tree->expandItem(item->parent());
            tree->scrollToItem(item);
            const auto point = tree->visualItemRect(item).center();
            bool triggered = false;
            QTimer::singleShot(0, &window, [&] {
                auto menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
                QVERIFY(menu);
                menu->close();
                for (auto action : menu->actions()) {
                    if (action->text() == command) {
                        triggered = true;
                        if (command.startsWith("Rename")) {
                            name("renamed.txt");
                        } else {
                            answer(QMessageBox::Cancel);
                        }
                        action->trigger();
                        break;
                    }
                }
            });
            QVERIFY(QMetaObject::invokeMethod(&window, "handleTreeContextMenu", Q_ARG(QPoint, point)));
            QVERIFY(triggered);
        };
        choose("Rename file...");
        QVERIFY(!QFileInfo::exists(previous));
        QVERIFY(!window.findTabWidget(previous));
        auto renamed = qobject_cast<SourceCodeEdit *>(window.findTabWidget(next));
        QVERIFY(renamed);
        QCOMPARE(renamed->toPlainText(), "hello");
        choose("Move file to trash...");
        QVERIFY(QFileInfo::exists(next));
        QCOMPARE(window.findTabWidget(next), renamed);
    }

    void terminalSession()
    {
        QTemporaryDir project;
        MainWindow window({});
        window.show();
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, project.path())));
        auto dock = window.findChild<QDockWidget *>("TerminalDock");
        dock->show();
        auto line = dock->findChild<QLineEdit *>();
        auto output = dock->findChild<QPlainTextEdit *>();
#ifdef Q_OS_WIN
        line->setText("set APKSTUDIO_CHECK=retained");
        QTest::keyClick(line, Qt::Key_Return);
        line->setText("echo shell-%APKSTUDIO_CHECK%");
#else
        line->setText("APKSTUDIO_CHECK=retained");
        QTest::keyClick(line, Qt::Key_Return);
        line->setText("echo shell-$APKSTUDIO_CHECK");
#endif
        QTest::keyClick(line, Qt::Key_Return);
        QTRY_VERIFY(output->toPlainText().contains("shell-retained"));
        QTest::keyClick(line, Qt::Key_Up);
        QVERIFY(line->text().startsWith("echo"));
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
        auto results = dialog.findChild<QTreeView *>();
        auto model = results->model();
        QTRY_COMPARE(model->rowCount(), 1);
        QCOMPARE(model->rowCount(model->index(0, 0)), 2);
        emit results->activated(model->index(1, 0, model->index(0, 0)));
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

    void taskStatusSurvivesHiddenConsole()
    {
        QTemporaryDir project;
        QVERIFY(project.isValid());
        writeFile(project.filePath("apktool.yml"), "version: 3");
        MainWindow window({});
        window.resize(800, 590);
        window.show();
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, project.path())));
        auto build = window.findChild<QToolButton *>("BuildButton");
        auto console = window.findChild<QDockWidget *>("ConsoleDock");
        auto link = window.statusBar()->findChild<QToolButton *>("TaskLink");
        auto stop = window.statusBar()->findChild<QToolButton *>("TaskCancel");
        QVERIFY(console && link && stop && build);
        QTRY_VERIFY(build->isVisible());
        QVERIFY(!link->isVisible());
        QTimer::singleShot(0, &window, [] {
            auto dialog = qobject_cast<BuildDialog *>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->accept();
        });
        build->click();
        // Check before the event loop processes even a very short worker's finish.
        QVERIFY(link->isVisible());
        QVERIFY(stop->isEnabled());
        QVERIFY(!build->isEnabled());
        console->hide();
        window.statusBar()->showMessage("Editor message");
        QVERIFY(link->isVisible() && stop->isVisible());
        link->click();
        QVERIFY(console->isVisible());
        QVERIFY(console->findChild<QProgressBar *>()->isVisible());
        stop->click();
        QVERIFY(!stop->isEnabled());
        QTRY_VERIFY_WITH_TIMEOUT(!link->isVisible(), 10000);
        QVERIFY(build->isEnabled());
        QVERIFY(!console->findChild<QProgressBar *>()->isVisible());
    }

    void shortImportDialogKeepsActionsVisible()
    {
        ApkDecompileDialog dialog(temp.filePath("app.apk"), nullptr, 3);
        dialog.show();
        dialog.findChild<QToolButton *>()->click();
        dialog.findChild<QCheckBox *>("JavaSources")->setChecked(true);
        dialog.resize(620, 400);
        auto area = dialog.findChild<QScrollArea *>();
        auto buttons = dialog.findChild<QDialogButtonBox *>();
        QVERIFY(area && buttons);
        QTRY_VERIFY(area->verticalScrollBar()->maximum() > 0);
        QVERIFY(dialog.rect().contains(buttons->geometry()));
        QVERIFY(area->geometry().bottom() < buttons->geometry().top());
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
        auto tree = window.findChild<QDockWidget *>("ProjectsDock")->findChild<QTreeWidget *>();
        QCOMPARE(tree->topLevelItemCount(), 2);
        tree->setCurrentItem(tree->topLevelItem(1)->child(0));
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionFindInFiles"));
        auto dialog = window.findChild<FindInFilesDialog *>();
        QVERIFY(dialog);
        dialog->findChild<QLineEdit *>()->setText("match");
        QVERIFY(QMetaObject::invokeMethod(dialog, "handleSearch"));
        auto model = dialog->findChild<QTreeView *>()->model();
        QTRY_COMPARE(model->rowCount(), 1);
        auto group = model->index(0, 0);
        QCOMPARE(model->rowCount(group), 1);
        QVERIFY(group.data().toString().startsWith("one.txt"));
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
        QTRY_VERIFY(src->isExpanded());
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
        choose("src");
        picker->click();
        QCOMPARE(tree->currentItem(), src);
        choose(":1");
        picker->click();
        QCOMPARE(qobject_cast<SourceCodeEdit *>(window.findTabWidget(path))->textCursor().blockNumber(), 0);
        auto crumb = window.findChild<QWidget *>("Breadcrumb");
        QVERIFY(crumb);
        for (auto segment : crumb->findChildren<QToolButton *>()) {
            if (segment->toolTip() == "Reveal " + QDir::toNativeSeparators(project.path()) + " in project"
                    && segment->isVisible()) segment->click();
        }
        QCOMPARE(tree->currentItem(), tree->topLevelItem(0));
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
        QVERIFY(tabs->tabText(0).endsWith("●"));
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

    void previewAndHistory()
    {
        QTemporaryDir project;
        const auto first = project.filePath("a.txt");
        const auto second = project.filePath("b.txt");
        writeFile(first, "first");
        writeFile(second, "second");
        MainWindow window({});
        window.show();
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, project.path())));
        auto tree = window.findChild<QDockWidget *>("ProjectsDock")->findChild<QTreeWidget *>();
        auto tabs = window.findChild<QTabWidget *>("Editors");
        auto root = tree->topLevelItem(0);
        emit tree->itemClicked(root->child(0), 0);
        QVERIFY(tabs->tabText(0).contains("Preview"));
        emit tree->itemClicked(root->child(1), 0);
        QCOMPARE(tabs->count(), 1);
        QVERIFY(!window.findTabWidget(first));
        auto editor = qobject_cast<SourceCodeEdit *>(window.findTabWidget(second));
        QVERIFY(editor);
        editor->insertPlainText("x");
        QVERIFY(!tabs->tabText(0).contains("Preview"));
        emit tree->itemClicked(root->child(0), 0);
        QCOMPARE(tabs->count(), 2);
        window.openFile(first);
        QVERIFY(!tabs->tabText(1).contains("Preview"));
        window.openFile(second);
        const auto invoke = [&window](const QString &name) {
            for (auto action : window.findChildren<QAction *>()) {
                if (action->text() == name && action->isEnabled()) {
                    action->trigger();
                    return true;
                }
            }
            return false;
        };
        QVERIFY(invoke("Go back"));
        QCOMPARE(tabs->currentWidget(), window.findTabWidget(first));
        QVERIFY(invoke("Go forward"));
        QCOMPARE(tabs->currentWidget(), editor);
        QTest::mouseClick(tabs->tabBar(), Qt::MiddleButton, {}, tabs->tabBar()->tabRect(1).center());
        QCOMPARE(tabs->count(), 1);
        QVERIFY(invoke("Reopen closed tab"));
        QCOMPARE(tabs->count(), 2);
        QVERIFY(invoke("Focus mode"));
        QVERIFY(tree->isHidden() || !tree->isVisible());
        QVERIFY(invoke("Focus mode"));
        QTRY_VERIFY(tree->isVisible());
    }

    void restoreNestedWorkspace()
    {
        QTemporaryDir project;
        QVERIFY(QDir(project.path()).mkpath("src/sub"));
        const auto path = project.filePath("src/sub/Test.smali");
        writeFile(path, ".class LTest;\n.method static run()V\n.locals 0\nreturn-void\n.end method\n");
        {
            MainWindow w({});
            w.show();
            QVERIFY(QMetaObject::invokeMethod(&w, "openProject", Q_ARG(QString, project.path())));
            auto tree = w.findChild<QDockWidget *>("ProjectsDock")->findChild<QTreeWidget *>();
            auto src = tree->topLevelItem(0)->child(0);
            QCOMPARE(src->childCount(), 0);
            src->setExpanded(true);
            QCOMPARE(src->childCount(), 1);
            src->child(0)->setExpanded(true);
            w.openFile(path);
            auto editor = qobject_cast<SourceCodeEdit *>(w.findTabWidget(path));
            editor->gotoLine(2);
            editor->toggleFold();
            for (auto action : w.findChildren<QAction *>()) {
                if (action->text() == "Split below") action->trigger();
            }
            QVERIFY(w.findChild<SourceCodeEdit *>("SplitEditor"));
            QVERIFY(w.close());
        }
        MainWindow restored({});
        restored.show();
        QTRY_VERIFY(restored.findTabWidget(path));
        auto editor = qobject_cast<SourceCodeEdit *>(restored.findTabWidget(path));
        QCOMPARE(editor->textCursor().blockNumber(), 1);
        QVERIFY(!editor->document()->findBlockByNumber(2).isVisible());
        auto split = restored.findChild<SourceCodeEdit *>("SplitEditor");
        QVERIFY(split);
        QCOMPARE(split->document(), editor->document());
        auto tree = restored.findChild<QDockWidget *>("ProjectsDock")->findChild<QTreeWidget *>();
        QVERIFY(tree->topLevelItem(0)->child(0)->child(0)->isExpanded());
    }

    void selectionAndQuickFix()
    {
        QTemporaryDir folder;
        const auto path = folder.filePath("Broken.smali");
        writeFile(path, ".class LTest;\n.method static run()V\n.locals 0\nreturn-void\n");
        SourceCodeEdit editor;
        QVERIFY(editor.open(path));
        editor.gotoLine(2);
        QCOMPARE(editor.diagnostics().size(), 1);
        QTimer::singleShot(0, &editor, [] {
            auto menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu);
            menu->setActiveAction(menu->actions().first());
            QTest::keyClick(menu, Qt::Key_Return);
        });
        editor.quickFix();
        QVERIFY(editor.toPlainText().contains(".end method"));
        QVERIFY(editor.diagnostics().isEmpty());
        editor.undo();
        QVERIFY(!editor.toPlainText().contains(".end method"));
        editor.setPlainText("name(a + b)");
        auto c = editor.textCursor();
        c.setPosition(5);
        editor.setTextCursor(c);
        editor.smartSelect(false);
        QCOMPARE(editor.textCursor().selectedText(), "a");
        editor.smartSelect(false);
        QCOMPARE(editor.textCursor().selectedText(), "a + b");
        editor.smartSelect(true);
        QCOMPARE(editor.textCursor().selectedText(), "a");
        editor.zoomEditor(2);
        editor.zoomEditor(0);
        QCOMPARE(editor.font().pointSize(), Studio::editorFont().pointSize());
    }

    void liveSearchAndToolbar()
    {
        QTemporaryDir project;
        const auto path = project.filePath("source.txt");
        writeFile(project.filePath("apktool.yml"), "version: 3");
        writeFile(path, QByteArray("obsolete\n").repeated(5000) + "needle");
        MainWindow window({});
        window.show();
        QVERIFY(QMetaObject::invokeMethod(&window, "openProject", Q_ARG(QString, project.path())));
        auto build = window.findChild<QToolButton *>("BuildButton");
        auto device = window.findChild<QToolButton *>("DeviceTarget");
        QVERIFY(device && device->menu() && device->popupMode() == QToolButton::InstantPopup);
        QVERIFY(build && build->menu() && build->isEnabled());
        QCOMPARE(build->text(), "Build");
        QCOMPARE(build->menu()->actions().first()->text(), "Build APK");
        QVERIFY(!build->icon().isNull());
        QVERIFY(build->sizeHint().width() >= build->fontMetrics().horizontalAdvance("Build") + 60);
        QSignalSpy opened(build->menu(), &QMenu::aboutToShow);
        QSignalSpy triggered(build->defaultAction(), &QAction::triggered);
        auto clickBuild = [build](int fromRight) {
            QTimer::singleShot(15, build, [] {
                if (auto menu = QApplication::activePopupWidget()) menu->close();
                if (auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) dialog->reject();
            });
            QTest::mouseClick(build, Qt::LeftButton, {}, QPoint(build->width() - fromRight, build->height() / 2));
            QTRY_VERIFY(!build->menu()->isVisible());
        };
        clickBuild(14);
        QCOMPARE(opened.size(), 1);
        clickBuild(26);
        QCOMPARE(opened.size(), 2);
        QCOMPARE(triggered.size(), 0);
        clickBuild(35);
        QCOMPARE(triggered.size(), 1);
        QVERIFY(QMetaObject::invokeMethod(&window, "handleActionFindInFiles"));
        auto panel = window.findChild<FindInFilesDialog *>();
        auto query = panel->findChild<QLineEdit *>();
        query->setText("obsolete");
        QVERIFY(QMetaObject::invokeMethod(panel, "handleSearch"));
        query->setText("needle");
        auto tree = panel->findChild<QTreeView *>();
        auto model = tree->model();
        QTRY_COMPARE(model->rowCount(), 1);
        auto group = model->index(0, 0);
        QCOMPARE(model->rowCount(group), 1);
        auto hit = model->index(0, 0, group);
        QCOMPARE(hit.data(Qt::UserRole).value<SearchMatch>().lineNumber, 5001);
        tree->setCurrentIndex(hit);
        auto edit = qobject_cast<SourceCodeEdit *>(window.findTabWidget(path));
        QVERIFY(edit);
        QCOMPARE(edit->textCursor().selectedText(), "needle");
        emit tree->activated(hit);
        QVERIFY(!window.findChild<QTabWidget *>("Editors")->tabText(0).contains("Preview"));
    }

    void dragTabToSplit()
    {
        QTemporaryDir project;
        const auto path = project.filePath("editor.txt");
        writeFile(path, "left and right");
        MainWindow window({});
        window.show();
        window.openFile(path);
        auto tabs = window.findChild<QTabWidget *>("Editors");
        auto bar = tabs->tabBar();
        auto page = tabs->currentWidget();
        QTRY_VERIFY(page->isVisible());
        const auto target = bar->mapFromGlobal(page->mapToGlobal(QPoint(12, page->height() / 2)));
        QTest::mousePress(bar, Qt::LeftButton, {}, bar->tabRect(0).center());
        QTest::mouseMove(bar, target);
        QTest::mouseRelease(bar, Qt::LeftButton, {}, target);
        QTRY_VERIFY(window.findChild<SourceCodeEdit *>("SplitEditor"));
        auto split = window.findChild<SourceCodeEdit *>("SplitEditor");
        QCOMPARE(split->document(), qobject_cast<SourceCodeEdit *>(page)->document());
        QVERIFY(split->mapToGlobal(QPoint()).x() < page->mapToGlobal(QPoint()).x());
    }

    void pixelScrolling()
    {
        SourceCodeEdit edit;
        edit.setPlainText(QString("text\n").repeated(100));
        edit.show();
        const int start = edit.viewport()->geometry().top();
        for (int amount : {-7, 7}) {
            QWheelEvent wheel({}, {}, QPoint(0, amount), {}, Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
            QApplication::sendEvent(edit.viewport(), &wheel);
            QCOMPARE(edit.viewport()->geometry().top(), start + qMin(amount, 0));
        }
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
