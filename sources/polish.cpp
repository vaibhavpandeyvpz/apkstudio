#include "mainwindow.h"
#include "sourcecodeedit.h"
#include "studio.h"
#include <QApplication>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QTabBar>
#include <QToolButton>

namespace {
void fadeIn(QWidget *widget)
{
    if (qApp->property("reducedMotion").toBool() || !widget || !widget->isVisible()) return;
    auto effect = new QGraphicsOpacityEffect(widget);
    widget->setGraphicsEffect(effect);
    auto transition = new QPropertyAnimation(effect, "opacity", effect);
    transition->setStartValue(0.68);
    transition->setEndValue(1.0);
    transition->setEasingCurve(QEasingCurve::OutCubic);
    transition->setDuration(105);
    QObject::connect(transition, &QPropertyAnimation::finished, widget, [widget, effect] {
        if (widget->graphicsEffect() == effect) widget->setGraphicsEffect(nullptr);
    }, Qt::QueuedConnection);
    transition->start();
}

class ToolbarHover final : public QObject
{
public:
    using QObject::QObject;
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::Enter) fadeIn(qobject_cast<QToolButton *>(object));
        return false;
    }
};

QLabel *badge(QToolBar *rail, QAction *action)
{
    auto button = rail->widgetForAction(action);
    auto label = new QLabel(button);
    label->setObjectName("Badge");
    label->setAlignment(Qt::AlignCenter);
    label->setAttribute(Qt::WA_TransparentForMouseEvents);
    label->move(0, 0);
    label->hide();
    return label;
}
}

void MainWindow::applyPreferences()
{
    const bool reduce = QSettings().value("reduce_motion", false).toBool();
    qApp->setProperty("reducedMotion", reduce);
    setAnimated(!reduce);
    for (auto list : findChildren<QAbstractItemView *>()) {
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    }
}

void MainWindow::setupPolish()
{
    applyPreferences();
    // Keep a way to open a project or file within each empty tool window.
    const auto emptyAction = [](QDockWidget *dock, QAbstractItemModel *model, QAction *action) {
        auto button = Studio::button(action, dock->widget(), true);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        dock->widget()->layout()->addWidget(button);
        auto refresh = [button, model] { button->setVisible(model->rowCount() == 0); };
        connect(model, &QAbstractItemModel::rowsInserted, button, refresh);
        connect(model, &QAbstractItemModel::rowsRemoved, button, refresh);
        connect(model, &QAbstractItemModel::modelReset, button, refresh);
        refresh();
    };
    emptyAction(m_DockProject, m_ProjectsTree->model(), m_ActionFolder);
    emptyAction(m_DockFiles, m_ModelOpenFiles, m_ActionQuickOpen);
    emptyAction(m_DockOutline, m_Outline->model(), m_ActionQuickOpen);
    auto rail = findChild<QToolBar *>("ToolWindows");
    m_ProblemBadge = badge(rail, m_DockProblems->toggleViewAction());
    m_TaskBadge = badge(rail, m_DockConsole->toggleViewAction());
    m_TaskBadge->setObjectName("ActivityDot");
    m_TaskBadge->setFixedSize(9, 9);
    m_TaskBadge->move(2, 2);
    for (auto panel : findChildren<QDockWidget *>()) {
        connect(panel, &QDockWidget::visibilityChanged, panel, [panel](bool visible) {
            if (visible) fadeIn(panel->titleBarWidget());
        });
    }
    auto hover = new ToolbarHover(this);
    for (auto bar : {rail, m_MainToolBar}) {
        for (auto button : bar->findChildren<QToolButton *>()) {
            if (button->accessibleName().isEmpty()) button->setAccessibleName(button->toolTip());
            button->setFocusPolicy(Qt::StrongFocus);
            button->installEventFilter(hover);
        }
    }
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *widget) {
        if (!widget || !isAncestorOf(widget)) return;
        if (auto input = qobject_cast<QLineEdit *>(widget)) fadeIn(input);
        if (!m_Split) return;
        if (widget == m_Split || widget == m_TabEditors->currentWidget()) {
            auto header = m_Split->parentWidget()->findChild<QLabel *>("SplitTitle");
            if (header) {
                const bool secondary = widget == m_Split;
                header->setStyleSheet(secondary ? "color: " + palette().link().color().name()
                    + ";font-weight:600;border-bottom:2px solid " + palette().link().color().name() + ";"
                    : "border-bottom:2px solid transparent;");
                m_TabEditors->tabBar()->setStyleSheet(secondary ? "QTabBar::tab:selected { border-bottom-color: transparent; }" : "");
            }
        }
    });
    m_ProjectsTree->setMouseTracking(true);
    auto viewport = m_ProjectsTree->viewport();
    m_RowAction = new QToolButton(viewport);
    m_RowAction->setObjectName("RowAction");
    m_RowAction->setText("•••");
    m_RowAction->setAccessibleName(tr("File actions"));
    m_RowAction->setToolTip(tr("File actions"));
    m_RowAction->hide();
    viewport->installEventFilter(this);
    connect(m_ProjectsTree, &QTreeWidget::itemEntered, this, [this](QTreeWidgetItem *item) {
        auto rect = m_ProjectsTree->visualItemRect(item);
        m_RowAction->setGeometry(m_ProjectsTree->viewport()->width() - 30, rect.top(), 28, rect.height());
        m_RowAction->show();
        m_RowAction->raise();
        fadeIn(m_RowAction);
    });
    connect(m_RowAction, &QToolButton::clicked, this, [this] {
        auto point = m_RowAction->geometry().center();
        m_RowAction->hide();
        handleTreeContextMenu(point);
    });
    connect(m_ProjectsTree->verticalScrollBar(), &QScrollBar::valueChanged, m_RowAction, &QWidget::hide);
    connect(m_ProjectsTree->model(), &QAbstractItemModel::rowsAboutToBeRemoved, m_RowAction, &QWidget::hide);
    connect(m_ProjectsTree, &QTreeWidget::itemCollapsed, m_RowAction, &QWidget::hide);
    connect(m_ProjectsTree, &QTreeWidget::itemExpanded, m_RowAction, &QWidget::hide);
    auto context = new QShortcut(Qt::SHIFT | Qt::Key_F10, m_ProjectsTree);
    context->setContext(Qt::WidgetShortcut);
    connect(context, &QShortcut::activated, this, [this] {
        if (auto item = m_ProjectsTree->currentItem()) handleTreeContextMenu(m_ProjectsTree->visualItemRect(item).center());
    });
}
