#include "mainwindow.h"
#include "deviceconsole.h"
#include "devicemanager.h"
#include "findinfilesdialog.h"
#include "sourcecodeedit.h"
#include "studio.h"
#include "terminal.h"
#include <QApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QPushButton>
#include <QShortcut>
#include <QStatusBar>
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QJsonDocument>
#include <QMenu>
#include <QPromise>
#include <QSettings>
#include <QThreadPool>
#include <QTabBar>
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
    command(edit, tr("Expand selection"), Qt::ALT | Qt::SHIFT | Qt::Key_Right, [](auto e) { e->smartSelect(false); });
    command(edit, tr("Shrink selection"), Qt::ALT | Qt::SHIFT | Qt::Key_Left, [](auto e) { e->smartSelect(true); });
    command(edit, tr("Quick fix…"), Qt::ALT | Qt::Key_Return, [](auto e) { e->quickFix(); });
    command(view, tr("Reset editor zoom"), Qt::CTRL | Qt::Key_0, [](auto e) { e->zoomEditor(0); });
    command(navigate, tr("Peek definition"), Qt::CTRL | Qt::Key_F12, [this](auto e) { peekDefinition(e); });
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
    setupInsights(edit, navigate);
    toggle(tr("Editor hints"), "editor_hints", true, &SourceCodeEdit::setHintsVisible);
    toggle(tr("Indentation guides"), "editor_guides", true, &SourceCodeEdit::setGuidesVisible);
    toggle(tr("Sticky method header"), "editor_sticky", true, &SourceCodeEdit::setSticky);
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
    keepTab(owner);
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
    title->setObjectName("SplitTitle");
    title->setTextFormat(Qt::PlainText);
    title->setToolTip(owner->filePath());
    const auto name = QFileInfo(owner->filePath()).fileName();
    const auto update = [title, name](bool dirty) { title->setText(name + (dirty ? "  ●" : "")); };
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
    bindEditor(m_Split);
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
        m_TabEditors->tabBar()->setProperty("inactiveSplit", false);
        m_TabEditors->tabBar()->update();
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
    m_Log = new DeviceConsole;
    m_DockLog = dock(tr("Logcat"), "LogDock", Qt::BottomDockWidgetArea, m_Log);
    m_Log->projectFolder = [this] { return activeProjectFolder(); };
    connect(m_ProjectsTree,&QTreeWidget::currentItemChanged,m_Log,&DeviceConsole::projectChanged);
    m_Log->navigate = [this](QString type, QString method, int line) { openSmaliSource(type,method,line); };
    m_Devices = new DeviceManager;
    connect(m_Devices,&DeviceManager::logsRequested,this,[this](const QString &serial) { showLogs(serial); });
    m_DockDevices = dock(tr("Device manager"), "DevicesDock", Qt::RightDockWidgetArea, m_Devices);
    connect(m_Devices->settingsAction(), &QAction::triggered, this, [this] { showSettings(1); });
    connect(m_Devices, &DeviceManager::applicationsRequested, this, &MainWindow::installedApps);
    connect(m_Devices, &DeviceManager::targetChanged, this, &MainWindow::updateBuildActions);
    connect(m_Devices, &DeviceManager::installRequested, this, &MainWindow::installOnDevice);
    connect(m_Devices, &DeviceManager::taskRequested, this,
            [this](const QString &title, const QString &serial, ToolTask::Job job) {
        const auto operation = tr("%1 · %2").arg(title, serial);
        startTask(operation, {}, std::move(job), [this, operation, serial](ToolTask::Result result) {
            const auto message = result == ToolTask::Cancelled ? tr("%1 cancelled.").arg(operation)
                : result == ToolTask::Failed ? tr("%1 failed. See Console.").arg(operation)
                                             : tr("%1 completed.").arg(operation);
            emit m_Devices->taskFinished(serial, message, result);
            return message;
        });
    });
    m_FindInFilesDialog = new FindInFilesDialog(this);
    m_DockSearch = dock(tr("Find in files"), "SearchDock", Qt::LeftDockWidgetArea, m_FindInFilesDialog);
    connect(m_DockSearch, &QDockWidget::visibilityChanged, this, [this](bool shown) {
        if (!shown) m_FindInFilesDialog->cancelSearch();
    });
    auto body = new QWidget;
    auto layout = new QVBoxLayout(body);
    layout->setContentsMargins(6, 4, 6, 4);
    m_OutlineFilter = new QLineEdit(body);
    m_OutlineFilter->setPlaceholderText(tr("Filter symbols..."));
    m_OutlineFilter->setAccessibleName(tr("Filter document outline"));
    m_OutlineFilter->setClearButtonEnabled(true);
    m_OutlineFilter->addAction(Studio::icon("search"), QLineEdit::LeadingPosition);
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
        if (!item->data(Qt::UserRole).isValid()) return;
        if (auto editor = activeEditor()) {
            remember(editor->textCursor());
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
    m_Problems->setTextElideMode(Qt::ElideMiddle);
    m_Problems->setSelectionBehavior(QAbstractItemView::SelectRows);
    auto pages = new QStackedWidget;
    m_ProblemStatus = new QLabel(tr("Checking files…"));
    m_ProblemStatus->setObjectName("ProblemStatus");
    m_ProblemStatus->setProperty("secondary", true);
    m_ProblemStatus->setAlignment(Qt::AlignCenter);
    m_ProblemStatus->setWordWrap(true);
    pages->addWidget(m_ProblemStatus);
    pages->addWidget(m_Problems);
    m_DockProblems = dock(tr("Problems"), "ProblemsDock", Qt::BottomDockWidgetArea, pages);
    m_ProblemFilter = new QLineEdit(m_DockProblems);
    m_ProblemFilter->setObjectName("ProblemFilter");
    m_ProblemFilter->setPlaceholderText(tr("Filter problems…"));
    m_ProblemFilter->setAccessibleName(tr("Filter problems by message or file"));
    m_ProblemFilter->setClearButtonEnabled(true);
    m_ProblemFilter->setMaximumWidth(300);
    m_ProblemFilter->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_ProblemFilter->addAction(Studio::icon("search"), QLineEdit::LeadingPosition);
    const auto filterProblems = [this, pages] {
        const auto query = m_ProblemFilter->text().trimmed();
        int shown = 0;
        QTreeWidgetItem *first = nullptr;
        const int total = m_Problems->topLevelItemCount();
        for (int i = 0; i < total; ++i) {
            auto row = m_Problems->topLevelItem(i);
            const bool match = row->text(0).contains(query, Qt::CaseInsensitive)
                || row->text(1).contains(query, Qt::CaseInsensitive);
            row->setHidden(!match);
            if (match) {
                ++shown;
                if (!first) first = row;
            }
        }
        if (first && (!m_Problems->currentItem() || m_Problems->currentItem()->isHidden()))
            m_Problems->setCurrentItem(first);
        pages->setCurrentIndex(shown ? 1 : 0);
        if (!shown) {
            if (total) m_ProblemStatus->setText(tr("No matching problems. Clear the filter to see all %1.").arg(total));
            else if (m_ProblemJob.isRunning()) m_ProblemStatus->setText(tr("Checking files…"));
            else if (m_ProblemCache.isEmpty()) m_ProblemStatus->setText(tr("Open a project or a Smali, XML or JSON file to check for problems."));
            else m_ProblemStatus->setText(tr("No problems found in Smali, XML or JSON."));
        }
        m_Problems->headerItem()->setText(0, shown == total ? tr("Problems (%1)").arg(total)
            : tr("Problems (%1 of %2)").arg(shown).arg(total));
    };
    connect(m_ProblemFilter, &QLineEdit::textChanged, this, filterProblems);
    connect(m_ProblemFilter, &QLineEdit::returnPressed, this, [this] {
        auto item = m_Problems->currentItem();
        if (item && !item->isHidden()) emit m_Problems->itemActivated(item, 0);
    });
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
        if (shown) refreshProblems();
    });
    connect(&m_ProblemJob, &QFutureWatcherBase::finished, this, [this, filterProblems] {
        if (m_ProblemJob.isCanceled() || !m_ProblemJob.future().resultCount()) {
            return;
        }
        const auto scan = m_ProblemJob.result();
        m_ProblemCache = scan.byFile;
        const auto &issues = scan.issues;
        m_ProblemBadge->setText(issues.size() > 99 ? "99+" : QString::number(issues.size()));
        m_ProblemBadge->adjustSize();
        m_ProblemBadge->setVisible(!issues.isEmpty());
        auto action = m_DockProblems->toggleViewAction();
        auto tip = tr("Problems (%1)").arg(issues.size());
        if (!action->shortcut().isEmpty()) tip += " · " + action->shortcut().toString(QKeySequence::NativeText);
        action->setToolTip(tip);
        if (!m_DockProblems->isVisible()) {
            m_Problems->clear();
            return;
        }
        const auto current = m_Problems->currentItem();
        const SearchMatch previous = current ? current->data(0, Qt::UserRole).value<SearchMatch>() : SearchMatch{};
        const auto previousMessage = current ? current->text(0) : QString();
        m_Problems->clear();
        const QDir root(activeProjectFolder());
        for (const auto &issue : issues) {
            const auto &at = issue.location;
            const QString path = root.relativeFilePath(at.filePath);
            auto row = new QTreeWidgetItem(m_Problems, {issue.message, path, QString::number(at.lineNumber)});
            row->setIcon(0, Studio::icon("error"));
            row->setData(0, Qt::UserRole, QVariant::fromValue(at));
            row->setToolTip(0, issue.message.toHtmlEscaped());
            row->setToolTip(1, at.filePath.toHtmlEscaped());
            row->setForeground(1, Studio::muted());
            row->setTextAlignment(2, Qt::AlignCenter);
            if (previous == at && previousMessage == issue.message) m_Problems->setCurrentItem(row);
        }
        filterProblems();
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
    connect(&m_FileWatcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &path) {
        m_PendingPaths.insert(path);
        m_DiskDelay.start(180);
    });
    connect(&m_FileWatcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &folder) {
        for (auto it = m_DiskState.keyBegin(); it != m_DiskState.keyEnd(); ++it) {
            if (QFileInfo(*it).absolutePath() == folder) m_PendingPaths.insert(*it);
        }
        if (!m_PendingPaths.isEmpty()) m_DiskDelay.start(180);
    });
    connect(qApp, &QApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) {
            m_CheckAll = true;
            m_DiskDelay.start(250);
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
    const bool smali = edit->filePath().endsWith(".smali", Qt::CaseInsensitive);
    const QStringList names{tr("Class"), tr("Fields"), tr("Constructors"), tr("Methods")};
    const QStringList icons{"deployed_code", "data_object", "build", "code"};
    QMap<int, QList<int>> sections;
    for (auto it = symbols.cbegin(); it != symbols.cend(); ++it) {
        if (!it.value().contains(m_OutlineFilter->text(), Qt::CaseInsensitive)) continue;
        int kind = 3;
        if (smali) {
            const auto text = edit->document()->findBlockByNumber(it.key()).text().trimmed();
            if (text.startsWith(".class")) kind = 0;
            else if (text.startsWith(".field")) kind = 1;
            else if (it.value().startsWith("<")) kind = 2;
        }
        sections[kind] << it.key();
    }
    for (auto group = sections.cbegin(); group != sections.cend(); ++group) {
        if (smali && symbols.size() > 3) {
            auto section = new QListWidgetItem(names.at(group.key()) + "  ·  " + QString::number(group.value().size()), m_Outline);
            section->setFlags(Qt::NoItemFlags);
            section->setForeground(Studio::muted());
        }
        for (auto line : group.value()) {
            const auto name = symbols.value(line);
            auto item = new QListWidgetItem(Studio::icon(icons.at(group.key())), name, m_Outline);
            item->setData(Qt::UserRole, line + 1);
            item->setToolTip(tr("Line %1   %2").arg(line + 1).arg(name.toHtmlEscaped()));
        }
    }
    if (!m_Outline->count()) {
        auto empty = new QListWidgetItem(symbols.isEmpty() ? tr("No symbols in this file.") : tr("No matching symbols."), m_Outline);
        empty->setFlags(Qt::NoItemFlags);
    }
}

