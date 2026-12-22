#include "mainwindow.h"
#include "studio.h"
#include <QPushButton>
#include <QRegularExpression>
#include "sourcecodeedit.h"
#include "smalinavigationdialog.h"
#include "applicationproject.h"
#include <QDialogButtonBox>
#include <QDirIterator>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QStatusBar>
#include <QTemporaryDir>

void MainWindow::bindEditor(SourceCodeEdit *editor)
{
    editor->source()->resources = m_Index.resources.value(projectForFile(editor->filePath()));
    editor->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(editor, &QWidget::customContextMenuRequested, this, [this, editor](const QPoint &point) {
        const auto selected = editor->textCursor();
        const auto clicked = editor->cursorForPosition(point);
        if (!selected.hasSelection() || clicked.position() < selected.selectionStart() ||
            clicked.position() >= selected.selectionEnd())
            editor->setTextCursor(clicked);
        auto menu = editor->createStandardContextMenu();
        menu->addSeparator();
        menu->addAction(m_ActionBack);
        if (editor->filePath().endsWith(".smali"))
            menu->addActions(m_SmaliActions);
        menu->addSeparator();
        menu->addAction(m_SwitchSource);
        menu->addActions(m_ResourceActions);
        menu->addAction(m_LineNote);
        menu->exec(editor->viewport()->mapToGlobal(point));
        delete menu;
    });
}

void MainWindow::setupInsights(QMenu *edit, QMenu *navigate)
{
    navigate->addSeparator();
    m_SwitchSource = navigate->addAction(tr("Switch Java / Smali"), Qt::CTRL | Qt::ALT | Qt::Key_J, this,
                                         &MainWindow::switchSource);
    m_ResourceActions << navigate->addAction(tr("Go to resource"), this,
                                             [this] { showLocations(Location::Definition); });
    m_ResourceActions << navigate->addAction(tr("Find resource usages…"), this,
                                             [this] { showLocations(Location::References); });
    m_ResourceActions << navigate->addAction(tr("Related files…"), Qt::CTRL | Qt::ALT | Qt::Key_U, this,
                                             [this] { showLocations(Location::Related); });
    m_SmaliActions << navigate->addAction(tr("Class structure…"), this,
                                          [this] { showLocations(Location::Structure); });
    m_SmaliActions << edit->addAction(tr("Rename private member…"), Qt::SHIFT | Qt::Key_F6, this,
                                      &MainWindow::renameMember);
    m_LineNote = edit->addAction(tr("Edit line note…"), Qt::CTRL | Qt::ALT | Qt::Key_M, this, [this] {
        auto editor = activeEditor();
        if (!editor || editor->isReadOnly())
            return;
        const auto row = editor->textCursor().blockNumber();
        bool ok = false;
        const auto note = QInputDialog::getMultiLineText(
            this, tr("Line note"), tr("Line %1 · Leave empty to remove the note").arg(row + 1),
            editor->noteAt(row), &ok);
        if (ok)
            editor->setNote(row, note);
    });
    m_SwitchSource->setEnabled(false);
    m_LineNote->setEnabled(false);
    for (auto action : std::as_const(m_ResourceActions))
        action->setEnabled(false);
    for (auto action : std::as_const(m_SmaliActions))
        action->setEnabled(false);
}

namespace {
QString otherSource(const QString &root, const QString &path)
{
    if (root.isEmpty())
        return {};
    const auto relative = QDir(root).relativeFilePath(path);
    const auto stem = relative.section('/', 1).section('.', 0, -2);
    if (relative.startsWith("smali") && relative.endsWith(".smali")) {
        for (const auto &name : {stem, stem.section('$', 0, 0)}) {
            const auto file = root + "/sources/" + name + ".java";
            if (QFileInfo(file).isFile())
                return file;
        }
    } else if (relative.startsWith("sources/") && relative.endsWith(".java")) {
        const auto dirs = QDir(root).entryList({"smali", "smali_classes*"}, QDir::Dirs | QDir::NoSymLinks);
        for (const auto &folder : dirs) {
            const auto file = root + '/' + folder + '/' + stem + ".smali";
            if (QFileInfo(file).isFile())
                return file;
        }
    }
    return {};
}
} // namespace

