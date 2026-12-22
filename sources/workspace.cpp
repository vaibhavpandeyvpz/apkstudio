#include "mainwindow.h"
#include "devicemanager.h"
#include "findinfilesdialog.h"
#include "sourcecodeedit.h"
#include "studio.h"
#include <QApplication>
#include <algorithm>
#include <QDir>
#include <QDragEnterEvent>
#include <QHeaderView>
#include <QMenuBar>
#include <QMimeData>
#include <QSettings>
#include <QShortcut>
#include <QTabBar>
#include <QTreeWidgetItemIterator>

namespace {
QString shortcut(QAction *action)
{
    return action->shortcut().toString(QKeySequence::NativeText);
}

void dockHeader(QDockWidget *dock, const QList<QAction *> &actions)
{
    auto title = new QWidget(dock);
    title->setObjectName("DockTitle");
    auto row = new QHBoxLayout(title);
    row->setContentsMargins(12, 5, 6, 3);
    row->setSpacing(2);
    row->addWidget(new QLabel(dock->windowTitle(), title), 1);
    for (auto action : actions) {
        row->addWidget(Studio::button(action, title));
    }
    auto detach = new QAction(Studio::icon("open_in_new"), QObject::tr("Float or dock %1").arg(dock->windowTitle()), title);
    QObject::connect(detach,&QAction::triggered,dock,[dock] { dock->setFloating(!dock->isFloating()); });
    row->addWidget(Studio::button(detach,title));
    auto hide = new QAction(Studio::icon("horizontal_rule"), QObject::tr("Hide %1").arg(dock->windowTitle()), title);
    QObject::connect(hide, &QAction::triggered, dock, &QWidget::hide);
    row->addWidget(Studio::button(hide, title));
    dock->setTitleBarWidget(title);
}

void spacer(QToolBar *bar)
{
    auto space = new QWidget(bar);
    space->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    bar->addWidget(space);
}
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (property("zen").toBool()) {
        const int inset = qMax(0,(width()-980)/2);
        centralWidget()->setContentsMargins(inset,0,inset,0);
    }
    if (!m_QuickButton || !m_OpenButton) return;
    // Keep the project selector and Build split button reachable on small screens.
    const int unit = fontMetrics().horizontalAdvance('M');
    m_QuickButton->setToolButtonStyle(width() < 620 + 40 * unit ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    m_OpenButton->setToolButtonStyle(width() < 600 + 26 * unit ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
}

void MainWindow::buildToolBars(QMenu *view)
{
    const auto add = [](QToolBar *bar, QAction *action, bool label = false) {
        QToolButton *button;
        if (bar->objectName()=="MainToolbar") {
            button = Studio::button(action, bar, label);
            button->setIconSize(bar->iconSize());
            auto item = bar->addWidget(button);
            item->setProperty("commandLabel",action->text());
        } else {
            bar->addAction(action);
            button = qobject_cast<QToolButton *>(bar->widgetForAction(action));
            button->setFocusPolicy(Qt::StrongFocus);
            button->setAccessibleName(action->text());
        }
        if (!shortcut(action).isEmpty()) {
            action->setToolTip(action->toolTip() + "  (" + shortcut(action) + ")");
        }
        return button;
    };
    auto top = m_MainToolBar;
    top->setMovable(false);
    top->setAllowedAreas(Qt::TopToolBarArea);
    top->setIconSize(QSize(18, 18));
    addToolBar(Qt::TopToolBarArea, top);
    m_ActionApk->setIconText(tr("Open APK"));
    m_OpenButton = add(top, m_ActionApk, true);
    add(top, m_ActionFolder);
    add(top, m_ActionSave);
    top->addSeparator();
    add(top, m_ActionUndo);
    add(top, m_ActionRedo);
    add(top, m_ActionBack);
    add(top, m_ActionForward);
    add(top, m_ActionProperties);
    spacer(top);
    m_ActionQuickOpen->setIconText(tr("Files and commands    %1").arg(shortcut(m_ActionQuickOpen)));
    m_QuickButton = add(top, m_ActionQuickOpen, true);
    m_QuickButton->setObjectName("QuickAccess");
    spacer(top);
    m_ActionBuild->setToolTip(tr("Build the selected project (%1)").arg(shortcut(m_ActionBuild)));
    m_ActionSign->setIconText(tr("Sign"));
    m_ActionSign->setToolTip(tr("Select an APK in the project tree to sign or export"));
    m_ActionInstall->setToolTip(tr("Select an APK in the project tree to install"));
    setupBuildTools(top);

    auto rail = new QToolBar(tr("Tool windows"), this);
    rail->setObjectName("ToolWindows");
    rail->setMovable(false);
    rail->setAllowedAreas(Qt::LeftToolBarArea);
    rail->setIconSize(QSize(20, 20));
    addToolBar(Qt::LeftToolBarArea, rail);
    add(rail, m_DockProject->toggleViewAction());
    add(rail, m_DockFiles->toggleViewAction());
    auto search = new QAction(m_ActionFindInFiles->icon(), tr("Find in files"), rail);
    search->setToolTip(m_ActionFindInFiles->text() + "  (" + shortcut(m_ActionFindInFiles) + ")");
    search->setCheckable(true);
    search->setEnabled(m_ActionFindInFiles->isEnabled());
    connect(m_ActionFindInFiles, &QAction::changed, search, [this, search] {
        search->setEnabled(m_ActionFindInFiles->isEnabled());
    });
    connect(search, &QAction::triggered, this, [this](bool checked) {
        if (checked) handleActionFindInFiles();
        else {
            m_DockSearch->hide();
            if (auto edit = activeEditor()) edit->setFocus();
        }
    });
    connect(m_DockSearch, &QDockWidget::visibilityChanged, search, &QAction::setChecked);
    add(rail, search);
    connect(m_DockProject, &QDockWidget::visibilityChanged, this, [this](bool shown) {
        if (shown && !m_DockProject->isFloating() && !m_DockSearch->isFloating()) m_DockSearch->hide();
    });
    m_DockSearch->hide();
    connect(m_DockSearch, &QDockWidget::visibilityChanged, this, [this](bool shown) {
        if (shown) m_FindInFilesDialog->setSearchRoot(activeProjectFolder());
    });
    add(rail, m_DockOutline->toggleViewAction());
    add(rail, m_DockDevices->toggleViewAction());
    spacer(rail);
    add(rail, m_DockProblems->toggleViewAction());
    add(rail, m_DockLog->toggleViewAction());
    add(rail, m_DockTerminal->toggleViewAction());
    add(rail, m_DockConsole->toggleViewAction());
    add(rail, m_ActionSettings);
    view->addAction(rail->toggleViewAction());
    const auto focusPanel = [this](QDockWidget *panel, QWidget *target) {
        connect(panel->toggleViewAction(), &QAction::triggered, this, [this, target](bool shown) {
            if (shown) {
                target->setFocus(Qt::ShortcutFocusReason);
            } else if (auto editor = m_TabEditors->currentWidget()) {
                editor->setFocus(Qt::ShortcutFocusReason);
            }
        });
    };
    focusPanel(m_DockProject, m_SearchProjects);
    focusPanel(m_DockFiles, m_SearchFiles);
    focusPanel(m_DockConsole, m_EditConsole);

    auto collapse = new QAction(Studio::icon("unfold_less"), tr("Collapse all"), this);
    connect(collapse, &QAction::triggered, m_ProjectsTree, &QTreeWidget::collapseAll);
    dockHeader(m_DockProject, {m_ActionReveal, collapse});
    auto check = new QAction(Studio::icon("refresh"), tr("Refresh problems"), this);
    connect(check, &QAction::triggered, this, &MainWindow::refreshProblems);
    dockHeader(m_DockProblems, {check});
    dockHeader(m_DockSearch, {});
    dockHeader(m_DockOutline, {});
    focusPanel(m_DockOutline, m_OutlineFilter);
    focusPanel(m_DockProblems, m_Problems);
    dockHeader(m_DockDevices, {m_Devices->refreshAction(), m_Devices->settingsAction()});
    focusPanel(m_DockDevices, m_Devices);
    dockHeader(m_DockTerminal, {});
    dockHeader(m_DockLog, {});
    dockHeader(m_DockFiles, {m_ActionSaveAll, m_ActionCloseAll});
    auto clear = new QAction(Studio::icon("delete_sweep"), tr("Clear console"), this);
    connect(clear, &QAction::triggered, m_EditConsole, &QTextEdit::clear);
    auto wrap = new QAction(Studio::icon("wrap_text"), tr("Wrap lines"), this);
    wrap->setCheckable(true);
    connect(wrap, &QAction::toggled, this, [this](bool on) {
        m_EditConsole->setLineWrapMode(on ? QTextEdit::WidgetWidth : QTextEdit::NoWrap);
    });
    dockHeader(m_DockConsole, {wrap, clear});
}

QWidget *MainWindow::buildCentralWidget()
{
    m_CentralStack = new QStackedWidget(this);
    m_CentralStack->addWidget(buildWelcome());
    auto area = new QWidget(m_CentralStack);
    area->setObjectName("EditorArea");
    auto layout = new QVBoxLayout(area);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_TabEditors = new QTabWidget(area);
    m_TabEditors->setObjectName("Editors");
    m_TabEditors->setDocumentMode(true);
    m_TabEditors->setMovable(true);
    m_TabEditors->setTabsClosable(true);
    m_TabEditors->setElideMode(Qt::ElideMiddle);
    m_TabEditors->tabBar()->setAccessibleName(tr("Editor tabs"));
    connect(m_TabEditors, &QTabWidget::currentChanged, this, [this](int index) {
        m_SplitActive = false;
        handleTabChanged(index);
    });
    connect(m_TabEditors, &QTabWidget::tabCloseRequested, this, &MainWindow::handleTabCloseRequested);
    m_InlineArea = new QWidget(area);
    auto inlineLayout = new QVBoxLayout(m_InlineArea);
    inlineLayout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_InlineArea);
    m_InlineArea->hide();
    m_Splitter = new QSplitter(Qt::Horizontal, area);
    m_Splitter->setChildrenCollapsible(false);
    m_Splitter->addWidget(m_TabEditors);
    layout->addWidget(m_Splitter, 1);
    auto trail = new QWidget(area);
    trail->setObjectName("Breadcrumb");
    auto row = new QHBoxLayout(trail);
    row->setContentsMargins(8, 2, 8, 2);
    row->setSpacing(2);
    row->addWidget(Studio::button(m_ActionReveal, trail));
    m_PathSegments = new QHBoxLayout;
    m_PathSegments->setSpacing(0);
    row->addLayout(m_PathSegments);
    m_Breadcrumb = new QToolButton(trail);
    m_Breadcrumb->setStyleSheet("text-align:left");
    m_Breadcrumb->setPopupMode(QToolButton::InstantPopup);
    setupTabs();
    m_Breadcrumb->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    m_Breadcrumb->setMinimumWidth(0);
    m_Breadcrumb->setAccessibleName(tr("File location, siblings and symbols"));
    row->addWidget(m_Breadcrumb);
    row->addStretch();
    layout->addWidget(trail);
    m_CentralStack->addWidget(area);
    return m_CentralStack;
}

QWidget *MainWindow::buildWelcome()
{
    auto welcome = new QWidget(this);
    welcome->setObjectName("Welcome");
    auto center = new QVBoxLayout(welcome);
    auto body = new QWidget(welcome);
    body->setMaximumWidth(570);
    auto layout = new QVBoxLayout(body);
    layout->setSpacing(12);
    auto title = new QLabel(tr("APK Studio"), body);
    QFont font = title->font();
    font.setPointSize(26);
    font.setWeight(QFont::DemiBold);
    title->setFont(font);
    auto branding = new QHBoxLayout;
    auto symbol = new QToolButton(body);
    symbol->setIcon(Studio::icon("deployed_code"));
    symbol->setIconSize(QSize(32, 32));
    symbol->setAttribute(Qt::WA_TransparentForMouseEvents);
    symbol->setFocusPolicy(Qt::NoFocus);
    symbol->setObjectName("Brand");
    branding->addWidget(symbol);
    branding->addWidget(title, 1);
    branding->setSpacing(14);
    layout->addLayout(branding);
    auto intro = new QLabel(tr("Drop an APK here to decompile it, or open an existing project."), body);
    intro->setProperty("secondary", true);
    intro->setWordWrap(true);
    layout->addWidget(intro);
    layout->addSpacing(6);
    auto launch = new QHBoxLayout;
    for (auto action : {m_ActionApk, m_ActionFolder, m_ActionFile}) {
        auto button = Studio::button(action, body, true);
        button->setProperty("launch", true);
        button->setIconSize(QSize(20, 20));
        button->setText(action->text().remove("..."));
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        launch->addWidget(button, 1);
    }
    layout->addLayout(launch);
    m_RecentPanel = new QWidget(body);
    auto recentLayout = new QVBoxLayout(m_RecentPanel);
    recentLayout->setContentsMargins(0, 8, 0, 0);
    auto heading = new QHBoxLayout;
    auto label = new QLabel(tr("Recent projects"), body);
    label->setProperty("heading", true);
    heading->addWidget(label, 1);
    auto clear = new QAction(Studio::icon("delete_sweep"), tr("Clear recent projects"), body);
    connect(clear, &QAction::triggered, this, [this] {
        QSettings().setValue("recent_projects", QStringList());
        refreshRecent();
    });
    heading->addWidget(Studio::button(clear, body));
    recentLayout->addLayout(heading);
    m_Recent = new QListWidget(body);
    m_Recent->setObjectName("Recent");
    m_Recent->setAccessibleName(label->text());
    m_Recent->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_Recent->setTextElideMode(Qt::ElideMiddle);
    connect(m_Recent, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        const auto path = item->data(Qt::UserRole).toString();
        if (QFileInfo(path).isDir()) {
            openProject(path);
        } else {
            refreshRecent();
        }
    });
    recentLayout->addWidget(m_Recent);
    layout->addWidget(m_RecentPanel);
    refreshRecent();
    auto tip = new QLabel(tr("Press %1 to search commands.").arg(
        QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P).toString(QKeySequence::NativeText)), body);
    tip->setProperty("secondary", true);
    layout->addWidget(tip);
    center->addStretch();
    auto line = new QHBoxLayout;
    line->addStretch();
    line->addWidget(body, 10);
    line->addStretch();
    center->addLayout(line);
    center->addStretch();
    return welcome;
}

