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

SmaliNavigationDialog::SmaliNavigationDialog(Smali::Lookup lookup, QWidget *parent)
    : QDialog(parent), m_Lookup(lookup)
{
    resize(720, 420);
    auto layout = new QVBoxLayout(this);
    auto filter = new QLineEdit(this);
    filter->setPlaceholderText(lookup == Smali::Lookup::Symbols ? tr("Filter symbols") : tr("Filter by file or code"));
    filter->setClearButtonEnabled(true);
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

void SmaliNavigationDialog::showSymbols(const QString &path, const QString &source)
{
    setWindowTitle(tr("Go to symbol"));
    setMatches(Smali::symbols(path, source));
}

void SmaliNavigationDialog::search(const QString &root, const QHash<QString, QString> &buffers, const QString &symbol)
{
    m_Root = root;
    setWindowTitle((m_Lookup == Smali::Lookup::Definition ? tr("Definition of %1") : tr("References to %1")).arg(symbol));
    m_Watcher.setFuture(Smali::search(root, buffers, symbol, m_Lookup));
}

void SmaliNavigationDialog::setMatches(const QList<SearchMatch> &matches)
{
    m_Matches = matches;
    QStringList rows;
    const QDir root(m_Root);
    for (const auto &match : matches) {
        const QString path = m_Lookup == Smali::Lookup::Symbols ? QString() : root.relativeFilePath(match.filePath) + ":";
        rows << path + QString::number(match.lineNumber) + "    " + match.lineText.trimmed();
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
