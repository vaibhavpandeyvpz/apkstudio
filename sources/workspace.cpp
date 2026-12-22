#include "mainwindow.h"
#include "devicemanager.h"
#include "findinfilesdialog.h"
#include "sourcecodeedit.h"
#include "studio.h"
#include <QApplication>
#include <algorithm>
#include <QDir>
#include <QDesktopServices>
#include <QTextLayout>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QStatusBar>
#include <QHeaderView>
#include <QMenuBar>
#include <QMimeData>
#include <QPainter>
#include <QScrollArea>
#include <QSettings>
#include <QStyledItemDelegate>
#include <QShortcut>
#include <QTabBar>
#include <QTreeWidgetItemIterator>

namespace {
QString shortcut(QAction *action)
{
    return action->shortcut().toString(QKeySequence::NativeText);
}

// Keep the original item text for keyboard navigation, accessibility and copying.
class MatchDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QString term;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem row(option);
        initStyleOption(&row, index);
        const auto style = row.widget->style();
        const auto text = row.text;
        auto bounds = style->subElementRect(QStyle::SE_ItemViewItemText, &row, row.widget);
        row.text.clear();
        style->drawControl(QStyle::CE_ItemViewItem, &row, painter, row.widget);
        if (text.isEmpty()) return;
        bounds.adjust(4, 0, -4, 0);
        painter->save();
        painter->setClipRect(row.rect);
        painter->setPen(index.column() ? Studio::muted() : row.palette.text().color());
        if (index.column() == 2) {
            const int width = qMin(row.fontMetrics.horizontalAdvance(text) + 12, bounds.width());
            const int h = row.fontMetrics.height() + 4;
            const auto badge = QStyle::visualRect(row.direction, bounds,
                QRect(bounds.right() - width, bounds.center().y() - h / 2, width, h));
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setBrush(row.palette.button());
            painter->setPen(row.palette.mid().color());
            painter->drawRoundedRect(badge, 4, 4);
            painter->setPen(row.palette.text().color());
            painter->drawText(badge, Qt::AlignCenter, text);
        } else {
            const auto visible = row.fontMetrics.elidedText(text, Qt::ElideMiddle, qMax(0, bounds.width() - 5));
            QTextLayout run(visible, row.font);
            QTextCharFormat match;
            match.setForeground(row.palette.link());
            match.setFontWeight(QFont::DemiBold);
            QList<QTextLayout::FormatRange> ranges;
            const int start = visible.indexOf(term, 0, Qt::CaseInsensitive);
            if (!term.isEmpty() && start >= 0) {
                ranges.append({start, int(term.size()), match});
            } else if (!index.column() && !term.isEmpty() && term.size() <= visible.size()) {
                int pos = 0;
                for (const auto c : term) {
                    pos = visible.indexOf(c, pos, Qt::CaseInsensitive);
                    if (pos < 0) { ranges.clear(); break; }
                    ranges.append({pos++, 1, match});
                }
            }
            run.setFormats(ranges);
            run.beginLayout();
            auto line = run.createLine();
            if (line.isValid()) line.setLineWidth(bounds.width());
            run.endLayout();
            painter->setClipRect(bounds, Qt::IntersectClip);
            run.draw(painter, QPointF(bounds.x(), bounds.y() + (bounds.height() - run.boundingRect().height()) / 2));
        }
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        auto hint = QStyledItemDelegate::sizeHint(option, index);
        if (index.column() == 2) hint.rwidth() += 18;
        if (index.column() == 1) hint.rwidth() += 14;
        return hint;
    }
};

class RecentProjectDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return {0, option.fontMetrics.height() * 2 + 14};
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem row(option);
        initStyleOption(&row, index);
        const QString name = row.text;
        const QString path = QDir::toNativeSeparators(index.data(Qt::UserRole).toString());
        const auto icon = row.icon;
        row.text.clear();
        row.icon = {};
        const auto style = row.widget ? row.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &row, painter, row.widget);
        painter->save();
        const auto bounds = row.rect;
        const auto visual = [&](const QRect &rect) { return QStyle::visualRect(row.direction, bounds, rect); };
        const bool active = row.state & (QStyle::State_MouseOver | QStyle::State_Selected);
        icon.paint(painter, visual(QRect(bounds.left()+12, bounds.center().y()-9, 20, 20)),
                   Qt::AlignCenter, QIcon::Normal, active ? QIcon::On : QIcon::Off);
        if (active) {
            Studio::icon(row.direction == Qt::RightToLeft ? "arrow_back" : "arrow_forward")
                .paint(painter, visual(QRect(bounds.right()-28, bounds.center().y()-8, 16, 16)));
        }
        const int h = row.fontMetrics.height();
        const QRect label(bounds.left()+42, bounds.top()+6, qMax(0, bounds.width()-80), h);
        auto bold = row.font;
        bold.setWeight(QFont::DemiBold);
        painter->setFont(bold);
        painter->setPen(row.palette.text().color());
        painter->drawText(visual(label), Qt::AlignVCenter | Qt::AlignLeading,
                          QFontMetrics(bold).elidedText(name, Qt::ElideMiddle, label.width()));
        painter->setFont(row.font);
        painter->setPen(Studio::muted());
        painter->drawText(visual(label.translated(0, h+2)), Qt::AlignVCenter | Qt::AlignLeading,
                          row.fontMetrics.elidedText(path, Qt::ElideMiddle, label.width()));
        painter->restore();
    }
};

void dockHeader(QDockWidget *dock, const QList<QAction *> &actions, QWidget *filter = nullptr)
{
    auto title = new QWidget(dock);
    title->setObjectName("DockTitle");
    auto row = new QHBoxLayout(title);
    row->setContentsMargins(12, 5, 6, 3);
    row->setSpacing(2);
    row->addWidget(new QLabel(dock->windowTitle(), title), filter ? 2 : 1);
    if (filter) row->addWidget(filter, 1);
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
    m_ActionQuickOpen->setIconText(tr("Files and commands"));
    m_QuickButton = add(top, m_ActionQuickOpen, true);
    m_QuickButton->setObjectName("QuickAccess");
    m_QuickButton->setProperty("showShortcut", true);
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
    dockHeader(m_DockProblems, {check}, m_ProblemFilter);
    dockHeader(m_DockSearch, {});
    dockHeader(m_DockOutline, {});
    focusPanel(m_DockOutline, m_OutlineFilter);
    focusPanel(m_DockProblems, m_ProblemFilter);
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
    m_TabEditors = Studio::tabs("Editors", area);
    m_TabEditors->setDocumentMode(true);
    m_TabEditors->tabBar()->setDrawBase(false);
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
    m_DropHint = new QFrame(m_CentralStack);
    m_DropHint->setObjectName("DropHint");
    m_DropHint->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_DropHint->hide();
    auto overlay = new QVBoxLayout(m_DropHint);
    m_DropLabel = new QLabel(m_DropHint);
    m_DropLabel->setObjectName("DropLabel");
    m_DropLabel->setTextFormat(Qt::RichText);
    m_DropLabel->setAlignment(Qt::AlignCenter);
    overlay->addWidget(m_DropLabel, 0, Qt::AlignCenter);
    return m_CentralStack;
}

