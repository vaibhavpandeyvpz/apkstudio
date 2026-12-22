#include <QApplication>
#include <QStatusBar>
#include <QTabWidget>
#include "findinfilesdialog.h"
#include "mainwindow.h"
#include "sourcecodeedit.h"
#include "studio.h"
#include "searchpattern.h"
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDir>
#include <QMessageBox>
#include <QPromise>
#include <QPushButton>
#include <QSaveFile>
#include <QShortcut>
#include <QThreadPool>
#include <QStringTokenizer>

namespace {
QByteArray digest(const QString &text)
{
    return QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256);
}

QString readDisk(const QString &path, bool *bom = nullptr, int *oversized = nullptr)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    constexpr qint64 limit = 64 * 1024 * 1024;
    const auto size = file.size();
    if (size > limit) {
        if (oversized) ++*oversized;
        return {};
    }
    const auto bytes = file.read(size);
    if (file.error() != QFile::NoError || bytes.size() != size || file.size() != size || !bytes.isValidUtf8() || bytes.contains('\0')) {
        return {};
    }
    if (bom) {
        *bom = bytes.startsWith("\xef\xbb\xbf");
    }
    return QString::fromUtf8(bytes);
}

void searchProject(QPromise<FileMatches> &job, const QString &directory,
                   const QRegularExpression &pattern, const QHash<QString, QString> &buffers,
                   const QString &first)
{
    // Bound both the hit list and the distinct lines held by search results.
    // A pattern like "." can otherwise exhaust memory before the UI can cancel.
    int remainingHits = 100000;
    qsizetype remainingText = 32 * 1024 * 1024;
    bool truncated = false;
    int oversized = 0;
    const auto scan = [&](const QString &path) {
        if (!SourceCodeEdit::isTextFile(path)) {
            return;
        }
        const QString source = buffers.contains(path) ? buffers.value(path) : readDisk(path, nullptr, &oversized);
        FileMatches group;
        group.path = path;
        int row = 0;
        for (auto line : QStringTokenizer{QStringView(source), u'\n'}) {
            if (job.isCanceled()) {
                return;
            }
            ++row;
            if (line.endsWith(u'\r')) {
                line.chop(1);
            }
            auto hits = pattern.globalMatchView(line);
            QString content;
            while (hits.hasNext() && !job.isCanceled()) {
                auto hit = hits.next();
                if (hit.capturedLength()) {
                    if (remainingHits == 0 || (content.isNull() && line.size() > remainingText)) {
                        truncated = true;
                        break;
                    }
                    --remainingHits;
                    if (content.isNull()) {
                        remainingText -= line.size();
                        content = line.toString();
                    }
                    group.hits.append({path, row, content, int(hit.capturedStart()), int(hit.capturedLength())});
                }
            }
            if (truncated) break;
        }
        if (!group.hits.isEmpty() && !job.isCanceled()) {
            group.snapshot = digest(source);
            job.addResult(std::move(group));
        }
    };
    if (!first.isEmpty()) scan(first);
    QStringList pending{directory};
    while (!pending.isEmpty() && !job.isCanceled() && !truncated) {
        const auto entries = QDir(pending.takeLast()).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        for (const auto &info : entries) {
            if (job.isCanceled() || truncated) break;
            if (info.isSymLink() || info.isJunction() || info.fileName() == ".git") continue;
            if (info.isDir()) pending << info.absoluteFilePath();
            else if (info.isFile() && info.absoluteFilePath() != first) scan(info.absoluteFilePath());
        }
    }
    if ((truncated || oversized) && !job.isCanceled()) {
        FileMatches summary;
        summary.truncated = truncated;
        summary.oversized = oversized;
        job.addResult(std::move(summary));
    }
}
}

// Flat storage per file. The view only requests text and icons for visible rows.
class SearchResults final : public QAbstractItemModel
{
public:
    explicit SearchResults(QObject *parent) : QAbstractItemModel(parent) {}
    QList<FileMatches> groups;
    QList<QSet<int>> excluded;
    int total = 0, oversized = 0;
    bool replace = false, truncated = false;

    void clear()
    {
        beginResetModel();
        groups.clear();
        excluded.clear();
        total = oversized = 0;
        truncated = false;
        endResetModel();
    }