void MainWindow::switchSource()
{
    auto editor = activeEditor();
    if (!editor)
        return;
    const auto path = editor->filePath();
    const auto root = projectForFile(path);
    const bool toJava = path.endsWith(".smali");
    const auto original = editor->toPlainText();
    const auto origin = editor->textCursor();
    const auto line = origin.blockNumber() + 1;
    const auto go = [this, toJava, line, original, origin, path](const QString &file,
                                                                 std::shared_ptr<QTemporaryDir> temporary = {}) {
        if (!origin.isNull())
            remember(origin);
        openFile(file);
        auto target = qobject_cast<SourceCodeEdit *>(findTabWidget(file));
        if (!target)
            return;
        if (temporary) {
            target->setProperty("ephemeral", true);
            target->setProperty("smaliPath", path);
            target->setReadOnly(true);
            target->setProperty("snapshot", original);
            updateTab(target);
            connect(target, &QObject::destroyed, this, [temporary] {});
            handleTabChanged(m_TabEditors->currentIndex());
        }
        const auto other = target->toPlainText();
        const int dest = toJava ? Insight::counterpart(original, other, line, true)
                                : Insight::counterpart(other, original, line, false);
        target->gotoLine(dest);
        if (dest == 1)
            statusBar()->showMessage(tr("Opened the class. No unique method match."), 4000);
    };
    auto file = editor->source()->property("smaliPath").toString();
    if (file.isEmpty())
        file = otherSource(root, path);
    if (!file.isEmpty())
        return go(file);
    if (!toJava) {
        statusBar()->showMessage(tr("No matching Smali class in the project."), 5000);
        return;
    }
    for (int i = 0; i < m_TabEditors->count(); ++i) {
        auto preview = qobject_cast<SourceCodeEdit *>(m_TabEditors->widget(i));
        if (preview && preview->property("smaliPath").toString() == path &&
            preview->property("snapshot").toString() == original)
            return go(preview->filePath());
    }
    const auto tool = ProcessUtils::jadxExe();
    if (tool.isEmpty()) {
        QMessageBox::information(this, tr("Java preview"), tr("Configure the Java decompiler in Settings first."));
        return;
    }
    auto temporary = std::make_shared<QTemporaryDir>();
    auto output = std::make_shared<QString>();
    startTask(
        tr("Generating Java preview…"), {},
        [temporary, tool, original, output](const ToolTask::Progress &) {
            if (!temporary->isValid())
                return false;
            QFile input(temporary->filePath("Preview.smali"));
            const auto bytes = original.toUtf8();
            if (!input.open(QIODevice::WriteOnly) || input.write(bytes) != bytes.size() || !input.flush())
                return false;
            input.close();
            const auto result =
                ProcessUtils::runCommand(tool, {"-r", "-d", temporary->path(), input.fileName()}, 90);
            QDirIterator files(temporary->filePath("sources"), {"*.java"}, QDir::Files | QDir::NoSymLinks,
                               QDirIterator::Subdirectories);
            if (result.code != 0 || !files.hasNext())
                return false;
            *output = files.next();
            return !files.hasNext();
        },
        [go, temporary, output](ToolTask::Result result) {
            if (result == ToolTask::Succeeded) {
                go(*output, temporary);
                return tr("Opened a read-only Java preview.");
            }
            return result == ToolTask::Cancelled ? tr("Java preview cancelled.")
                                                 : tr("Could not generate Java. Check the console.");
        });
}