QWidget *MainWindow::buildWelcome()
{
    auto welcome = new QScrollArea(this);
    welcome->setFrameShape(QFrame::NoFrame);
    welcome->setWidgetResizable(true);
    auto page = new QWidget;
    page->setObjectName("Welcome");
    welcome->setWidget(page);
    auto center = new QVBoxLayout(page);
    auto body = new QWidget(page);
    body->setMaximumWidth(690);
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
    auto identity = new QVBoxLayout;
    identity->setSpacing(1);
    identity->addWidget(title);
    branding->addLayout(identity, 1);
    branding->setSpacing(14);
    layout->addLayout(branding);
    auto intro = new QLabel(tr("Drop a package, source file or project folder here."), body);
    intro->setProperty("secondary", true);
    intro->setWordWrap(true);
    identity->addWidget(intro);
    layout->addSpacing(6);
    auto launch = new QHBoxLayout;
    m_ActionInspect->setIconText(tr("Inspect APK"));
    m_ActionInspect->setToolTip(tr("Explore an APK or split packages without decompiling."));
    launch->setSpacing(10);
    for (auto action : {m_ActionApk, m_ActionInspect, m_ActionFolder}) {
        auto button = Studio::button(action, body, true);
        const auto summary = action == m_ActionApk ? tr("Decode into a project")
            : action == m_ActionInspect ? tr("Browse without decoding") : tr("Resume a project");
        button->setProperty("launch", true);
        button->setProperty("summary", summary);
        button->setAccessibleDescription(summary);
        button->setIconSize(QSize(20, 20));
        if (action == m_ActionApk) {
            button->setObjectName("StartApk");
            button->setProperty("primary", true);
        }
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
    m_Recent->setItemDelegate(new RecentProjectDelegate(m_Recent));
    m_Recent->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_Recent->setUniformItemSizes(true);
    m_Recent->setSpacing(0);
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
    m_Recent->setContextMenuPolicy(Qt::CustomContextMenu);
    const auto forget = [this](const QString &path) {
        QSettings settings;
        auto recent = settings.value("recent_projects").toStringList();
        recent.removeAll(path);
        settings.setValue("recent_projects", recent);
        refreshRecent();
    };
    auto remove = new QShortcut(QKeySequence::Delete, m_Recent);
    remove->setContext(Qt::WidgetShortcut);
    connect(remove, &QShortcut::activated, this, [this, forget] {
        const int row = m_Recent->currentRow();
        if (auto item = m_Recent->currentItem()) {
            forget(item->data(Qt::UserRole).toString());
            m_Recent->setCurrentRow(qMin(row, m_Recent->count() - 1));
        }
    });
    connect(m_Recent, &QListWidget::customContextMenuRequested, this, [this, forget](QPoint point) {
        auto item = m_Recent->itemAt(point);
        if (!item) return;
        const auto path = item->data(Qt::UserRole).toString();
        QMenu menu(this);
        menu.addAction(Studio::icon("folder_open"), tr("Open project"), this, [this, path] { openProject(path); });
        menu.addAction(Studio::icon("open_in_new"), tr("Show in file manager"), this,
                       [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); });
        menu.addAction(Studio::icon("content_copy"), tr("Copy path"), this,
                       [this, path] { Studio::copyText(this, QDir::toNativeSeparators(path)); });
        menu.addSeparator();
        menu.addAction(Studio::icon("close"), tr("Remove from recent projects"), this,
                       [forget, path] { forget(path); });
        menu.exec(m_Recent->viewport()->mapToGlobal(point));
    });
    recentLayout->addWidget(m_Recent);
    layout->addWidget(m_RecentPanel);
    refreshRecent();
    auto links = new QWidget(body);
    links->setObjectName("WelcomeLinks");
    auto bottom = new QHBoxLayout(links);
    bottom->setContentsMargins(0, 8, 0, 0);
    bottom->setSpacing(4);
    bottom->addWidget(Studio::button(m_ActionFile, links, true));
    bottom->addWidget(Studio::button(m_DockDevices->toggleViewAction(), links, true));
    bottom->addStretch();
    auto commands = Studio::button(m_ActionCommands, links, true);
    bottom->addWidget(commands);
    m_ActionCommands->setIconText(tr("Commands"));
    commands->setProperty("showShortcut", true);
    layout->addWidget(links);
    center->addStretch();
    auto row = new QHBoxLayout;
    row->addStretch();
    row->addWidget(body, 10);
    row->addStretch();
    center->addLayout(row);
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
        auto item = new QListWidgetItem(Studio::icon("folder"), QFileInfo(path).fileName(), m_Recent);
        item->setData(Qt::AccessibleDescriptionRole, QDir::toNativeSeparators(path));
        item->setData(Qt::UserRole, path);
        item->setToolTip(QDir::toNativeSeparators(path));
    }
    m_RecentPanel->setVisible(m_Recent->count() > 0);
    if (m_Recent->count()) {
        m_Recent->ensurePolished();
        m_Recent->setFixedHeight(2 * m_Recent->frameWidth() + m_Recent->sizeHintForRow(0) * qMin(4, m_Recent->count()));
    }
}