    void append(const FileMatches &file)
    {
        beginInsertRows({}, groups.size(), groups.size());
        total += file.hits.size();
        groups << file;
        excluded.append(QSet<int>());
        endInsertRows();
    }

    int columnCount(const QModelIndex & = {}) const override { return 1; }
    int rowCount(const QModelIndex &parent = {}) const override
    {
        if (!parent.isValid()) {
            return groups.size();
        }
        return parent.internalId() ? 0 : groups.at(parent.row()).hits.size();
    }
    QModelIndex index(int row, int column, const QModelIndex &parent = {}) const override
    {
        return hasIndex(row, column, parent) ? createIndex(row, column, quintptr(parent.row() + 1)) : QModelIndex{};
    }
    QModelIndex parent(const QModelIndex &item) const override
    {
        return item.internalId() ? index(int(item.internalId()) - 1, 0) : QModelIndex{};
    }
    Qt::ItemFlags flags(const QModelIndex &item) const override
    {
        auto value = QAbstractItemModel::flags(item);
        return replace ? value | Qt::ItemIsUserCheckable : value;
    }
    QVariant data(const QModelIndex &item, int role) const override
    {
        if (!item.isValid()) {
            return {};
        }
        const bool child = item.internalId();
        const int file = child ? int(item.internalId()) - 1 : item.row();
        const auto &group = groups.at(file);
        if (replace && role == Qt::CheckStateRole) {
            const auto &skip = excluded.at(file);
            if (child) {
                return skip.contains(item.row()) ? Qt::Unchecked : Qt::Checked;
            }
            return skip.isEmpty() ? Qt::Checked : skip.size() == group.hits.size() ? Qt::Unchecked : Qt::PartiallyChecked;
        }
        if (!child) {
            if (role == Qt::ToolTipRole) return group.path;
            if (role == Qt::DecorationRole) return Studio::fileIcon(QFileInfo(group.path));
            if (role == Qt::DisplayRole) return QFileInfo(group.path).fileName() + "   (" + QString::number(group.hits.size()) + ")";
            if (role == Qt::FontRole) {
                auto font = QApplication::font();
                font.setWeight(QFont::DemiBold);
                return font;
            }
            return {};
        }
        const auto &hit = group.hits.at(item.row());
        if (role == Qt::UserRole) return QVariant::fromValue(hit);
        if (role == Qt::ToolTipRole) return hit.lineText.toHtmlEscaped();
        if (role == Qt::DisplayRole) {
            auto prefix = hit.lineText.left(hit.matchStart);
            const auto lead = prefix.size() > 17 ? "…" + prefix.right(16) : prefix;
            return QString::number(hit.lineNumber) + "    " + (lead + hit.lineText.mid(hit.matchStart, 140)).trimmed();
        }
        return {};
    }
    bool setData(const QModelIndex &item, const QVariant &value, int role) override
    {
        if (!item.isValid() || !replace || role != Qt::CheckStateRole) return false;
        const auto header = item.internalId() ? item.parent() : item;
        auto &skip = excluded[header.row()];
        if (item.internalId()) {
            if (value.toInt() == Qt::Checked) skip.remove(item.row());
            else skip.insert(item.row());
            emit dataChanged(item, item);
        } else {
            skip.clear();
            if (value.toInt() != Qt::Checked) {
                for (int i = 0; i < rowCount(header); ++i) skip.insert(i);
            }
            emit dataChanged(index(0, 0, header), index(rowCount(header) - 1, 0, header));
        }
        emit dataChanged(header, header);
        return true;
    }
};