void MainWindow::peekDefinition(SourceCodeEdit *edit)
{
    if (waitForOverview(edit, [this] { peekDefinition(activeEditor()); })) return;
    auto c = edit->textCursor();
    c.setPosition(c.selectionStart());
    const auto symbol = Smali::symbolAt(edit->toPlainText(), c.blockNumber() + 1, c.positionInBlock());
    const auto target = m_Overview.definitions.value(m_Overview.resolve(symbol));
    if (target.filePath.isEmpty()) {
        statusBar()->showMessage(tr("No project definition at this position."), 3500);
        return;
    }
    QString text;
    if (auto open = qobject_cast<SourceCodeEdit *>(findTabWidget(target.filePath))) {
        text = open->toPlainText();
    } else {
        QFile file(target.filePath);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return;
        text = QString::fromUtf8(file.readAll());
    }
    delete m_Peek.data();
    auto frame = new QWidget;
    m_Peek = frame;
    frame->setAttribute(Qt::WA_DeleteOnClose);
    frame->setObjectName("PeekDefinition");
    auto layout = new QVBoxLayout(frame);
    auto row = new QHBoxLayout;
    auto title = new QLabel(QFileInfo(target.filePath).fileName() + "   ·   " + tr("Line %1").arg(target.lineNumber));
    title->setTextFormat(Qt::PlainText);
    row->addWidget(title, 1);
    auto jump = new QPushButton(tr("Open definition"));
    auto close = new QToolButton;
    close->setIcon(Studio::icon("close"));
    close->setToolTip(tr("Close preview"));
    row->addWidget(jump);
    row->addWidget(close);
    layout->addLayout(row);
    auto view = new QPlainTextEdit;
    view->setReadOnly(true);
    view->setFont(Studio::editorFont());
    view->setMaximumHeight(155);
    view->setLineWrapMode(QPlainTextEdit::NoWrap);
    view->setPlainText(text.section('\n', target.lineNumber - 1, target.lineNumber + 14));
    layout->addWidget(view);
    auto area = qobject_cast<QVBoxLayout *>(m_CentralStack->currentWidget()->layout());
    area->insertWidget(area->count() - 1, frame);
    connect(close, &QToolButton::clicked, frame, &QWidget::close);
    connect(jump, &QPushButton::clicked, frame, [this, target, frame] {
        frame->close();
        openMatch(target);
    });
    auto esc = new QShortcut(Qt::Key_Escape, frame);
    esc->setContext(Qt::WidgetWithChildrenShortcut);
    connect(esc, &QShortcut::activated, frame, &QWidget::close);
    view->setFocus();
}