void MainWindow::showLocations(Location kind)
{
    auto editor = activeEditor();
    if (!editor)
        return;
    const auto path = editor->filePath();
    const auto root = projectForFile(path);
    if (root.isEmpty() || !m_Index.resources.contains(root)) {
        statusBar()->showMessage(tr("Open a project and wait for file indexing to finish."), 5000);
        return;
    }
    const auto catalog = m_Index.resources.value(root);
    const auto cursor = editor->textCursor();
    const bool smali = path.endsWith(".smali");
    auto text = cursor.block().text();
    if (smali)
        text = Smali::maskLiterals(text);
    auto key = catalog.at(text, cursor.positionInBlock());
    QString own;
    if (path.startsWith(root + "/res/")) {
        const auto type = QFileInfo(path).dir().dirName().section('-', 0, 0);
        if (type != "values")
            own = "@" + type + "/" + QFileInfo(path).baseName();
    }
    if (key.isEmpty())
        key = own;
    if ((kind == Location::Definition || kind == Location::References) && key.isEmpty()) {
        statusBar()->showMessage(tr("Place the caret on a resource name or ID."), 5000);
        return;
    }
    const auto files = m_Index.files;
    auto buffers = smaliBuffers();
    for (int i = 0; i < m_TabEditors->count(); ++i) {
        const auto edit = qobject_cast<SourceCodeEdit *>(m_TabEditors->widget(i));
        if (edit && edit->document()->isModified())
            buffers[edit->filePath()] = edit->toPlainText();
    }
    const auto source = editor->toPlainText();
    const auto title = kind == Location::Definition   ? tr("Definitions of %1").arg(key)
                       : kind == Location::References ? tr("Usages of %1").arg(key)
                       : kind == Location::Structure  ? tr("Class structure")
                                                      : tr("Related files");
    Insight::Hits hits;
    const auto addResource = [&](const QString &ref) {
        for (const auto &entry : catalog.entries.value(ref)) {
            if (kind == Location::Related && entry.path == path)
                continue;
            hits.rows.append({entry.path, entry.line, ref + "    " + entry.value.left(120), 0, 0});
            if (kind == Location::Related && ref != own)
                break;
        }
    };
    const auto overview = m_Overview;
    const auto collect = [&](const ToolTask::Progress &) {
        if (kind == Location::References) {
            hits = Insight::uses(catalog, key, files, buffers);
        } else if (kind == Location::Structure) {
            const auto info = QFileInfo(path);
            const auto outer = info.completeBaseName().section('$', 0, 0);
            const auto prefix = info.absolutePath() + "/" + outer;
            for (const auto &file : files) {
                if (QThread::currentThread()->isInterruptionRequested())
                    return false;
                if (file != prefix + ".smali" && !(file.startsWith(prefix + '$') && file.endsWith(".smali")))
                    continue;
                auto body = buffers.value(file);
                if (!buffers.contains(file)) {
                    QFile input(file);
                    if (!input.open(QIODevice::ReadOnly)) {
                        hits.incomplete = true;
                        continue;
                    }
                    body = QString::fromUtf8(input.readAll());
                }
                hits.rows << Smali::symbols(file, body);
            }
            if (overview.root == root) {
                const auto owner = overview.owners.value(path);
                for (const auto &child : overview.children.values(owner))
                    if (overview.definitions.contains(child))
                        hits.rows << overview.definitions.value(child);
            }
        } else if (kind == Location::Related) {
            if (!own.isEmpty())
                hits = Insight::uses(catalog, own, files, buffers);
            const auto counterpart = otherSource(root, path);
            if (!counterpart.isEmpty())
                hits.rows.prepend({counterpart, 1, tr("Source counterpart"), 0, 0});
            const auto resources = catalog.related(source, smali);
            for (const auto &ref : resources)
                if (ref.startsWith("@layout/"))
                    addResource(ref);
            for (const auto &ref : resources)
                if (!ref.startsWith("@layout/") && ref != own)
                    addResource(ref);
            if (!own.isEmpty())
                addResource(own);
            if (smali || path.endsWith(".java")) {
                const auto manifest = root + "/AndroidManifest.xml";
                QFile input(manifest);
                auto xml = buffers.value(manifest);
                if (!buffers.contains(manifest) && files.contains(manifest) && input.open(QIODevice::ReadOnly))
                    xml = QString::fromUtf8(input.readAll());
                const auto name = QFileInfo(path).completeBaseName().section('$', 0, 0);
                const QRegularExpression activity("[.\"']" + QRegularExpression::escape(name) + "[\"']");
                int line = 0;
                for (const auto &row : xml.split('\n')) {
                    ++line;
                    if (row.contains(activity))
                        hits.rows.prepend({manifest, line, row.trimmed(), 0, 0});
                }
            }
        }
        return true;
    };
    if (kind == Location::Definition)
        addResource(key);
    else if (ToolTask::run(this, title, collect) != ToolTask::Succeeded)
        return;
    SearchMatch match{};
    if (kind == Location::Definition && hits.rows.size() == 1)
        match = hits.rows.first();
    else {
        SmaliNavigationDialog dialog(Smali::Lookup::References, this);
        dialog.showLocations(root, hits.incomplete ? tr("%1 (partial results)").arg(title) : title, hits);
        if (dialog.exec() != QDialog::Accepted)
            return;
        match = dialog.selectedMatch();
    }
    if (match.matchLength > 0) {
        if (!openMatch(match))
            statusBar()->showMessage(tr("The match changed. Run the search again."), 5000);
    } else if (!match.filePath.isEmpty()) {
        remember(cursor);
        openFile(match.filePath);
        if (auto target = qobject_cast<SourceCodeEdit *>(findTabWidget(match.filePath)))
            target->gotoLine(match.lineNumber);
    }
}

