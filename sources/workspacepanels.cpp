#include "mainwindow.h"
#include "findinfilesdialog.h"
#include "sourcecodeedit.h"
#include "studio.h"
#include "terminal.h"
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QJsonDocument>
#include <QMenu>
#include <QPromise>
#include <QSettings>
#include <QThreadPool>
#include <QXmlStreamReader>

SourceCodeEdit *MainWindow::activeEditor() const
{
    return m_SplitActive && m_Split ? m_Split : qobject_cast<SourceCodeEdit *>(m_TabEditors->currentWidget());
}

void MainWindow::setupEditorActions(QMenu *edit, QMenu *navigate, QMenu *view)
{
    const auto command = [this](QMenu *menu, const QString &title, QKeySequence keys, auto function) {
        auto action = menu->addAction(title, keys, this, [this, function] {
            if (auto editor = activeEditor()) {
                function(editor);
            }
        });
        action->setEnabled(false);
        m_TextActions << action;
    };
    edit->addSeparator();
    edit->addAction(Studio::icon("find_replace"), tr("Replace in files..."), Qt::CTRL | Qt::SHIFT | Qt::Key_H, this, [this] {
        handleActionFindInFiles();
        if (m_FindInFilesDialog) {
            m_FindInFilesDialog->showReplacement();
        }
    });
    command(edit, tr("Select next occurrence"), Qt::CTRL | Qt::Key_D, [](auto e) { e->selectNextOccurrence(); });
    command(edit, tr("Add cursor above"), Qt::CTRL | Qt::ALT | Qt::Key_Up, [](auto e) { e->addCursor(-1); });
    command(edit, tr("Add cursor below"), Qt::CTRL | Qt::ALT | Qt::Key_Down, [](auto e) { e->addCursor(1); });
    navigate->addSeparator();
    command(navigate, tr("Toggle bookmark"), Qt::CTRL | Qt::Key_F2, [](auto e) { e->toggleBookmark(); });
    command(navigate, tr("Next bookmark"), Qt::Key_F2, [](auto e) { e->nextBookmark(false); });
    command(navigate, tr("Previous bookmark"), Qt::SHIFT | Qt::Key_F2, [](auto e) { e->nextBookmark(true); });
    view->addSeparator();
    command(view, tr("Split right"), Qt::CTRL | Qt::Key_Backslash, [this](auto) { splitEditor(Qt::Horizontal); });
    command(view, tr("Split below"), Qt::CTRL | Qt::SHIFT | Qt::Key_Backslash, [this](auto) { splitEditor(Qt::Vertical); });
    m_ClearSplit = view->addAction(tr("Close split"), this, &MainWindow::closeSplit);
    m_ClearSplit->setEnabled(false);
    command(view, tr("Toggle fold"), Qt::CTRL | Qt::SHIFT | Qt::Key_BracketLeft, [](auto e) { e->toggleFold(); });
    command(view, tr("Unfold all"), Qt::CTRL | Qt::SHIFT | Qt::Key_BracketRight, [](auto e) { e->unfoldAll(); });
    const auto toggle = [this, view](const QString &label, const QString &key, bool initial, auto setter) {
        auto action = view->addAction(label);
        action->setCheckable(true);
        action->setChecked(QSettings().value(key, initial).toBool());
        connect(action, &QAction::toggled, this, [this, key, setter](bool checked) {
            QSettings().setValue(key, checked);
            for (auto editor : findChildren<SourceCodeEdit *>()) {
                (editor->*setter)(checked);
            }
        });
    };
    toggle(tr("Indentation guides"), "editor_guides", true, &SourceCodeEdit::setGuidesVisible);
    toggle(tr("Minimap"), "editor_minimap", false, &SourceCodeEdit::setMapVisible);
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *widget) {
        if (m_Split && (widget == m_Split || widget == m_TabEditors->currentWidget())) {
            const bool secondary = widget == m_Split;
            if (m_SplitActive != secondary) {
                m_SplitActive = secondary;
                handleTabChanged(m_TabEditors->currentIndex());
            }
        }
    });
}

void MainWindow::splitEditor(Qt::Orientation orientation)
{
    auto edit = activeEditor();
    if (!edit) {
        return;
    }
    auto owner = edit->source();
    m_Splitter->setOrientation(orientation);
    if (m_Split && m_Split->source() == owner) {
        m_Split->setFocus();
        return;
    }
    if (m_Split) {
        closeSplit();
    }
    auto panel = new QWidget;
    auto layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto bar = new QHBoxLayout;
    bar->setContentsMargins(10, 4, 6, 4);
    auto title = new QLabel(panel);
    title->setTextFormat(Qt::PlainText);
    title->setToolTip(owner->filePath());
    const auto name = QFileInfo(owner->filePath()).fileName();
    const auto update = [title, name](bool dirty) { title->setText(name + (dirty ? " *" : "")); };
    update(owner->document()->isModified());
    connect(owner->document(), &QTextDocument::modificationChanged, title, update);
    bar->addWidget(title, 1);
    m_ClearSplit->setEnabled(true);
    m_ClearSplit->setIcon(Studio::icon("close"));
    bar->addWidget(Studio::button(m_ClearSplit, panel));
    layout->addLayout(bar);
    m_Split = new SourceCodeEdit(panel);
    m_Split->setObjectName("SplitEditor");
    m_Split->share(owner);
    connect(m_Split, &SourceCodeEdit::referencesRequested, this, [this](const QString &symbol) {
        navigateSmali(Smali::Lookup::References, symbol);
    });
    layout->addWidget(m_Split, 1);
    m_Splitter->addWidget(panel);
    m_Splitter->setSizes({1, 1});
    m_Split->setFocus();
    m_Split->centerCursor();
}

