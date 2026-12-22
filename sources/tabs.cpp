#include "mainwindow.h"
#include <QMenuBar>
#include "sourcecodeedit.h"
#include "studio.h"
#include <QApplication>
#include <QDir>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QMenu>
#include <QMouseEvent>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QSettings>
#include <QStatusBar>
#include <QTabBar>

namespace {
// Leave the native button in place so a hover never changes tab widths.
void showTabActions(QTabBar *bar, int hovered)
{
    for (int i = 0; i < bar->count(); ++i) {
        auto close = bar->tabButton(i, QTabBar::RightSide);
        if (!close) close = bar->tabButton(i, QTabBar::LeftSide);
        if (!close) continue;
        auto effect = qobject_cast<QGraphicsOpacityEffect *>(close->graphicsEffect());
        const bool visible = i == hovered || i == bar->currentIndex() || close->hasFocus();
        if (!effect) {
            effect = new QGraphicsOpacityEffect(close);
            effect->setOpacity(visible ? 1.0 : 0.0);
            close->setGraphicsEffect(effect);
        }
        // An invisible close target should select the tab just like its label.
        close->setAttribute(Qt::WA_TransparentForMouseEvents, !visible);
        auto fade = effect->findChild<QPropertyAnimation *>();
        if (!visible || i == bar->currentIndex() || close->hasFocus() || qApp->property("reducedMotion").toBool()) {
            if (fade) fade->stop();
            effect->setOpacity(visible ? 1.0 : 0.0);
        } else if (effect->opacity() == 0) {
            if (!fade) {
                fade = new QPropertyAnimation(effect, "opacity", effect);
                fade->setDuration(100);
                fade->setEasingCurve(QEasingCurve::OutCubic);
                fade->setStartValue(0.0);
                fade->setEndValue(1.0);
            }
            fade->start();
        }
    }
}
}

void MainWindow::setupTabs()
{
    auto bar = m_TabEditors->tabBar();
    bar->setAttribute(Qt::WA_Hover);
    bar->installEventFilter(this);
    connect(bar, &QTabBar::currentChanged, bar, [bar] {
        showTabActions(bar, bar->underMouse() ? bar->tabAt(bar->mapFromGlobal(QCursor::pos())) : -1);
    });
    bar->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(bar, &QTabBar::tabBarDoubleClicked, this, [this](int index) {
        if (index < 0) return;
        auto widget = m_TabEditors->widget(index);
        if (widget == m_PreviewTab) keepTab(widget);
        else toggleFocusMode();
    });
    connect(bar, &QWidget::customContextMenuRequested, this, [this, bar](const QPoint &point) {
        const int index = bar->tabAt(point);
        if (index < 0) return;
        const auto path = tabId(index);
        QMenu menu;
        if (m_TabEditors->widget(index) == m_PreviewTab) {
            menu.addAction(tr("Keep open"), this, [this, index] { keepTab(m_TabEditors->widget(index)); });
        }
        menu.addAction(m_Pinned.contains(path) ? tr("Unpin tab") : tr("Pin tab"), this, [this, path, index, bar] {
            auto widget = m_TabEditors->widget(index);
            keepTab(widget);
            if (!m_Pinned.remove(path)) {
                m_Pinned.insert(path);
                bar->moveTab(index, m_Pinned.size() - 1);
            }
            updateTab(widget);
        });
        if (qobject_cast<SourceCodeEdit *>(m_TabEditors->widget(index))) {
            for (auto direction : {Qt::Horizontal, Qt::Vertical}) {
                menu.addAction(direction == Qt::Horizontal ? tr("Split right") : tr("Split below"),
                               this, [this, index, direction] {
                    m_SplitActive = false;
                    m_TabEditors->setCurrentIndex(index);
                    splitEditor(direction);
                });
            }
        }
        menu.addSeparator();
        menu.addAction(tr("Close"), this, [this, index] { handleTabCloseRequested(index); });
        for (bool right : {false, true}) {
            menu.addAction(right ? tr("Close tabs to the right") : tr("Close other tabs"),
                           this, [this, index, right] {
                for (int i = m_TabEditors->count() - 1; i >= 0; --i) {
                    if (i == index || (right && i < index) || m_Pinned.contains(tabId(i))) continue;
                    if (!confirmClose(i)) break;
                    removeTab(i);
                }
            });
        }
        menu.exec(bar->mapToGlobal(point));
    });
    connect(m_TabEditors, &QTabWidget::currentChanged, this, [this](int index) {
        auto edit = qobject_cast<SourceCodeEdit *>(m_TabEditors->widget(index));
        if (m_LastEditor && m_LastEditor != edit && m_TabEditors->indexOf(m_LastEditor) >= 0 && !m_Navigating) {
            remember(m_LastEditor->textCursor());
        }
        m_LastEditor = edit;
        auto current = m_TabEditors->widget(index);
        const auto id = edit ? edit->filePath() : current ? current->property("workspaceId").toString() : QString();
        if (!id.isEmpty()) {
            m_RecentTabs.removeAll(id);
            m_RecentTabs.prepend(id);
            m_RecentTabs = m_RecentTabs.mid(0, 100);
        }
    });
    connect(m_ProjectsTree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item) {
        if (item->data(0, Qt::UserRole + 1).toInt() == File) {
            previewFile(item->data(0, Qt::UserRole + 2).toString());
        }
    });
    auto menu = new QMenu(m_Breadcrumb);
    m_Breadcrumb->setMenu(menu);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        auto edit = activeEditor();
        const auto file = edit ? edit->filePath() : m_TabEditors->tabToolTip(m_TabEditors->currentIndex());
        auto dir = QFileInfo(file).dir();
        const auto root = projectForFile(file);
        for (auto folder = dir; !root.isEmpty(); ) {
            const auto path = folder.absolutePath();
            menu->addAction(Studio::icon("folder"), folder.dirName(), this, [this, path] {
                revealFolder(path);
            });
            if (path == root || !folder.cdUp()) break;
        }
        auto siblings = menu->addMenu(tr("Files in %1").arg(dir.dirName()));
        connect(siblings, &QMenu::aboutToShow, siblings, [this, dir, siblings] {
            siblings->clear();
            for (const auto &name : dir.entryList(QDir::Files)) {
                siblings->addAction(name, this, [this, dir, name] { openFile(dir.filePath(name)); });
            }
        });
        if (edit && !edit->source()->outline().isEmpty()) {
            menu->addAction(tr("Classes and symbols…"), this, [this] { quickOpen(false, "@"); });
        }
    });
}

