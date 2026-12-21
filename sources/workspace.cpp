#include "mainwindow.h"
#include "studio.h"
#include <QApplication>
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

void MainWindow::buildToolBars(QMenu *view)
{
    const auto add = [](QToolBar *bar, QAction *action, bool label = false) {
        QToolButton *button;
        if (label) {
            button = Studio::button(action, bar, true);
            button->setIconSize(bar->iconSize());
            bar->addWidget(button);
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
    add(top, m_ActionApk, true);
    add(top, m_ActionFolder);
    add(top, m_ActionSave);
    top->addSeparator();
    add(top, m_ActionUndo);
    add(top, m_ActionRedo);
    add(top, m_ActionBack);
    spacer(top);
    m_ActionQuickOpen->setIconText(tr("Files and commands    %1").arg(shortcut(m_ActionQuickOpen)));
    add(top, m_ActionQuickOpen, true)->setObjectName("QuickAccess");
    spacer(top);
    m_ActionBuild->setToolTip(tr("Build the selected Apktool project"));
    m_ActionSign->setIconText(tr("Sign"));
    m_ActionSign->setToolTip(tr("Select an APK in the project tree to sign or export"));
    m_ActionInstall->setToolTip(tr("Select an APK in the project tree to install"));
    add(top, m_ActionBuild, true);
    add(top, m_ActionSign, true);
    add(top, m_ActionInstall, true);

    auto rail = new QToolBar(tr("Tool windows"), this);
    rail->setObjectName("ToolWindows");
    rail->setMovable(false);
    rail->setAllowedAreas(Qt::LeftToolBarArea);
    rail->setIconSize(QSize(20, 20));
    addToolBar(Qt::LeftToolBarArea, rail);
    add(rail, m_DockProject->toggleViewAction());
    add(rail, m_DockFiles->toggleViewAction());
    add(rail, m_ActionFindInFiles);
    add(rail, m_DockOutline->toggleViewAction());
    spacer(rail);
    add(rail, m_DockProblems->toggleViewAction());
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
    dockHeader(m_DockOutline, {});
    dockHeader(m_DockTerminal, {});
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
    m_Splitter = new QSplitter(Qt::Horizontal, area);
    m_Splitter->setChildrenCollapsible(false);
    m_Splitter->addWidget(m_TabEditors);
    layout->addWidget(m_Splitter, 1);
    auto trail = new QWidget(area);
    trail->setObjectName("Breadcrumb");
    auto row = new QHBoxLayout(trail);
    row->setContentsMargins(8, 2, 8, 2);
    row->addWidget(Studio::button(m_ActionReveal, trail));
    m_Breadcrumb = new QLabel(trail);
    m_Breadcrumb->setTextFormat(Qt::PlainText);
    m_Breadcrumb->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    row->addWidget(m_Breadcrumb, 1);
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
    } else if (path.endsWith(".apk", Qt::CaseInsensitive)) {
        openApkFile(path);
    } else {
        openFile(path);
    }
}

void MainWindow::revealFile()
{
    const auto path = m_TabEditors->tabToolTip(m_TabEditors->currentIndex());
    m_SearchProjects->clear();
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

void MainWindow::quickOpen(bool commands)
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Files and commands"));
    dialog.resize(640, 420);
    auto layout = new QVBoxLayout(&dialog);
    auto query = new QLineEdit(&dialog);
    query->setAccessibleName(tr("Search files and commands"));
    query->setPlaceholderText(tr("Search by name or path, or enter > for commands"));
    query->addAction(Studio::icon("search"), QLineEdit::LeadingPosition);
    layout->addWidget(query);
    auto results = new QTreeWidget(&dialog);
    results->setAccessibleName(tr("Search results"));
    results->setRootIsDecorated(false);
    results->setColumnCount(2);
    results->setColumnWidth(0, 300);
    results->setTextElideMode(Qt::ElideMiddle);
    results->header()->hide();
    layout->addWidget(results);
    auto hint = new QLabel(&dialog);
    hint->setProperty("secondary", true);
    layout->addWidget(hint);

    // Reuse the tree's paths and icons, including files hidden by the project filter.
    struct Entry {
        QString name, detail, path;
        QIcon icon;
        QAction *action;
    };
    QList<Entry> files, actions;
    // Opening the command palette should not walk a large project.
    bool indexed = false;
    const auto collectFiles = [&] {
        indexed = true;
        QSet<QString> seen;
        for (int i = 0; i < m_TabEditors->count(); ++i) {
            const auto path = m_TabEditors->tabToolTip(i);
            files.append({QFileInfo(path).fileName(), tr("Open") + "    " + path, path, m_TabEditors->tabIcon(i), nullptr});
            seen.insert(path);
        }
        for (int i = 0; i < m_ProjectsTree->topLevelItemCount(); ++i) {
            auto root = m_ProjectsTree->topLevelItem(i);
            const int offset = root->data(0, Qt::UserRole + 2).toString().lastIndexOf('/') + 1;
            for (QTreeWidgetItemIterator it(root); *it && (*it == root || (*it)->parent()); ++it) {
                if ((*it)->data(0, Qt::UserRole + 1).toInt() != File) {
                    continue;
                }
                const auto path = (*it)->data(0, Qt::UserRole + 2).toString();
                if (!seen.contains(path)) {
                    files.append({(*it)->text(0), path.mid(offset), path, (*it)->icon(0), nullptr});
                    seen.insert(path);
                }
            }
        }
    };
    for (auto menu : menuBar()->findChildren<QMenu *>()) {
        for (auto action : menu->actions()) {
            if (action->isSeparator() || action->menu() || !action->isEnabled() || !action->isVisible()
                    || action == m_ActionQuickOpen || action == m_ActionCommands) {
                continue;
            }
            actions.append({action->text().remove('&'), menu->title().remove('&') + "    " + shortcut(action),
                            {}, action->icon(), action});
        }
    }
    const auto search = [&] {
        results->clear();
        QString text = query->text().trimmed();
        if (!text.startsWith('>') && !indexed) {
            collectFiles();
        }
        const bool command = text.startsWith('>') || files.isEmpty();
        if (text.startsWith('>')) {
            text = text.mid(1).trimmed();
        }
        text.replace('\\', '/');
        const auto &entries = command ? actions : files;
        for (int pass = 0; pass < 2; ++pass) {
            for (const auto &entry : entries) {
                if (results->topLevelItemCount() >= 80) {
                    break;
                }
                const bool name = entry.name.contains(text, Qt::CaseInsensitive);
                if (pass == 0 ? !name : (name || !entry.detail.contains(text, Qt::CaseInsensitive))) {
                    continue;
                }
                auto item = new QTreeWidgetItem(results, {entry.name, entry.detail});
                item->setIcon(0, entry.icon);
                item->setForeground(1, Studio::muted());
                item->setToolTip(1, entry.detail);
                item->setData(0, Qt::UserRole, entry.action ? QVariant::fromValue(entry.action) : QVariant(entry.path));
            }
        }
        results->setCurrentItem(results->topLevelItem(0));
        hint->setText(!results->currentItem() ? tr("No matches. Try a different search.")
            : command ? tr("Commands    Enter to run    Esc to cancel") : tr("Files    Enter to open    > for commands    Esc to cancel"));
    };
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
    } else {
        search();
    }
    query->setFocus();
    if (dialog.exec() == QDialog::Accepted && results->currentItem()) {
        const auto value = results->currentItem()->data(0, Qt::UserRole);
        if (auto action = value.value<QAction *>()) {
            action->trigger();
        } else {
            openFile(value.toString());
        }
    }
}