void MainWindow::renameMember()
{
    auto editor = activeEditor();
    if (!editor)
        return;
    const auto root = projectForFile(editor->filePath());
    const auto title = tr("Rename private member");
    if (root.isEmpty() || m_Task) {
        statusBar()->showMessage(tr("Open a project and finish any running task before renaming."), 5000);
        return;
    }
    const auto saved = [this, &root] {
        for (int i = 0; i < m_TabEditors->count(); ++i) {
            auto widget = m_TabEditors->widget(i);
            const auto path = m_TabEditors->tabToolTip(i);
            if (path.endsWith(".smali") && projectForFile(path) == root && tabModified(widget)) {
                QMessageBox::information(this, tr("Rename private member"),
                                         tr("Save your Smali edits before renaming."));
                return false;
            }
        }
        return true;
    };
    if (!saved())
        return;
    const auto cursor = editor->textCursor();
    const auto symbol = Smali::symbolAt(editor->toPlainText(), cursor.blockNumber() + 1, cursor.positionInBlock());
    if (!symbol.contains("->")) {
        statusBar()->showMessage(tr("Place the caret on a private method or field name."), 5000);
        return;
    }
    const auto old = symbol.section("->", 1).section('(', 0, 0).section(':', 0, 0);
    bool ok = false;
    const auto name =
        QInputDialog::getText(this, title, tr("New name for %1").arg(old), QLineEdit::Normal, old, &ok);
    if (!ok || old == name)
        return;
    Application::Plan plan;
    Insight::Hits hits;
    QString error;
    const auto result = ToolTask::run(this, tr("Checking Smali references…"), [&](const ToolTask::Progress &) {
        return Insight::rename(root, symbol, name, plan, hits, error);
    });
    if (result == ToolTask::Cancelled)
        return;
    if (result == ToolTask::Failed) {
        QMessageBox::warning(this, title, error);
        return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(title);
    dialog.resize(840, 450);
    auto layout = Studio::dialogLayout(&dialog);
    auto label = new QLabel(tr("%1 → %2    ·    Changes %3    ·    Files %4")
                                .arg(old, name)
                                .arg(hits.rows.size())
                                .arg(plan.changes.size()),
                            &dialog);
    label->setTextFormat(Qt::PlainText);
    layout->addWidget(label);
    auto rows = new QListWidget(&dialog);
    rows->setAccessibleName(tr("Changes to Smali declarations and references"));
    rows->setTextElideMode(Qt::ElideMiddle);
    rows->addItems(hits.descriptions);
    layout->addWidget(rows);
    auto detail = new QPlainTextEdit(&dialog);
    detail->setReadOnly(true);
    detail->setAccessibleName(tr("Before and after"));
    detail->setFont(Studio::editorFont());
    detail->setFixedHeight(detail->fontMetrics().lineSpacing() * 4 + 20);
    layout->addWidget(detail);
    connect(rows, &QListWidget::currentRowChanged, detail, [&, detail](int row) {
        if (row < 0 || row >= hits.rows.size())
            return;
        const auto &hit = hits.rows.at(row);
        auto after = hit.lineText;
        after.replace(hit.matchStart, old.size(), name);
        detail->setPlainText("- " + hit.lineText.trimmed() + "\n+ " + after.trimmed());
    });
    rows->setCurrentRow(0);
    auto warning = new QLabel(
        tr("Only Smali symbols will change. Check reflective calls, native code and generated Java separately. "
           "Applying replaces the previous project backup."),
        &dialog);
    warning->setWordWrap(true);
    layout->addWidget(warning);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel | QDialogButtonBox::Ok, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Rename"));
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted || !saved())
        return;
    if (!Application::apply({plan}, error)) {
        QMessageBox::warning(this, title, error);
        return;
    }
    m_CheckAll = true;
    checkDisk();
    invalidateOverview();
    statusBar()->showMessage(tr("Renamed %1 to %2 in %3 files.").arg(old, name).arg(plan.changes.size()), 5000);
}