FindInFilesDialog::FindInFilesDialog(MainWindow *parent) : QWidget(parent), m_MainWindow(parent)
{
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(9, 6, 9, 8);
    auto row = new QHBoxLayout;
    m_EditSearch = new QLineEdit(this);
    m_EditSearch->setAccessibleName(tr("Search in files"));
    m_EditSearch->setPlaceholderText(tr("Find in files"));
    m_EditSearch->setClearButtonEnabled(true);
    m_EditSearch->addAction(Studio::icon("search"), QLineEdit::LeadingPosition);
    row->addWidget(m_EditSearch, 1);
    auto stop = new QToolButton(this);
    stop->setIcon(Studio::icon("close"));
    stop->setToolTip(tr("Cancel search"));
    auto policy = stop->sizePolicy();
    policy.setRetainSizeWhenHidden(true);
    stop->setSizePolicy(policy);
    stop->setEnabled(false);
    stop->hide();
    stop->setObjectName("CancelSearch");
    row->addWidget(stop);
    layout->addLayout(row);
    auto options = new QHBoxLayout;
    options->addWidget(m_CheckCase = new QCheckBox(tr("Match case")));
    options->addWidget(m_CheckWhole = new QCheckBox(tr("Whole words")));
    options->addWidget(m_CheckRegexp = new QCheckBox(tr("Regex")));
    options->addStretch();
    layout->addLayout(options);
    auto mode = new QHBoxLayout;
    auto scope = new QLabel(this);
    scope->setObjectName("Scope");
    scope->setTextFormat(Qt::PlainText);
    scope->setProperty("secondary", true);
    scope->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    mode->addWidget(scope, 1);
    mode->addWidget(m_ReplaceMode = new QCheckBox(tr("Replace")));
    layout->addLayout(mode);
    m_Replacement = new QLineEdit(this);
    m_Replacement->setAccessibleName(tr("Replacement text"));
    m_Replacement->setPlaceholderText(tr("Replacement text (empty removes matches)"));
    layout->addWidget(m_Replacement);
    m_LabelStatus = new QLabel(this);
    m_LabelStatus->setWordWrap(true);
    m_LabelStatus->setTextFormat(Qt::PlainText);
    layout->addWidget(m_LabelStatus);
    m_ResultsList = new QTreeView(this);
    m_ResultsList->setAccessibleName(tr("Search results"));
    m_ResultsList->setHeaderHidden(true);
    m_ResultsList->setUniformRowHeights(true);
    m_ResultsList->setIndentation(14);
    m_ResultsList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_Model = new SearchResults(this);
    m_ResultsList->setModel(m_Model);
    layout->addWidget(m_ResultsList, 1);
    m_PreviewText = new QTextEdit(this);
    m_PreviewText->setAccessibleName(tr("Replacement preview"));
    m_PreviewText->setReadOnly(true);
    m_PreviewText->setMaximumHeight(104);
    m_PreviewText->setFont(Studio::editorFont());
    layout->addWidget(m_PreviewText);
    m_Apply = new QPushButton(tr("Replace checked"), this);
    layout->addWidget(m_Apply);
    auto hints = new QLabel(tr("↑ ↓  Preview     Enter  Open     Esc  Editor"));
    hints->setProperty("secondary", true);
    layout->addWidget(hints);
    m_Delay.setSingleShot(true);
    connect(&m_Delay, &QTimer::timeout, this, &FindInFilesDialog::handleSearch);
    connect(m_EditSearch, &QLineEdit::textChanged, this, &FindInFilesDialog::reset);
    connect(m_EditSearch, &QLineEdit::returnPressed, this, &FindInFilesDialog::handleSearch);
    for (auto box : {m_CheckCase, m_CheckWhole, m_CheckRegexp}) {
        connect(box, &QCheckBox::toggled, this, &FindInFilesDialog::reset);
    }
    const auto replace = [this](bool on) {
        m_Replacement->setVisible(on);
        m_Apply->setVisible(on);
        m_PreviewText->setVisible(on);
        m_Model->replace = on;
        m_ResultsList->viewport()->update();
        preview();
    };
    replace(false);
    connect(m_ReplaceMode, &QCheckBox::toggled, this, replace);
    connect(m_Replacement, &QLineEdit::textChanged, this, &FindInFilesDialog::preview);
    connect(m_Model, &QAbstractItemModel::dataChanged, this, &FindInFilesDialog::preview);
    connect(m_Apply, &QPushButton::clicked, this, &FindInFilesDialog::applyReplacements);
    connect(stop, &QToolButton::clicked, this, &FindInFilesDialog::cancelSearch);
    connect(&m_Job, &QFutureWatcherBase::started, stop, [stop] { stop->setEnabled(true); stop->show(); });
    connect(&m_Job, &QFutureWatcherBase::finished, this, [this, stop] {
        stop->setEnabled(false);
        stop->hide();
        if (!m_Job.isCanceled()) {
            m_Apply->setEnabled(m_Model->total > 0 && !m_Model->truncated);
            if (m_Model->truncated)
                m_LabelStatus->setText(tr("Showing %1 matches. Narrow the search to see all results or replace.").arg(m_Model->total));
            else if (m_Model->oversized)
                m_LabelStatus->setText(tr("%1 matches. Files over 64 MiB skipped: %2.").arg(m_Model->total).arg(m_Model->oversized));
            else if (!m_Model->total) m_LabelStatus->setText(tr("No matches. Try a different search."));
        }
    });
    connect(&m_Job, &QFutureWatcherBase::resultReadyAt, this, [this](int index) {
        if (m_Job.isCanceled()) return;
        const auto file = m_Job.resultAt(index);
        if (file.path.isEmpty()) {
            m_Model->truncated = file.truncated;
            m_Model->oversized = file.oversized;
            return;
        }
        m_Snapshots.insert(file.path, file.snapshot);
        m_Model->append(file);
        if (index == 0 || m_Model->total < 45) {
            m_ResultsList->expand(m_Model->index(index, 0));
        }
        m_LabelStatus->setText(tr("%1 matches in %2 files").arg(m_Model->total).arg(m_Model->rowCount()));
    });
    connect(m_ResultsList->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex &item) {
        if (m_Model->replace) {
            preview();
        } else if (item.internalId()) {
            QPointer<QWidget> prior = QApplication::focusWidget();
            const int group = item.parent().row();
            if (group < 0 || group >= m_Model->groups.size()) return;
            const auto hits = m_Model->groups.at(group).hits;
            const auto match = item.data(Qt::UserRole).value<SearchMatch>();
            m_MainWindow->previewMatch(match);
            if (m_Highlighted) m_Highlighted->setSearchHits({});
            m_Highlighted = m_MainWindow->activeEditor();
            if (m_Highlighted && m_Highlighted->filePath() == match.filePath) m_Highlighted->setSearchHits(hits);
            if (prior && isAncestorOf(prior)) prior->setFocus();
        }
    });
    connect(m_ResultsList, &QTreeView::activated, this, [this](const QModelIndex &item) {
        if (item.internalId() && !m_MainWindow->openMatch(item.data(Qt::UserRole).value<SearchMatch>())) {
            m_LabelStatus->setText(tr("File changed. Press Enter in the search box to refresh."));
        }
    });
    for (auto key : {Qt::Key_Down, Qt::Key_Up}) {
        auto shortcut = new QShortcut(key, m_EditSearch);
        shortcut->setContext(Qt::WidgetShortcut);
        connect(shortcut, &QShortcut::activated, this, [this] {
            m_ResultsList->setFocus();
            if (!m_ResultsList->currentIndex().isValid()) {
                m_ResultsList->setCurrentIndex(m_Model->index(0, 0, m_Model->index(0, 0)));
            }
        });
    }
    auto escape = new QShortcut(Qt::Key_Escape, this);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, this, [this] {
        if (auto editor = m_MainWindow->activeEditor()) editor->setFocus();
    });
    reset();
}

