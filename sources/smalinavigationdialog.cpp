#include "studio.h"
#include "smalinavigationdialog.h"
#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QShortcut>
#include <QSortFilterProxyModel>
#include <QStringListModel>
#include <QVBoxLayout>
#include <QTreeWidget>
#include <QHeaderView>
#include <algorithm>

SmaliNavigationDialog::SmaliNavigationDialog(Smali::Lookup lookup, QWidget *parent)
    : QDialog(parent), m_Lookup(lookup)
{
    resize(720, 420);
    auto layout = Studio::dialogLayout(this);
    auto filter = new QLineEdit(this);
    filter->setPlaceholderText(lookup == Smali::Lookup::Symbols ? tr("Filter symbols") : tr("Filter results"));
    filter->setClearButtonEnabled(true);
    filter->setAccessibleName(filter->placeholderText());
    filter->addAction(Studio::icon("search"), QLineEdit::LeadingPosition);
    layout->addWidget(filter);
    m_Filter = new QSortFilterProxyModel(this);
    m_Filter->setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_List = new QListView(this);
    m_List->setModel(m_Filter);
    m_List->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_List->setUniformItemSizes(true);
    m_List->setAlternatingRowColors(true);
    layout->addWidget(m_List);
    m_Status = new QLabel(tr("Searching Smali files..."), this);
    layout->addWidget(m_Status);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Open | QDialogButtonBox::Cancel, this);
    m_Open = buttons->button(QDialogButtonBox::Open);
    m_Open->setEnabled(false);
    m_Open->setDefault(true);
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_List, &QListView::activated, this, &QDialog::accept);
    connect(filter, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_Filter->setFilterFixedString(text);
        if (m_Filter->sourceModel()) {
            refreshSelection();
        }
    });
    for (const auto key : {Qt::Key_Up, Qt::Key_Down}) {
        auto shortcut = new QShortcut(QKeySequence(key), filter);
        shortcut->setContext(Qt::WidgetShortcut);
        connect(shortcut, &QShortcut::activated, this, [this, key] {
            const int row = m_List->currentIndex().row() + (key == Qt::Key_Up ? -1 : 1);
            if (row >= 0 && row < m_Filter->rowCount()) {
                m_List->setCurrentIndex(m_Filter->index(row, 0));
            }
        });
    }
    connect(this, &QDialog::rejected, &m_Watcher, &QFutureWatcherBase::cancel);
    connect(&m_Watcher, &QFutureWatcherBase::finished, this, [this] {
        if (!m_Watcher.isCanceled()) {
            setMatches(m_Watcher.result());
        }
    });
}

void SmaliNavigationDialog::showLocations(const QString &root, const QString &title, const Insight::Hits &hits)
{
    m_Root = root;
    setWindowTitle(title);
    setMatches(hits.rows, hits.descriptions);
}

void SmaliNavigationDialog::showDiagnostics(const QList<Smali::Diagnostic> &problems)
{
    setWindowTitle(tr("Smali diagnostics"));
    QList<SearchMatch> matches;
    QStringList descriptions;
    for (const auto &problem : problems) {
        matches << problem.location;
        descriptions << problem.message;
    }
    setMatches(matches, descriptions);
    if (matches.isEmpty()) {
        m_Status->setText(tr("No Smali issues detected."));
    }
}

void SmaliNavigationDialog::showSymbols(const QString &path, const QString &source)
{
    setWindowTitle(tr("Go to symbol"));
    setMatches(Smali::symbols(path, source));
}

void SmaliNavigationDialog::search(const QString &root, const QHash<QString, QString> &buffers, const QString &symbol, const Smali::Overview &data)
{
    m_Root = root;
    setWindowTitle((m_Lookup == Smali::Lookup::Definition ? tr("Definition of %1") : tr("References to %1")).arg(symbol));
    m_Watcher.setFuture(Smali::search(root, buffers, symbol, m_Lookup, data));
}