void MainWindow::closeSplit()
{
    if (m_Split) {
        auto panel = m_Split->parentWidget();
        m_Split = nullptr;
        m_SplitActive = false;
        m_ClearSplit->setEnabled(false);
        delete panel;
        handleTabChanged(m_TabEditors->currentIndex());
        if (auto edit = activeEditor()) {
            edit->setFocus();
        }
    }
}

void MainWindow::createPanels()
{
    const auto dock = [this](const QString &title, const QString &name, Qt::DockWidgetArea area, QWidget *content) {
        auto panel = new QDockWidget(title, this);
        panel->setObjectName(name);
        panel->setWidget(content);
        addDockWidget(area, panel);
        panel->hide();
        return panel;
    };
    auto body = new QWidget;
    auto layout = new QVBoxLayout(body);
    layout->setContentsMargins(6, 4, 6, 4);
    m_OutlineFilter = new QLineEdit(body);
    m_OutlineFilter->setPlaceholderText(tr("Filter symbols..."));
    m_OutlineFilter->setAccessibleName(tr("Filter document outline"));
    m_OutlineFilter->setClearButtonEnabled(true);
    layout->addWidget(m_OutlineFilter);
    m_Outline = new QListWidget(body);
    m_Outline->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_Outline->setTextElideMode(Qt::ElideMiddle);
    m_Outline->setAccessibleName(tr("Document outline"));
    layout->addWidget(m_Outline);
    m_DockOutline = dock(tr("Outline"), "OutlineDock", Qt::RightDockWidgetArea, body);
    connect(m_OutlineFilter, &QLineEdit::textChanged, this, &MainWindow::refreshOutline);
    connect(m_DockOutline, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (visible) {
            refreshOutline();
        }
    });
    const auto jump = [this](QListWidgetItem *item) {
        if (auto editor = activeEditor()) {
            editor->gotoLine(item->data(Qt::UserRole).toInt());
            editor->setFocus();
        }
    };
    connect(m_Outline, &QListWidget::itemClicked, this, jump);
    connect(m_Outline, &QListWidget::itemActivated, this, jump);

    m_Problems = new QTreeWidget;
    m_Problems->setAccessibleName(tr("Project problems"));
    m_Problems->setHeaderLabels({tr("Problem"), tr("File"), tr("Line")});
    m_Problems->setRootIsDecorated(false);
    m_Problems->setUniformRowHeights(true);
    m_Problems->setAlternatingRowColors(true);
    m_Problems->header()->setStretchLastSection(false);
    m_Problems->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_Problems->setColumnWidth(1, 270);
    m_Problems->setColumnWidth(2, 65);
    m_DockProblems = dock(tr("Problems"), "ProblemsDock", Qt::BottomDockWidgetArea, m_Problems);
    connect(m_Problems, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) {
        if (item->data(0, Qt::UserRole).canConvert<SearchMatch>()) {
            if (!openMatch(item->data(0, Qt::UserRole).value<SearchMatch>())) {
                refreshProblems();
            }
        }
    });
    m_ProblemDelay.setSingleShot(true);
    connect(&m_ProblemDelay, &QTimer::timeout, this, &MainWindow::refreshProblems);
    connect(m_DockProblems, &QDockWidget::visibilityChanged, this, [this](bool shown) {
        if (shown) {
            refreshProblems();
        } else {
            m_ProblemJob.cancel();
        }
    });
    connect(&m_ProblemJob, &QFutureWatcherBase::finished, this, [this] {
        if (m_ProblemJob.isCanceled() || !m_ProblemJob.future().resultCount()) {
            return;
        }
        m_Problems->clear();
        const auto issues = m_ProblemJob.result();
        const QDir root(activeProjectFolder());
        for (const auto &issue : issues) {
            const auto &at = issue.location;
            const QString path = root.relativeFilePath(at.filePath);
            auto row = new QTreeWidgetItem(m_Problems, {issue.message, path, QString::number(at.lineNumber)});
            row->setIcon(0, Studio::icon("error"));
            row->setData(0, Qt::UserRole, QVariant::fromValue(at));
            row->setToolTip(0, issue.message.toHtmlEscaped());
            row->setToolTip(1, at.filePath.toHtmlEscaped());
        }
        if (issues.isEmpty()) {
            new QTreeWidgetItem(m_Problems, {tr("No problems found in Smali, XML or JSON.")});
        }
        m_Problems->headerItem()->setText(0, tr("Problems (%1)").arg(issues.size()));
    });
    m_Terminal = new Terminal([this] { return activeProjectFolder(); });
    m_DockTerminal = dock(tr("Terminal"), "TerminalDock", Qt::BottomDockWidgetArea, m_Terminal);
    connect(m_DockTerminal, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (visible) {
            m_Terminal->focusInput();
        }
    });
    m_DiskDelay.setSingleShot(true);
    connect(&m_DiskDelay, &QTimer::timeout, this, &MainWindow::checkDisk);
    const auto changed = [this] { m_DiskDelay.start(250); };
    connect(&m_FileWatcher, &QFileSystemWatcher::fileChanged, this, changed);
    connect(&m_FileWatcher, &QFileSystemWatcher::directoryChanged, this, changed);
    connect(qApp, &QApplication::applicationStateChanged, this, [changed](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) {
            changed();
        }
    });
}