FindInFilesDialog::~FindInFilesDialog() { m_Job.cancel(); }

void FindInFilesDialog::findLiteral(const QString &text)
{
    m_ReplaceMode->setChecked(false);
    m_CheckWhole->setChecked(false);
    m_CheckRegexp->setChecked(false);
    m_EditSearch->setText(text);
    focusQuery();
    handleSearch();
}

void FindInFilesDialog::focusQuery()
{
    m_EditSearch->setFocus();
    m_EditSearch->selectAll();
}

void FindInFilesDialog::showReplacement()
{
    m_ReplaceMode->setChecked(true);
    focusQuery();
}

void FindInFilesDialog::cancelSearch()
{
    m_Delay.stop();
    if (m_Highlighted) m_Highlighted->setSearchHits({});
    if (m_Job.isRunning()) {
        m_Job.cancel();
        m_Apply->setEnabled(false);
        m_LabelStatus->setText(tr("Search cancelled. Press Enter to retry."));
    }
}

void FindInFilesDialog::reset()
{
    m_Delay.stop();
    findChild<QToolButton *>("CancelSearch")->hide();
    m_Job.cancel();
    m_Job.setFuture({});
    if (m_Highlighted) m_Highlighted->setSearchHits({});
    m_Snapshots.clear();
    m_Model->clear();
    m_PreviewText->clear();
    m_Apply->setEnabled(false);
    const bool ready = !m_EditSearch->text().isEmpty() && !m_SearchRoot.isEmpty();
    m_LabelStatus->setText(ready ? tr("Searching…") : tr("Enter text to search this project."));
    if (ready) m_Delay.start(220);
}