void SmaliNavigationDialog::setMatches(const QList<SearchMatch> &matches, const QStringList &descriptions)
{
    m_Matches = matches;
    QStringList rows;
    const QDir root(m_Root);
    for (const auto &match : matches) {
        const QString path = m_Root.isEmpty() ? QString() : root.relativeFilePath(match.filePath) + ":";
        const QString detail = descriptions.isEmpty() ? QString() : descriptions.at(rows.size()) + "    ";
        rows << path + QString::number(match.lineNumber) + "    " + detail + match.lineText.trimmed();
    }
    m_Filter->setSourceModel(new QStringListModel(rows, this));
    refreshSelection();
    if (m_Lookup == Smali::Lookup::Definition && matches.size() == 1 && m_Open->isEnabled()) {
        accept();
    }
}

void SmaliNavigationDialog::refreshSelection()
{
    const int count = m_Filter->rowCount();
    m_List->setCurrentIndex(m_Filter->index(0, 0));
    m_Open->setEnabled(count > 0);
    m_Status->setText(count ? tr("%1 of %2 results").arg(count).arg(m_Matches.size()) : tr("No matches found."));
}

SearchMatch SmaliNavigationDialog::selectedMatch() const
{
    return m_Matches.value(m_Filter->mapToSource(m_List->currentIndex()).row());
}

CallHierarchyDialog::CallHierarchyDialog(const QString &root, const QHash<QString, QString> &buffers,
                                         const QString &method, QWidget *parent, const Smali::Overview &data)
    : QDialog(parent), m_Root(root)
{
    setWindowTitle(tr("Call hierarchy"));
    resize(840, 480);
    auto layout = Studio::dialogLayout(this);
    auto title = new QLabel(method, this);
    title->setTextFormat(Qt::PlainText);
    title->setTextInteractionFlags(Qt::TextSelectableByMouse);
    title->setWordWrap(true);
    layout->addWidget(title);
    m_Tree = new QTreeWidget(this);
    m_Tree->setHeaderLabels({tr("Method"), tr("Call site")});
    m_Tree->header()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_Tree->setColumnWidth(0, 500);
    m_Tree->setAlternatingRowColors(true);
    m_Tree->setUniformRowHeights(true);
    m_Tree->setExpandsOnDoubleClick(false);
    layout->addWidget(m_Tree);
    auto status = new QLabel(tr("Reading Smali calls..."), this);
    layout->addWidget(status);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto open = buttons->addButton(tr("Open call site"), QDialogButtonBox::AcceptRole);
    open->setEnabled(false);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_Tree, &QTreeWidget::itemExpanded, this, &CallHierarchyDialog::expand);
    connect(m_Tree, &QTreeWidget::currentItemChanged, this, [open](QTreeWidgetItem *item) {
        open->setEnabled(item && item->parent());
    });
    connect(m_Tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) {
        if (item->parent()) {
            accept();
        } else {
            item->setExpanded(!item->isExpanded());
        }
    });
    connect(this, &QDialog::rejected, &m_Watcher, &QFutureWatcherBase::cancel);
    connect(&m_Watcher, &QFutureWatcherBase::finished, this, [this, method, status, title] {
        if (m_Watcher.isCanceled()) {
            return;
        }
        m_Graph = m_Watcher.result();
        const auto resolved = m_Graph.data.resolve(method);
        title->setText(resolved);
        for (bool incoming : {true, false}) {
            const int count = m_Graph.edges(resolved, incoming).size();
            auto group = new QTreeWidgetItem(m_Tree, {(incoming ? tr("Callers (%1)") : tr("Callees (%1)")).arg(count)});
            group->setData(0, Qt::UserRole, resolved);
            group->setData(1, Qt::UserRole, incoming);
            if (count) {
                group->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
                group->setExpanded(true);
            }
        }
        status->setText(tr("Possible targets depend on the runtime type. Open a row to jump to the call site."));
    });
    m_Watcher.setFuture(Smali::callGraph(root, buffers, data));
}