void MainWindow::refreshOutline()
{
    m_Outline->clear();
    auto edit = activeEditor();
    if (!edit || !m_DockOutline->isVisible()) {
        return;
    }
    const auto &symbols = edit->source()->outline();
    for (auto it = symbols.cbegin(); it != symbols.cend(); ++it) {
        if (it.value().contains(m_OutlineFilter->text(), Qt::CaseInsensitive)) {
            auto item = new QListWidgetItem(Studio::icon("code"), it.value(), m_Outline);
            item->setData(Qt::UserRole, it.key() + 1);
            item->setToolTip(tr("Line %1   %2").arg(it.key() + 1).arg(it.value().toHtmlEscaped()));
        }
    }
}

void MainWindow::scheduleProblems()
{
    if (m_DockProblems && m_DockProblems->isVisible()) {
        m_ProblemJob.cancel();
        m_ProblemDelay.start(650);
    }
}

void MainWindow::refreshProblems()
{
    m_ProblemDelay.stop();
    m_ProblemJob.cancel();
    if (!m_DockProblems->isVisible()) {
        return;
    }
    const auto root = activeProjectFolder();
    QHash<QString, QString> buffers;
    QStringList paths;
    const auto supported = [](const QString &path) {
        const auto suffix = QFileInfo(path).suffix().toLower();
        return suffix == "xml" || suffix == "json" || suffix == "smali";
    };
    if (!root.isEmpty()) {
        for (QTreeWidgetItemIterator it(m_ProjectsTree); *it; ++it) {
            const auto path = (*it)->data(0, Qt::UserRole + 2).toString();
            if ((*it)->data(0, Qt::UserRole + 1).toInt() == File && supported(path)
                    && projectForFile(path) == root) {
                paths << path;
            }
        }
    }
    for (int i = 0; i < m_TabEditors->count(); ++i) {
        auto edit = qobject_cast<SourceCodeEdit *>(m_TabEditors->widget(i));
        if (edit && supported(edit->filePath()) && (root.isEmpty() || projectForFile(edit->filePath()) == root)) {
            buffers.insert(edit->filePath(), edit->toPlainText());
            if (!paths.contains(edit->filePath())) {
                paths << edit->filePath();
            }
        }
    }
    m_Problems->headerItem()->setText(0, tr("Checking %1 files...").arg(paths.size()));
    const auto data = m_Overview.root == root ? m_Overview : Smali::Overview{};
    QPromise<QList<Smali::Diagnostic>> task;
    task.start();
    m_ProblemJob.setFuture(task.future());
    QThreadPool::globalInstance()->start([paths, buffers, data, task = std::move(task)]() mutable {
        QList<Smali::Diagnostic> issues;
        for (const auto &path : paths) {
            if (task.isCanceled()) {
                break;
            }
            QString source;
            if (buffers.contains(path)) {
                source = buffers.value(path);
            } else {
                QFile file(path);
                if (QFileInfo(path).isSymLink() || !file.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    continue;
                }
                const auto bytes = file.readAll();
                if (!bytes.isValidUtf8() || bytes.contains('\0')) {
                    continue;
                }
                source = QString::fromUtf8(bytes);
            }
            if (path.endsWith(".smali", Qt::CaseInsensitive)) {
                issues.append(Smali::analyze(path, source, data).diagnostics);
                continue;
            }
            QString reason;
            int line = 1;
            if (path.endsWith(".xml", Qt::CaseInsensitive)) {
                QXmlStreamReader reader(source);
                while (!reader.atEnd() && !task.isCanceled()) {
                    reader.readNext();
                }
                if (reader.hasError()) {
                    reason = reader.errorString();
                    line = qMax(1, int(reader.lineNumber()));
                }
            } else {
                QJsonParseError error;
                const auto bytes = source.toUtf8();
                QJsonDocument::fromJson(bytes, &error);
                if (error.error != QJsonParseError::NoError) {
                    reason = error.errorString();
                    line += bytes.left(error.offset).count('\n');
                }
            }
            if (!reason.isEmpty()) {
                const auto text = source.section('\n', line - 1, line - 1);
                issues.append({{path, line, text, 0, int(text.size())}, reason});
            }
        }
        if (!task.isCanceled()) {
            task.addResult(std::move(issues));
        }
        task.finish();
    });
}