void FindInFilesDialog::setSearchRoot(const QString &path)
{
    if (path != m_SearchRoot) {
        m_SearchRoot = path;
        auto scope = findChild<QLabel *>("Scope");
        scope->setText(tr("Project · %1").arg(QFileInfo(path).fileName()));
        scope->setToolTip(path);
        reset();
    }
}

void FindInFilesDialog::handleSearch()
{
    reset();
    m_Delay.stop();
    if (m_SearchRoot.isEmpty() || m_EditSearch->text().isEmpty()) return;
    auto pattern = makeSearchPattern(m_EditSearch->text(), m_CheckRegexp->isChecked(),
                                     m_CheckWhole->isChecked(), m_CheckCase->isChecked());
    if (!pattern.isValid()) {
        m_LabelStatus->setText(pattern.errorString());
        return;
    }
    QHash<QString, QString> buffers;
    for (int i = 0; i < m_MainWindow->m_TabEditors->count(); ++i) {
        if (auto editor = qobject_cast<SourceCodeEdit *>(m_MainWindow->m_TabEditors->widget(i))) {
            buffers.insert(editor->filePath(), readText(editor->filePath()));
        }
    }
    const auto current = m_MainWindow->activeEditor();
    QString first = current ? current->filePath() : QString();
    const auto info = QFileInfo(first);
    if (!first.startsWith(m_SearchRoot + '/') || info.canonicalFilePath() != info.absoluteFilePath()
            || first.contains("/.git/") || !info.isFile()) {
        first.clear();
    }
    QPromise<FileMatches> job;
    job.start();
    m_Job.setFuture(job.future());
    QThreadPool::globalInstance()->start([job = std::move(job), root = m_SearchRoot, pattern, buffers, first]() mutable {
        searchProject(job, root, pattern, buffers, first);
        job.finish();
    });
}

void FindInFilesDialog::preview()
{
    m_PreviewText->clear();
    auto item = m_ResultsList->currentIndex();
    if (!m_Model->replace || !item.internalId()) return;
    const auto group = item.parent().row();
    if (group < 0 || group >= m_Model->groups.size()) return;
    const auto &hits = m_Model->groups.at(group).hits;
    if (item.row() < 0 || item.row() >= hits.size()) return;
    const auto &match = hits.at(item.row());
    if (match.lineText.size() > 65536) {
        m_PreviewText->setPlainText(tr("This line is too long to preview. Open the file to review the match."));
        return;
    }
    auto proposed = match.lineText;
    int last = item.row();
    while (last + 1 < hits.size() && hits.at(last + 1).lineNumber == match.lineNumber) ++last;
    for (int i = last; i >= 0 && hits.at(i).lineNumber == match.lineNumber; --i) {
        if (!m_Model->excluded.at(group).contains(i)) {
            const auto &hit = hits.at(i);
            if (proposed.size() + m_Replacement->text().size() - hit.matchLength > 65536) {
                m_PreviewText->setPlainText(tr("The replacement is too long to preview. Shorten the replacement or narrow the search."));
                return;
            }
            proposed.replace(hit.matchStart, hit.matchLength, m_Replacement->text());
        }
    }
    m_PreviewText->setPlainText(match.lineText + "\n→ " + proposed);
}

QString FindInFilesDialog::readText(const QString &path, bool *bom) const
{
    if (auto editor = qobject_cast<SourceCodeEdit *>(m_MainWindow->findTabWidget(path))) {
        return editor->document()->toRawText().replace(QChar::ParagraphSeparator, '\n');
    }
    return readDisk(path, bom);
}