bool MainWindow::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_TaskBar && event->type() == QEvent::Resize) {
        auto layout = static_cast<QBoxLayout *>(m_TaskBar->layout());
        const bool stack = m_TaskBar->width() < 570;
        layout->setDirection(stack ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    }
    if (event->type() == QEvent::Leave && object == m_ProjectsTree->viewport() && m_RowAction) {
        m_RowAction->hide();
    }
    if (object == m_TabEditors->tabBar() && (event->type() == QEvent::HoverMove || event->type() == QEvent::HoverLeave)) {
        auto bar = m_TabEditors->tabBar();
        auto hover = static_cast<QHoverEvent *>(event);
        const int index = event->type() == QEvent::HoverLeave ? -1 : bar->tabAt(hover->position().toPoint());
        if (index != bar->tabAt(hover->oldPos())) showTabActions(bar, index);
    }
    if (object == m_TabEditors->tabBar() && (event->type() == QEvent::MouseButtonPress
            || event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::MouseMove)) {
        auto mouse = static_cast<QMouseEvent *>(event);
        const auto pt = mouse->position().toPoint();
        auto bar = m_TabEditors->tabBar();
        if (event->type() == QEvent::MouseButtonPress) {
            m_DragTab = nullptr;
            if (mouse->button() == Qt::MiddleButton) {
                const int index = bar->tabAt(pt);
                if (index >= 0) handleTabCloseRequested(index);
                return true;
            }
            if (mouse->button() == Qt::LeftButton) {
                m_DragTab = qobject_cast<SourceCodeEdit *>(m_TabEditors->widget(bar->tabAt(pt)));
                m_TabPress = pt;
            }
        } else if (m_DragTab && event->type() == QEvent::MouseMove && (mouse->buttons() & Qt::LeftButton)) {
            if ((pt - m_TabPress).manhattanLength() >= QApplication::startDragDistance() && pt.y() > bar->height() + 15) {
                bar->setCursor(Qt::SplitHCursor);
                statusBar()->showMessage(tr("Drop near an editor edge to split the view."), 2000);
            } else {
                bar->unsetCursor();
            }
        } else if (event->type() == QEvent::MouseButtonRelease && m_DragTab) {
            auto target = m_DragTab;
            m_DragTab = nullptr;
            bar->unsetCursor();
            const QPoint p = m_Splitter->mapFromGlobal(mouse->globalPosition().toPoint());
            if (pt.y() > bar->height() + 15 && m_Splitter->rect().contains(p)) {
                const double x = double(p.x()) / m_Splitter->width();
                const double y = double(p.y()) / m_Splitter->height();
                const bool vertical = qMin(y, 1 - y) < qMin(x, 1 - x);
                const bool before = vertical ? y < 0.5 : x < 0.5;
                QTimer::singleShot(0, this, [this, target, vertical, before] {
                    if (!target || m_TabEditors->indexOf(target) < 0) return;
                    m_SplitActive = false;
                    m_TabEditors->setCurrentWidget(target);
                    splitEditor(vertical ? Qt::Vertical : Qt::Horizontal);
                    if (m_Split) m_Splitter->insertWidget(before ? 0 : 1, m_Split->parentWidget());
                });
            }
        }
    }
    return QMainWindow::eventFilter(object, event);
}