void MainWindow::refreshRecent()
{
    m_Recent->clear();
    QSettings settings;
    auto recent = settings.value("recent_projects", QStringList{settings.value("open_project").toString()}).toStringList();
    for (const QString &path : recent) {
        if (path.isEmpty() || !QFileInfo(path).isDir()) {
            continue;
        }
        auto item = new QListWidgetItem(Studio::icon("folder"), QFileInfo(path).fileName() + "    " + QDir::toNativeSeparators(path), m_Recent);
        item->setData(Qt::UserRole, path);
        item->setToolTip(QDir::toNativeSeparators(path));
    }
    m_RecentPanel->setVisible(m_Recent->count() > 0);
    m_Recent->setMaximumHeight(6 + (m_Recent->fontMetrics().height() + 12) * m_Recent->count());
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    auto urls = event->mimeData()->urls();
    if (urls.size() == 1 && urls.first().isLocalFile()) {
        event->acceptProposedAction();
    }
}

void MainWindow::dropEvent(QDropEvent *event)
{
    const auto path = event->mimeData()->urls().value(0).toLocalFile();
    if (path.isEmpty()) {
        return;
    }
    event->acceptProposedAction();
    if (QFileInfo(path).isDir()) {
        openProject(path);
    } else if (QStringList{"apk","apks","xapk","apkm","dex"}.contains(QFileInfo(path).suffix().toLower())) {
        openApkFile(path);
    } else {
        openFile(path);
    }
}