void FindInFilesDialog::applyReplacements()
{
    if (m_Model->truncated || m_Job.isRunning() || m_Job.isCanceled()) return;
    if (m_MainWindow->m_Task && (m_MainWindow->m_TaskFolder == m_SearchRoot
            || m_MainWindow->m_TaskFolder.startsWith(m_SearchRoot + '/'))) {
        m_LabelStatus->setText(tr("Wait for the current project task before replacing files."));
        return;
    }
    QMap<QString, QList<SearchMatch>> selected;
    int total = 0;
    for (int i = 0; i < m_Model->groups.size(); ++i) {
        const auto &group = m_Model->groups.at(i);
        for (int j = 0; j < group.hits.size(); ++j) {
            if (!m_Model->excluded.at(i).contains(j)) {
                selected[group.path].append(group.hits.at(j));
                ++total;
            }
        }
    }
    if (!total) {
        m_LabelStatus->setText(tr("Check one or more matches to replace."));
        return;
    }
    const auto replacement = m_Replacement->text();
    const auto snapshots = m_Snapshots;
    const auto searchRoot = m_SearchRoot;
    if (QMessageBox::question(this, tr("Replace in files"),
            tr("Replace %1 matches in %2 files with “%3”?\nClosed files will be saved. Open files will stay editable with Undo.")
            .arg(total).arg(selected.size()).arg(replacement),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }
    if (searchRoot != m_SearchRoot || snapshots != m_Snapshots) {
        m_LabelStatus->setText(tr("Search results changed. Review the matches and try again."));
        return;
    }
    QStringList skipped;
    int changed = 0;
    bool resourcesChanged = false;
    const auto root = QDir(m_SearchRoot).canonicalPath();
    for (auto it = selected.cbegin(); it != selected.cend(); ++it) {
        const auto path = it.key();
        const auto relative = QDir(root).relativeFilePath(QFileInfo(path).canonicalFilePath());
        bool bom = false;
        auto text = readText(path, &bom);
        if (root.isEmpty() || QDir::isAbsolutePath(relative) || relative.startsWith("../")
                || QFileInfo(path).isSymLink() || !QFileInfo(path).isFile()
                || QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256) != snapshots.value(path)) {
            skipped << path;
            continue;
        }
        QList<int> starts{0};
        for (int pos = 0; pos < text.size(); ++pos) {
            if (text.at(pos) == '\n') {
                starts << pos + 1;
            }
        }
        auto edit = m_MainWindow ? qobject_cast<SourceCodeEdit *>(m_MainWindow->findTabWidget(path)) : nullptr;
        if ((edit && edit->isReadOnly()) || qint64(replacement.size()) * it.value().size() > 64 * 1024 * 1024) {
            skipped << path;
            continue;
        }
        QTextCursor cursor;
        if (edit) {
            cursor = edit->textCursor();
            cursor.beginEditBlock();
        }
        for (auto match = it.value().crbegin(); match != it.value().crend(); ++match) {
            const auto offset = starts.at(match->lineNumber - 1) + match->matchStart;
            if (edit) {
                cursor.setPosition(offset);
                cursor.setPosition(offset + match->matchLength, QTextCursor::KeepAnchor);
                cursor.insertText(replacement);
            } else {
                text.replace(offset, match->matchLength, replacement);
            }
        }
        if (edit) {
            cursor.endEditBlock();
        } else {
            QSaveFile file(path);
            auto bytes = text.toUtf8();
            if (bom) {
                bytes.prepend("\xef\xbb\xbf");
            }
            if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
                skipped << path;
                continue;
            }
            resourcesChanged |= path.contains("/res/") && path.endsWith(".xml");
        }
        changed += it.value().size();
    }
    if (m_MainWindow && changed) {
        if (resourcesChanged) m_MainWindow->indexProjects();
        m_MainWindow->invalidateOverview();
        m_MainWindow->scheduleProblems();
    }
    handleSearch();
    m_MainWindow->notifyUser(tr("Replaced %1 matches. Skipped %2 changed, unwritable or oversized files.").arg(changed).arg(skipped.size()));
    if (!skipped.isEmpty()) {
        QMessageBox::warning(this, tr("Skipped files"), skipped.join('\n'));
    }
}