void MainWindow::updateTab(QWidget *widget)
{
    const int i = m_TabEditors->indexOf(widget);
    if (i < 0) return;
    const auto path = tabId(i);
    auto name = QFileInfo(path).fileName().replace("&", "&&");
    if (m_Pinned.contains(path)) name.prepend("◆  ");
    if (widget->property("smaliPath").isValid()) name += tr("  ·  Read-only");
    else if (widget == m_PreviewTab) name += tr("  ·  Preview");
    if (tabModified(widget)) name += "  ●";
    m_TabEditors->setTabText(i, name);
}

void MainWindow::keepTab(QWidget *widget)
{
    if (widget && m_PreviewTab == widget) {
        m_PreviewTab.clear();
        updateTab(widget);
    }
}

void MainWindow::previewFile(const QString &path)
{
    if (auto current = findTabWidget(path)) {
        m_SplitActive = false;
        m_TabEditors->setCurrentWidget(current);
        return;
    }
    auto previous = m_PreviewTab;
    QScopedValueRollback<bool> guard(m_Navigating, true);
    openFile(path);
    auto widget = findTabWidget(path);
    if (!widget) return;
    if (previous && !tabModified(previous) && m_PreviewTab == previous) {
        const int index = m_TabEditors->indexOf(previous);
        if (index >= 0) removeTab(index);
    }
    m_PreviewTab = widget;
    updateTab(widget);
}

void MainWindow::previewMatch(const SearchMatch &match)
{
    if (!QFileInfo(match.filePath).isFile()) return;
    previewFile(match.filePath);
    auto edit = qobject_cast<SourceCodeEdit *>(findTabWidget(match.filePath));
    if (!edit) return;
    auto block = edit->document()->findBlockByNumber(match.lineNumber - 1);
    if (block.isValid() && block.text() == match.lineText) {
        QTextCursor c(block);
        c.setPosition(block.position() + match.matchStart);
        c.setPosition(c.position() + match.matchLength, QTextCursor::KeepAnchor);
        edit->setTextCursor(c);
        edit->centerCursor();
    }
}

void MainWindow::remember(const QTextCursor &cursor)
{
    if (cursor.isNull() || m_Navigating || (!m_JumpHistory.isEmpty() && m_JumpHistory.last() == cursor)) return;
    if (m_JumpHistory.size() >= 100) m_JumpHistory.removeFirst();
    m_JumpHistory << cursor;
    m_Forward.clear();
    m_ActionBack->setEnabled(true);
    m_ActionForward->setEnabled(false);
}

void MainWindow::travel(bool forward)
{
    QScopedValueRollback<bool> guard(m_Navigating, true);
    auto &from = forward ? m_Forward : m_JumpHistory;
    auto &to = forward ? m_JumpHistory : m_Forward;
    while (!from.isEmpty()) {
        const auto cursor = from.takeLast();
        if (auto current = activeEditor(); current && current->textCursor() == cursor
                && current->textCursor().anchor() == cursor.anchor() && !from.isEmpty()) continue;
        for (int i = 0; i < m_TabEditors->count(); ++i) {
            auto edit = qobject_cast<SourceCodeEdit *>(m_TabEditors->widget(i));
            if (!edit || edit->document() != cursor.document()) continue;
            if (auto prior = activeEditor()) to.append(prior->textCursor());
            openFile(edit->filePath());
            edit->setTextCursor(cursor);
            edit->centerCursor();
            m_ActionBack->setEnabled(!m_JumpHistory.isEmpty());
            m_ActionForward->setEnabled(!m_Forward.isEmpty());
            return;
        }
    }
}

void MainWindow::toggleFocusMode()
{
    if (m_FocusState.isEmpty()) {
        m_FocusState = saveState(1);
        for (auto panel : findChildren<QDockWidget *>()) panel->hide();
        for (auto bar : findChildren<QToolBar *>()) bar->hide();
        statusBar()->showMessage(tr("Focus mode · Ctrl+Shift+F11 to restore panels"), 3500);
    } else {
        restoreState(m_FocusState, 1);
        m_FocusState.clear();
        if (property("zen").toBool()) {
            setProperty("zen",false);
            menuBar()->show();
            statusBar()->show();
            centralWidget()->setContentsMargins(0,0,0,0);
        }
    }
    if (auto edit = activeEditor()) edit->setFocus();
}