void MainWindow::scheduleProblems()
{
    if (!m_DockProblems) return;
    m_ProblemJob.cancel();
    m_ProblemDelay.start(m_DockProblems->isVisible() ? 650 : 1050);
}

void MainWindow::refreshProblems()
{
    m_ProblemDelay.stop();
    m_ProblemJob.cancel();
    const bool background = !m_DockProblems->isVisible();
    const auto root = activeProjectFolder();
    QHash<QString, QString> buffers;
    QStringList paths;
    const auto supported = [](const QString &path) {
        const auto suffix = QFileInfo(path).suffix().toLower();
        return suffix == "xml" || suffix == "json" || suffix == "smali";
    };
    if (!root.isEmpty()) {
        for (const auto &path : std::as_const(m_Index.files)) {
            if (path.startsWith(root + '/') && supported(path)) paths << path;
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
    if (!background && m_Problems->topLevelItemCount() == 0)
        m_ProblemStatus->setText(tr("Checking %1 files…").arg(paths.size()));
    const auto data = m_Overview.root == root ? m_Overview : Smali::Overview{};
    QPromise<ProblemScan> task;
    task.start();
    m_ProblemJob.setFuture(task.future());
    QThreadPool::globalInstance()->start([paths, buffers, data, background, cache = m_ProblemCache, task = std::move(task)]() mutable {
        ProblemScan scan;
        for (const auto &path : paths) {
            if (task.isCanceled()) {
                break;
            }
            auto prior = cache.constFind(path);
            auto &result = scan.byFile[path];
            QString source;
            if (buffers.contains(path)) {
                source = buffers.value(path);
            } else {
                const QFileInfo info(path);
                if (info.isSymLink() || !info.isFile()) continue;
                result.bytes = info.size();
                result.modified = info.lastModified().toMSecsSinceEpoch();
                if (background && prior != cache.cend() && prior->bytes == result.bytes && prior->modified == result.modified) {
                    result = *prior;
                    scan.issues.append(result.diagnostics);
                    continue;
                }
                QFile file(path);
                if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    continue;
                }
                const auto bytes = file.readAll();
                if (!bytes.isValidUtf8() || bytes.contains('\0')) {
                    continue;
                }
                source = QString::fromUtf8(bytes);
            }
            result.hash = QCryptographicHash::hash(source.toUtf8(), QCryptographicHash::Sha256);
            if (prior != cache.cend() && prior->hash == result.hash) {
                result.diagnostics = prior->diagnostics;
                scan.issues.append(result.diagnostics);
                continue;
            }
            if (path.endsWith(".smali", Qt::CaseInsensitive)) {
                result.diagnostics = Smali::analyze(path, source, data).diagnostics;
                scan.issues.append(result.diagnostics);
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
                result.diagnostics.append({{path, line, text, 0, int(text.size())}, reason});
                scan.issues.append(result.diagnostics);
            }
        }
        if (!task.isCanceled()) {
            task.addResult(std::move(scan));
        }
        task.finish();
    });
}