void CallHierarchyDialog::expand(QTreeWidgetItem *item)
{
    if (item->childCount()) {
        return;
    }
    const bool incoming = item->data(1, Qt::UserRole).toBool();
    const auto entries = m_Graph.edges(item->data(0, Qt::UserRole).toString(), incoming);
    for (const auto &entry : entries) {
        const int index = entry.site;
        const auto &call = m_Graph.sites.at(index);
        const auto &method = entry.method;
        bool cycle = false;
        for (auto parent = item; parent; parent = parent->parent()) {
            if (parent->data(0, Qt::UserRole).toString() == method) {
                cycle = true;
                break;
            }
        }
        const auto location = QDir(m_Root).relativeFilePath(call.site.filePath) + ":" + QString::number(call.site.lineNumber);
        const auto label = (entry.possible ? tr("Possible · %1").arg(method) : method);
        auto child = new QTreeWidgetItem(item, {label + (cycle ? tr(" (recursive)") : QString()), location});
        child->setData(0, Qt::UserRole, method);
        child->setData(1, Qt::UserRole, incoming);
        child->setData(0, Qt::UserRole + 1, index);
        child->setToolTip(0, method.toHtmlEscaped());
        child->setToolTip(1, location.toHtmlEscaped());
        if (!cycle && (incoming ? m_Graph.incoming.contains(method) || m_Graph.overriddenBy.contains(method)
                               : m_Graph.outgoing.contains(method))) {
            child->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
        }
    }
}

SearchMatch CallHierarchyDialog::selectedMatch() const
{
    const auto item = m_Tree->currentItem();
    return item && item->parent() ? m_Graph.sites.at(item->data(0, Qt::UserRole + 1).toInt()).site : SearchMatch{};
}

TypeHierarchyDialog::TypeHierarchyDialog(const Smali::Overview &data, const QString &type, QWidget *parent)
    : QDialog(parent), m_Data(data)
{
    setWindowTitle(tr("Type hierarchy"));
    resize(760, 440);
    auto layout = Studio::dialogLayout(this);
    m_Tree = new QTreeWidget(this);
    m_Tree->setHeaderLabels({tr("Class or interface"), tr("Declared in")});
    m_Tree->setColumnWidth(0, 460);
    m_Tree->setExpandsOnDoubleClick(false);
    m_Tree->setAccessibleName(tr("Type hierarchy"));
    layout->addWidget(m_Tree);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Open | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttons);
    auto open = buttons->button(QDialogButtonBox::Open);
    open->setEnabled(false);
    connect(m_Tree, &QTreeWidget::itemExpanded, this, &TypeHierarchyDialog::expand);
    connect(m_Tree, &QTreeWidget::currentItemChanged, this, [this, open] {
        open->setEnabled(!selectedMatch().filePath.isEmpty());
    });
    connect(m_Tree, &QTreeWidget::itemActivated, this, [this] {
        if (!selectedMatch().filePath.isEmpty()) {
            accept();
        }
    });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    for (bool up : {true, false}) {
        const auto title = up ? tr("Parents and interfaces") : tr("Subclasses and implementers");
        auto root = new QTreeWidgetItem(m_Tree, {title + "   " + type});
        root->setData(0, Qt::UserRole, type);
        root->setData(1, Qt::UserRole, up);
        expand(root);
        if (!root->childCount()) {
            new QTreeWidgetItem(root, {tr("None found")});
        }
        root->setExpanded(true);
    }
}

void TypeHierarchyDialog::expand(QTreeWidgetItem *item)
{
    if (item->childCount()) {
        return;
    }
    const bool up = item->data(1, Qt::UserRole).toBool();
    const auto &edges = up ? m_Data.parents : m_Data.children;
    auto names = edges.values(item->data(0, Qt::UserRole).toString());
    std::sort(names.begin(), names.end());
    for (const auto &name : names) {
        bool cycle = false;
        for (auto p = item; p; p = p->parent()) {
            if (p->data(0, Qt::UserRole).toString() == name) {
                cycle = true;
                break;
            }
        }
        const auto match = m_Data.definitions.value(name);
        const auto path = match.filePath.isEmpty() ? tr("External type") : QDir(m_Data.root).relativeFilePath(match.filePath);
        auto child = new QTreeWidgetItem(item, {name + (cycle ? tr(" (cycle)") : QString()), path});
        child->setData(0, Qt::UserRole, name);
        child->setData(1, Qt::UserRole, up);
        child->setToolTip(1, path.toHtmlEscaped());
        if (!cycle && edges.contains(name)) {
            child->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
        }
    }
}

SearchMatch TypeHierarchyDialog::selectedMatch() const
{
    auto item = m_Tree->currentItem();
    return item ? m_Data.definitions.value(item->data(0, Qt::UserRole).toString()) : SearchMatch{};
}