namespace {
QVariantMap location(SourceCodeEdit *edit)
{
    return {{"position", edit->textCursor().position()}, {"top", edit->verticalScrollBar()->value()},
            {"offset", edit->scrollOffset()}, {"left", edit->horizontalScrollBar()->value()}, {"folds", edit->foldedRows()}};
}

void restoreLocation(SourceCodeEdit *edit, const QVariantMap &state)
{
    if (state.isEmpty()) return;
    auto cursor = edit->textCursor();
    cursor.setPosition(qBound(0, state.value("position").toInt(), edit->document()->characterCount() - 1));
    edit->setTextCursor(cursor);
    if (edit == edit->source()) edit->restoreFolds(state.value("folds").toList());
    edit->restoreScroll(state.value("top").toInt(), state.value("offset").toInt());
    edit->horizontalScrollBar()->setValue(state.value("left").toInt());
}
}

void MainWindow::saveSession()
{
    QSettings s;
    QVariantMap tabs;
    QStringList expanded, roots;
    for (QTreeWidgetItemIterator it(m_ProjectsTree); *it; ++it) {
        const auto path = (*it)->data(0, Qt::UserRole + 2).toString();
        if (!(*it)->parent()) roots.append(path);
        if ((*it)->isExpanded()) expanded.append(path);
    }
    for (int i = 0; i < m_TabEditors->count(); ++i) {
        if (auto edit = qobject_cast<SourceCodeEdit *>(m_TabEditors->widget(i))) {
            tabs.insert(edit->filePath(), location(edit));
        }
    }
    s.setValue("project_roots", roots);
    s.setValue("expanded_folders", expanded);
    s.setValue("open_project", activeProjectFolder());
    s.setValue("tab_locations", tabs);
    s.setValue("pinned_files", m_Pinned.values());
    s.setValue("recent_files", m_RecentTabs);
    s.setValue("split_file", m_Split ? m_Split->filePath() : QString());
    if (m_Split) {
        s.setValue("split_location", location(m_Split));
        s.setValue("split_state", m_Splitter->saveState());
        s.setValue("split_first", m_Splitter->indexOf(m_Split->parentWidget()) == 0);
    }
}

void MainWindow::restoreSession()
{
    QSettings s;
    const auto files = s.value("open_files").toStringList();
    const auto active = s.value("active_file").toString();
    const auto project = s.value("open_project").toString();
    auto roots = s.value("project_roots").toStringList();
    if (roots.isEmpty() && !project.isEmpty() && !files.isEmpty()) roots << project;
    QScopedValueRollback<bool> guard(m_Navigating, true);
    for (auto it = roots.crbegin(); it != roots.crend(); ++it) {
        if (QDir(*it).exists()) openProject(*it, true);
    }
    if (auto item = treeItem(project)) m_ProjectsTree->setCurrentItem(item);
    const auto expanded = s.value("expanded_folders").toStringList();
    if (s.contains("expanded_folders")) m_ProjectsTree->collapseAll();
    for (const auto &folder : expanded) {
        if (auto node = treeItem(folder)) node->setExpanded(true);
    }
    const auto tabs = s.value("tab_locations").toMap();
    const auto pins = s.value("pinned_files").toStringList();
    m_SavedInspections = s.value("inspections").toMap();
    for (const auto &path : files) {
        if (!reopenInspector(path)) {
            if (!QFileInfo(path).isFile()) continue;
            openFile(path);
        }
        auto widget = findTabWidget(path);
        if (auto edit = qobject_cast<SourceCodeEdit *>(widget)) restoreLocation(edit, tabs.value(path).toMap());
        if (widget && pins.contains(path)) {
            m_Pinned.insert(path);
            updateTab(widget);
        }
    }
    if (auto source = findTabWidget(s.value("split_file").toString())) {
        m_TabEditors->setCurrentWidget(source);
        splitEditor(Qt::Horizontal);
        if (m_Split) {
            if (s.value("split_first").toBool()) m_Splitter->insertWidget(0, m_Split->parentWidget());
            m_Splitter->restoreState(s.value("split_state").toByteArray());
            restoreLocation(m_Split, s.value("split_location").toMap());
        }
    }
    if (auto widget = findTabWidget(active)) {
        m_SplitActive = false;
        m_TabEditors->setCurrentWidget(widget);
        widget->setFocus();
    }
    m_RecentTabs = s.value("recent_files", m_RecentTabs).toStringList();
}
