#include "mainwindow.h"
#include "sourcecodeedit.h"
#include "studio.h"
#include <QApplication>
#include <QPainter>
#include <QClipboard>
#include <QPropertyAnimation>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QTabBar>
#include <QToolButton>

namespace {
// Keep text, focus rings and hit targets stationary. Only the small accent moves.
class AccentMark final : public QWidget
{
public:
    explicit AccentMark(QWidget *host) : QWidget(host), slide(this, "geometry")
    {
        setObjectName("AccentMark");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
        slide.setDuration(145);
        slide.setEasingCurve(QEasingCurve::OutCubic);
        hide();
        host->installEventFilter(this);
    }

    void activate(bool on)
    {
        active = on;
        place(true);
    }

    void place(bool animate)
    {
        auto host = parentWidget();
        QRect next;
        if (auto bar = qobject_cast<QTabBar *>(host)) {
            if (bar->currentIndex() >= 0 && !bar->property("inactiveSplit").toBool()) {
                const auto tab = bar->tabRect(bar->currentIndex());
                next = QRect(tab.x() + 1, tab.bottom() - 1, tab.width() - 2, 2);
            }
        } else if (active) {
            const int h = qMin(20, host->height() - 8);
            next = QRect(host->isRightToLeft() ? host->width() - 4 : 1, (host->height() - h) / 2, 3, h);
        }
        if (next == target) return;
        target = next;
        slide.stop();
        if (target.isEmpty()) {
            hide();
            return;
        }
        const bool vertical = target.width() == 3;
        if (animate && host->isVisible() && (vertical || isVisible()) && !qApp->property("reducedMotion").toBool()) {
            slide.setStartValue(vertical ? QRect(next.x(), next.center().y(), 3, 2) : geometry());
            slide.setEndValue(next);
            slide.start();
        } else {
            setGeometry(next);
        }
        show();
        lower();
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        // Tab scrolling and elision can move a tab without changing its index.
        if (event->type() == QEvent::Resize || event->type() == QEvent::Show ||
            event->type() == QEvent::Paint || event->type() == QEvent::LayoutRequest) place(false);
        return false;
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(palette().link());
        p.drawRoundedRect(rect(), 1.5, 1.5);
    }

private:
    QPropertyAnimation slide;
    QRect target;
    bool active = false;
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

// Reuse one non-interactive confirmation per window. Never echo clipboard contents.
void Studio::copyText(QWidget *source, const QString &text)
{
    QPointer<QWidget> window = source->window();
    QApplication::clipboard()->setText(text);
    if (!window || !window->isVisible()) return;
    auto notice = window->findChild<QFrame *>("CopyNotice", Qt::FindDirectChildrenOnly);
    if (!notice) {
        notice = new QFrame(window);
        notice->setObjectName("CopyNotice");
        notice->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto row = new QHBoxLayout(notice);
        row->setContentsMargins(12, 7, 12, 7);
        row->setSpacing(7);
        auto icon = new QLabel;
        icon->setPixmap(Studio::icon("check").pixmap({16, 16}, window->devicePixelRatioF(), QIcon::Normal, QIcon::On));
        row->addWidget(icon);
        row->addWidget(new QLabel(QObject::tr("Copied to clipboard")));
        auto timer = new QTimer(notice);
        timer->setSingleShot(true);
        QObject::connect(timer, &QTimer::timeout, notice, &QWidget::deleteLater);
    }
    notice->adjustSize();
    const QPoint position((window->width() - notice->width()) / 2, window->height() - notice->height() - 46);
    notice->move(position);
    if (!notice->isVisible() && !qApp->property("reducedMotion").toBool()) {
        auto enter = new QPropertyAnimation(notice, "pos", notice);
        enter->setDuration(120);
        enter->setEasingCurve(QEasingCurve::OutCubic);
        enter->setStartValue(position + QPoint(0, 8));
        enter->setEndValue(position);
        enter->start(QAbstractAnimation::DeleteWhenStopped);
    }
    notice->show();
    notice->raise();
    notice->findChild<QTimer *>()->start(1400);
}

void Studio::trackTabs(QTabBar *bar)
{
    auto mark = new AccentMark(bar);
    QObject::connect(bar, &QTabBar::currentChanged, mark, [mark] { mark->place(true); });
}

QTabWidget *Studio::tabs(const QString &name, QWidget *parent)
{
    auto tabs = new QTabWidget(parent);
    tabs->setObjectName(name);
    trackTabs(tabs->tabBar());
    return tabs;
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
        auto title = panel->titleBarWidget();
        if (!title) continue;
        auto mark = new AccentMark(title);
        connect(qApp, &QApplication::focusChanged, mark, [mark, panel](QWidget *, QWidget *focus) {
            mark->activate(focus && (focus == panel || panel->isAncestorOf(focus)));
        });
    }
    for (auto bar : {rail, m_MainToolBar}) {
        for (auto button : bar->findChildren<QToolButton *>()) {
            if (button->accessibleName().isEmpty()) button->setAccessibleName(button->toolTip());
            button->setFocusPolicy(Qt::StrongFocus);
            if (bar == rail && button->isCheckable()) {
                auto mark = new AccentMark(button);
                mark->activate(button->isChecked());
                connect(button, &QToolButton::toggled, mark, &AccentMark::activate);
            }
        }
    }
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *widget) {
        if (!widget || !isAncestorOf(widget)) return;
        if (!m_Split) return;
        if (widget == m_Split || widget == m_TabEditors->currentWidget()) {
            auto header = m_Split->parentWidget()->findChild<QLabel *>("SplitTitle");
            if (header) {
                const bool secondary = widget == m_Split;
                header->setStyleSheet(secondary ? "color: " + palette().link().color().name()
                    + ";font-weight:600;border-bottom:2px solid " + palette().link().color().name() + ";"
                    : "border-bottom:2px solid transparent;");
                m_TabEditors->tabBar()->setProperty("inactiveSplit", secondary);
                m_TabEditors->tabBar()->update();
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