namespace {
enum class DropTarget { None, Folder, Apk, Splits, Dex, File };

DropTarget dropTarget(const QMimeData *data, QString &path)
{
    const auto urls = data->urls();
    if (urls.size() != 1 || !urls.first().isLocalFile()) return DropTarget::None;
    path = urls.first().toLocalFile();
    const QFileInfo file(path);
    if (file.isDir()) return DropTarget::Folder;
    if (!file.isFile()) return DropTarget::None;
    const auto type = file.suffix().toLower();
    if (type == "apk") return DropTarget::Apk;
    if (type == "dex") return DropTarget::Dex;
    if (type == "apks" || type == "xapk" || type == "apkm" || type == "aab") return DropTarget::Splits;
    return DropTarget::File;
}
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    QString path, title;
    const auto target = dropTarget(event->mimeData(), path);
    if (target == DropTarget::None) return;
    if (m_Task && target != DropTarget::Folder && target != DropTarget::File) {
        statusBar()->showMessage(tr("Wait for the current task to finish before opening a package."), 4000);
        return;
    }
    switch (target) {
    case DropTarget::Folder: title = tr("Open project folder"); break;
    case DropTarget::Apk: title = tr("Open APK"); break;
    case DropTarget::Splits: title = tr("Inspect package"); break;
    case DropTarget::Dex: title = tr("Open DEX"); break;
    case DropTarget::File: title = tr("Open file"); break;
    case DropTarget::None: return;
    }
    event->acceptProposedAction();
    m_DropHint->setGeometry(m_CentralStack->rect().adjusted(6, 6, -6, -6));
    const auto name = fontMetrics().elidedText(QFileInfo(path).fileName(), Qt::ElideMiddle,
                                                qMax(0, m_DropHint->width() - 90));
    m_DropLabel->setText("<big><b>" + title.toHtmlEscaped() + "</b></big><br>" + name.toHtmlEscaped());
    m_DropHint->raise();
    m_DropHint->show();
}

void MainWindow::dragLeaveEvent(QDragLeaveEvent *event)
{
    m_DropHint->hide();
    QMainWindow::dragLeaveEvent(event);
}