void MainWindow::revealFile()
{
    const auto path = activeEditor() ? activeEditor()->filePath() : m_TabEditors->tabToolTip(m_TabEditors->currentIndex());
    m_SearchProjects->clear();
    treeItem(path);
    for (QTreeWidgetItemIterator it(m_ProjectsTree); *it; ++it) {
        if ((*it)->data(0, Qt::UserRole + 2).toString() == path) {
            m_DockProject->show();
            m_DockProject->raise();
            m_ProjectsTree->setCurrentItem(*it);
            m_ProjectsTree->scrollToItem(*it, QAbstractItemView::PositionAtCenter);
            m_ProjectsTree->setFocus();
            return;
        }
    }
}

void MainWindow::quickOpen(bool commands, const QString &initial)
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Files and commands"));
    dialog.resize(640, 420);
    auto layout = Studio::dialogLayout(&dialog);
    auto query = new QLineEdit(&dialog);
    query->setAccessibleName(tr("Search files and commands"));
    query->setPlaceholderText(tr("Search files    @ symbols    # project symbols    : line    > commands"));
    query->addAction(Studio::icon("search"), QLineEdit::LeadingPosition);
    layout->addWidget(query);
    auto results = new QTreeWidget(&dialog);
    results->setAccessibleName(tr("Search results"));
    results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    results->setRootIsDecorated(false);
    results->setColumnCount(2);
    results->setColumnWidth(0, 300);
    results->setTextElideMode(Qt::ElideMiddle);
    results->header()->hide();
    layout->addWidget(results);
    auto hint = new QLabel(&dialog);
    hint->setProperty("secondary", true);
    layout->addWidget(hint);

    struct Entry {
        QString name, detail;
        QVariant target;
        QIcon icon;
    };
    QList<Entry> actions;
    QFutureWatcher<Smali::Overview> lookup;
    Smali::Overview symbols;
    const auto folder = activeProjectFolder();
    bool started = false;
    auto menus = menuBar()->findChildren<QMenu *>();
    if (m_ActionBuild->isEnabled()) menus << m_BuildOptions;
    QSet<QAction *> listed;
    for (auto menu : std::as_const(menus)) {
        for (auto action : menu->actions()) {
            if (action->isSeparator() || action->menu() || !action->isEnabled() || !action->isVisible()
                    || action == m_ActionQuickOpen || action == m_ActionCommands) {
                continue;
            }
            if (listed.contains(action)) continue;
            listed.insert(action);
            actions.append({action->text().remove('&'), menu->title().remove('&') + "    " + shortcut(action),
                            QVariant::fromValue(action), action->icon()});
        }
    }
    const auto search = [&] {
        results->clear();
        QString text = query->text().trimmed();
        const auto mode = !text.isEmpty() && QString("@#:>").contains(text.front()) ? text.front() : QChar();
        if (!mode.isNull()) text = text.mid(1).trimmed();
        text.replace('\\', '/');
        struct Hit { int score; Entry entry; };
        QList<Hit> hits;
        auto add = [&](const Entry &entry, int bonus = 0) {
            int score = 0;
            if (entry.name.compare(text, Qt::CaseInsensitive) == 0) score = 1000;
            else if (entry.name.startsWith(text, Qt::CaseInsensitive)) score = 700;
            else if (entry.name.contains(text, Qt::CaseInsensitive)) score = 500;
            else if (entry.detail.contains(text, Qt::CaseInsensitive)) score = 300;
            else {
                int pos = 0;
                for (const auto ch : text) {
                    pos = entry.name.indexOf(ch, pos, Qt::CaseInsensitive);
                    if (pos < 0) return;
                    ++pos;
                }
                score = 200 - pos;
            }
            hits.append({score + bonus, entry});
        };
        auto edit = activeEditor();
        bool pending = false;
        if (mode == '>' || (mode.isNull() && !m_TabEditors->count() && !m_ProjectsTree->topLevelItemCount())) {
            const auto history = QSettings().value("command_frequency").toMap();
            for (const auto &entry : std::as_const(actions)) {
                const auto id = entry.target.value<QAction *>()->property("commandId").toString();
                add(entry,qMin(100, history.value(id).toInt()*5));
            }
        } else if (mode == ':' && edit) {
            const int row = text.toInt();
            if (row > 0 && row <= edit->blockCount()) {
                hits.append({0, {tr("Go to line %1").arg(row), edit->document()->findBlockByNumber(row - 1).text().trimmed(),
                                 row, Studio::icon("my_location")}});
            }
        } else if (mode == '@' && edit) {
            const auto &outline = edit->source()->outline();
            for (auto it = outline.cbegin(); it != outline.cend(); ++it) {
                add({it.value(), tr("Line %1").arg(it.key() + 1), it.key() + 1, Studio::icon("code")});
            }
        } else if (mode == '#' && !folder.isEmpty()) {
            if (!started) {
                started = true;
                if (m_Overview.root == folder && !m_OverviewDirty) symbols = m_Overview;
                else lookup.setFuture(Smali::overview(folder, smaliBuffers()));
            }
            pending = lookup.isRunning();
            for (auto it = symbols.definitions.cbegin(); it != symbols.definitions.cend(); ++it) {
                add({it.key().section("->", -1), it.key(), QVariant::fromValue(it.value()), Studio::icon("code")});
                if (text.isEmpty() && hits.size() >= 80) break;
            }
        } else if (mode.isNull()) {
            QSet<QString> seen;
            const auto include = [&](const QString &path, int rank) {
                if (path.isEmpty() || seen.contains(path)) return;
                seen.insert(path);
                const bool inspector = path.startsWith("inspect:/");
                add({path.section('/',-1),inspector ? tr("Package inspector") : path,path,inspector ? Studio::icon("package_2") : QIcon()},rank);
            };
            int rank = 120;
            for (const auto &path : std::as_const(m_RecentTabs)) {
                if (QFileInfo::exists(path)) include(path, rank--);
            }
            for (int i = 0; i < m_TabEditors->count(); ++i) include(tabId(i), 20);
            if (!text.isEmpty()) {
                for (const auto &path : std::as_const(m_Index.folders)) {
                    add({path.section('/', -1), path, path, Studio::icon("folder")});
                }
            }
            for (const auto &path : std::as_const(m_Index.files)) {
                include(path, 0);
                if (text.isEmpty() && hits.size() >= 80) break;
            }
            pending = m_FileIndexJob.isRunning();
        }
        const auto count = qMin(80, hits.size());
        std::partial_sort(hits.begin(), hits.begin() + count, hits.end(), [](const Hit &a, const Hit &b) {
            return a.score == b.score ? a.entry.name < b.entry.name : a.score > b.score;
        });
        for (int i = 0; i < count; ++i) {
            const auto &entry = hits.at(i).entry;
            auto item = new QTreeWidgetItem(results, {entry.name, entry.detail});
            auto icon = entry.icon;
            if (icon.isNull() && entry.target.typeId() == QMetaType::QString) icon = Studio::fileIcon(QFileInfo(entry.detail));
            if (icon.isNull() && mode == '>') icon = Studio::icon("keyboard_command_key");
            item->setIcon(0, icon);
            item->setForeground(1, Studio::muted());
            item->setToolTip(1, entry.detail);
            item->setData(0, Qt::UserRole, entry.target);
        }
        results->setCurrentItem(results->topLevelItem(0));
        hint->setText(pending ? tr("Indexing project…") : !count ? tr("No matches. Try a different search.")
            : tr("Enter to open    Esc to cancel    @ symbols    # Smali    : line    > commands"));
    };
    connect(&lookup, &QFutureWatcherBase::finished, &dialog, [&] {
        if (!lookup.isCanceled()) {
            symbols = lookup.result();
            search();
        }
    });
    connect(&m_FileIndexJob, &QFutureWatcherBase::finished, &dialog, search);
    connect(query, &QLineEdit::textChanged, &dialog, search);
    connect(query, &QLineEdit::returnPressed, &dialog, [&] { if (results->currentItem()) dialog.accept(); });
    connect(results, &QTreeWidget::itemActivated, &dialog, &QDialog::accept);
    for (auto key : {Qt::Key_Up, Qt::Key_Down}) {
        auto move = new QShortcut(QKeySequence(key), query);
        move->setContext(Qt::WidgetShortcut);
        connect(move, &QShortcut::activated, &dialog, [results, key] {
            int index = results->indexOfTopLevelItem(results->currentItem()) + (key == Qt::Key_Up ? -1 : 1);
            if (auto next = results->topLevelItem(index)) {
                results->setCurrentItem(next);
            }
        });
    }
    if (commands) {
        query->setText("> ");
    } else if (!initial.isEmpty()) {
        query->setText(initial);
    } else {
        search();
    }
    query->setFocus();
    const auto accepted = dialog.exec() == QDialog::Accepted;
    lookup.cancel();
    if (accepted && results->currentItem()) {
        const auto value = results->currentItem()->data(0, Qt::UserRole);
        if (auto action = value.value<QAction *>()) {
            action->trigger();
        } else if (value.canConvert<SearchMatch>()) {
            openMatch(value.value<SearchMatch>());
        } else if (value.typeId() == QMetaType::Int) {
            if (auto editor = activeEditor()) {
                remember(editor->textCursor());
                editor->gotoLine(value.toInt());
                editor->setFocus();
            }
        } else if (QFileInfo(value.toString()).isDir()) {
            revealFolder(value.toString());
        } else {
            openFile(value.toString());
        }
    }
}