void MainWindow::dropEvent(QDropEvent *event)
{
    m_DropHint->hide();
    QString path;
    const auto target = dropTarget(event->mimeData(), path);
    if (target == DropTarget::None) return;
    event->acceptProposedAction();
    if (target == DropTarget::Folder) openProject(path);
    else if (target == DropTarget::File) openFile(path);
    else openApkFile(path);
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
    dialog.setObjectName("QuickOpen");
    dialog.resize(720, 460);
    auto layout = Studio::dialogLayout(&dialog);
    auto modes = new QTabBar(&dialog);
    modes->setObjectName("QuickModes");
    Studio::trackTabs(modes);
    modes->setAccessibleName(tr("Search scope"));
    modes->setToolTip(tr("Switch scope with %1").arg(QKeySequence(Qt::CTRL | Qt::Key_Tab).toString(QKeySequence::NativeText)));
    modes->setDrawBase(false);
    modes->setExpanding(false);
    modes->setUsesScrollButtons(true);
    const QString prefixes = "@#:>";
    modes->addTab(tr("Files"));
    modes->addTab(tr("@  Symbols"));
    modes->addTab(tr("#  Project symbols"));
    modes->addTab(tr(":  Line"));
    modes->addTab(tr(">  Commands"));
    layout->addWidget(modes);
    auto query = new QLineEdit(&dialog);
    query->setObjectName("QuickQuery");
    query->setAccessibleName(tr("Search files and commands"));
    query->setPlaceholderText(tr("Search by file name or path"));
    query->addAction(Studio::icon("search"), QLineEdit::LeadingPosition);
    query->setClearButtonEnabled(true);
    layout->addWidget(query);
    auto results = new QTreeWidget(&dialog);
    results->setAccessibleName(tr("Search results"));
    auto delegate = new MatchDelegate(results);
    results->setItemDelegate(delegate);
    results->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    results->setRootIsDecorated(false);
    results->setUniformRowHeights(true);
    results->setColumnCount(3);
    results->header()->setStretchLastSection(false);
    results->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    results->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    results->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    results->setTextElideMode(Qt::ElideMiddle);
    results->header()->hide();
    layout->addWidget(results, 1);
    auto empty = new QLabel(&dialog);
    empty->setObjectName("QuickEmpty");
    empty->setAlignment(Qt::AlignCenter);
    empty->setWordWrap(true);
    empty->setProperty("secondary", true);
    layout->addWidget(empty, 1);
    auto footer = new QHBoxLayout;
    auto hint = new QLabel(&dialog);
    hint->setProperty("secondary", true);
    footer->addWidget(hint, 1);
    auto keys = new QLabel(&dialog);
    keys->setProperty("secondary", true);
    footer->addWidget(keys);
    layout->addLayout(footer);

    struct Entry {
        QString name, detail;
        QVariant target;
        QIcon icon;
        QString key = {};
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
            actions.append({action->text().remove('&'), menu->title().remove('&'),
                            QVariant::fromValue(action), action->icon(), shortcut(action)});
        }
    }
    const auto search = [&] {
        results->clear();
        QString text = query->text().trimmed();
        const auto mode = !text.isEmpty() && prefixes.contains(text.front()) ? text.front() : QChar();
        const QSignalBlocker sync(modes);
        modes->setCurrentIndex(mode.isNull() ? 0 : prefixes.indexOf(mode) + 1);
        results->setColumnHidden(2, mode != '>');
        results->header()->setSectionResizeMode(1, mode == '@' || mode == '>'
            ? QHeaderView::ResizeToContents : QHeaderView::Stretch);
        if (!mode.isNull()) text = text.mid(1).trimmed();
        text.replace('\\', '/');
        delegate->term = text;
        struct Hit { int score; Entry entry; };
        QList<Hit> hits;
        auto add = [&](const Entry &entry, int bonus = 0) {
            int score = 0;
            if (entry.name.compare(text, Qt::CaseInsensitive) == 0) score = 1000;
            else if (entry.name.startsWith(text, Qt::CaseInsensitive)) score = 700;
            else if (entry.name.contains(text, Qt::CaseInsensitive)) score = 500;
            else if (entry.detail.contains(text, Qt::CaseInsensitive) || entry.key.contains(text, Qt::CaseInsensitive)) score = 300;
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
        if (mode == '>') {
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
            auto detail = entry.detail;
            if (entry.target.typeId() == QMetaType::QString && !entry.target.toString().startsWith("inspect:/")) {
                const auto parent = QFileInfo(detail).absolutePath();
                detail = !folder.isEmpty() && (parent == folder || parent.startsWith(folder + '/'))
                    ? QDir(folder).dirName() + parent.mid(folder.size()) : QDir::toNativeSeparators(parent);
            }
            auto item = new QTreeWidgetItem(results, {entry.name, detail, entry.key});
            auto icon = entry.icon;
            if (icon.isNull() && entry.target.typeId() == QMetaType::QString) icon = Studio::fileIcon(QFileInfo(entry.detail));
            if (icon.isNull() && mode == '>') icon = Studio::icon("keyboard_command_key");
            item->setIcon(0, icon);
            item->setForeground(1, Studio::muted());
            item->setForeground(2, Studio::muted());
            item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
            item->setToolTip(0, entry.name.toHtmlEscaped());
            item->setToolTip(1, entry.detail.toHtmlEscaped());
            item->setData(0, Qt::UserRole, entry.target);
        }
        results->setCurrentItem(results->topLevelItem(0));
        results->setVisible(count > 0);
        empty->setVisible(!count);
        if (!count) {
            QString message = tr("No matches. Try a shorter query or switch scope.");
            if (pending) message = tr("Indexing project…");
            else if ((mode == ':' || mode == '@') && !edit) message = tr("Open a text file to search within it.");
            else if (mode == ':') message = tr("Enter a line number from 1 to %1.").arg(edit->blockCount());
            else if (mode == '#' && folder.isEmpty()) message = tr("Open a project to search its Smali symbols.");
            else if (mode == '@' && text.isEmpty()) message = tr("No symbols in this file.");
            else if (mode.isNull() && text.isEmpty()) message = tr("Open a folder or switch to Commands to get started.");
            empty->setText(message);
        }
        hint->setText(pending ? tr("Indexing project…") : count == 80 ? tr("Top 80 results")
            : count == 1 ? tr("1 result") : tr("%1 results").arg(count));
        keys->setText(count ? mode == '>' ? tr("↑ ↓  Navigate      Enter  Run      Esc  Close")
            : tr("↑ ↓  Navigate      Enter  Open      Esc  Close") : tr("Esc  Close"));
    };
    connect(modes, &QTabBar::currentChanged, &dialog, [&](int index) {
        auto text = query->text().trimmed();
        if (!text.isEmpty() && prefixes.contains(text.front())) text = text.mid(1).trimmed();
        const auto prefix = index > 0 ? QString(prefixes.at(index - 1)) + " " : QString();
        query->setText(prefix + text);
        query->setFocus();
        if (!text.isEmpty()) query->setSelection(prefix.size(), text.size());
    });
    connect(&lookup, &QFutureWatcherBase::finished, &dialog, [&] {
        if (!lookup.isCanceled()) {
            symbols = lookup.result();
            search();
        }
    });
    auto indexReady = connect(&m_FileIndexJob, &QFutureWatcherBase::finished, &dialog, [&] {
        if (modes->currentIndex() == 0) search();
    });
    connect(query, &QLineEdit::textChanged, &dialog, search);
    connect(query, &QLineEdit::returnPressed, &dialog, [&] { if (results->currentItem()) dialog.accept(); });
    connect(results, &QTreeWidget::itemActivated, &dialog, &QDialog::accept);
    for (int step : {-1, 1}) {
        auto cycle = new QShortcut(step > 0 ? QKeySequence(Qt::CTRL | Qt::Key_Tab)
                                            : QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Tab), &dialog);
        connect(cycle, &QShortcut::activated, modes, [modes, step] {
            modes->setCurrentIndex((modes->currentIndex() + modes->count() + step) % modes->count());
        });
    }
    for (auto key : {Qt::Key_Up, Qt::Key_Down, Qt::Key_PageUp, Qt::Key_PageDown}) {
        auto move = new QShortcut(QKeySequence(key), query);
        move->setContext(Qt::WidgetShortcut);
        connect(move, &QShortcut::activated, &dialog, [results, key] {
            auto current = results->currentItem();
            if (!current) return;
            const int page = qMax(1, results->viewport()->height() / qMax(1, results->visualItemRect(current).height()) - 1);
            const int delta = key == Qt::Key_Up ? -1 : key == Qt::Key_Down ? 1 : key == Qt::Key_PageUp ? -page : page;
            const int index = qBound(0, results->indexOfTopLevelItem(current) + delta, results->topLevelItemCount() - 1);
            results->setCurrentItem(results->topLevelItem(index));
        });
    }
    if (commands || (initial.isEmpty() && !m_TabEditors->count() && !m_ProjectsTree->topLevelItemCount())) {
        query->setText("> ");
    } else if (!initial.isEmpty()) {
        query->setText(initial);
    } else {
        search();
    }
    query->setFocus();
    const auto accepted = dialog.exec() == QDialog::Accepted;
    disconnect(indexReady);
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
