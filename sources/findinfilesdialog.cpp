#include <QApplication>
#include <QSaveFile>
#include <QCryptographicHash>
#include <QSignalBlocker>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QListWidgetItem>
#include <QMap>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSizePolicy>
#include <QStringConverter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextStream>
#include <QVBoxLayout>
#include "findinfilesdialog.h"
#include "mainwindow.h"
#include "studio.h"
#include "sourcecodeedit.h"
#include "searchpattern.h"

FindInFilesDialog::FindInFilesDialog(MainWindow *parent)
    : QDialog(parent), m_MainWindow(parent), m_SearchRoot()
{
    setWindowTitle(tr("Find in Files"));
    setMinimumSize(512, 384);
    resize(640, 480);
    buildUI();
}

void FindInFilesDialog::buildUI()
{
    auto mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(8, 8, 8, 8);
    mainLayout->setSpacing(8);
    
    // Search input and options
    auto searchLayout = new QHBoxLayout;
    searchLayout->addWidget(new QLabel(tr("Search:"), this));
    m_EditSearch = new QLineEdit(this);
    m_EditSearch->setAccessibleName(tr("Search in files"));
    m_EditSearch->setPlaceholderText(tr("Enter search term..."));
    searchLayout->addWidget(m_EditSearch);
    
    auto searchButton = new QPushButton(tr("Search"), this);
    searchButton->setDefault(true);
    connect(searchButton, &QPushButton::clicked, this, &FindInFilesDialog::handleSearch);
    searchLayout->addWidget(searchButton);
    mainLayout->addLayout(searchLayout);
    auto replaceLayout = new QHBoxLayout;
    m_ReplaceMode = new QCheckBox(tr("Replace"), this);
    m_Replacement = new QLineEdit(this);
    m_Replacement->setAccessibleName(tr("Replacement text"));
    m_Replacement->setPlaceholderText(tr("Replacement text (empty removes matches)"));
    m_Apply = new QPushButton(tr("Replace checked"), this);
    m_Apply->setEnabled(false);
    m_Apply->setAutoDefault(false);
    replaceLayout->addWidget(m_ReplaceMode);
    replaceLayout->addWidget(m_Replacement, 1);
    replaceLayout->addWidget(m_Apply);
    mainLayout->addLayout(replaceLayout);
    m_Replacement->setEnabled(false);
    connect(m_ReplaceMode, &QCheckBox::toggled, this, [this](bool on) {
        m_Replacement->setEnabled(on);
        updateResults();
    });
    connect(m_Apply, &QPushButton::clicked, this, &FindInFilesDialog::applyReplacements);
    
    // Options group
    auto optionsGroup = new QGroupBox(tr("Options"), this);
    optionsGroup->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    auto optionsLayout = new QHBoxLayout(optionsGroup);
    m_CheckCase = new QCheckBox(tr("Case Sensitive"), this);
    m_CheckWhole = new QCheckBox(tr("Whole Words"), this);
    m_CheckRegexp = new QCheckBox(tr("Use Regexp"), this);
    optionsLayout->addWidget(m_CheckCase);
    optionsLayout->addWidget(m_CheckWhole);
    optionsLayout->addWidget(m_CheckRegexp);
    optionsLayout->addStretch();
    mainLayout->addWidget(optionsGroup);
    auto reset = [this] {
        m_Apply->setEnabled(false);
        m_Matches.clear();
        m_Snapshots.clear();
        m_ResultsList->clear();
        m_PreviewText->clear();
        m_LabelStatus->setText(tr("Search to preview matches."));
    };
    connect(m_EditSearch, &QLineEdit::textChanged, this, reset);
    for (auto box : {m_CheckCase, m_CheckWhole, m_CheckRegexp}) {
        connect(box, &QCheckBox::toggled, this, reset);
    }
    
    // Splitter for results and preview
    m_Splitter = new QSplitter(Qt::Horizontal, this);
    
    // Results list
    m_ResultsList = new QListWidget(this);
    m_ResultsList->setAlternatingRowColors(true);
    connect(m_ResultsList, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        QSignalBlocker blocker(m_ResultsList);
        const int row = m_ResultsList->row(item);
        int header = row;
        while (header > 0 && m_ResultsList->item(header)->data(Qt::UserRole).canConvert<SearchMatch>()) {
            --header;
        }
        int checked = 0, count = 0;
        for (int i = header + 1; i < m_ResultsList->count(); ++i) {
            auto child = m_ResultsList->item(i);
            if (!child->data(Qt::UserRole).canConvert<SearchMatch>()) {
                break;
            }
            if (row == header) {
                child->setCheckState(item->checkState());
            }
            checked += child->checkState() == Qt::Checked;
            ++count;
        }
        m_ResultsList->item(header)->setCheckState(!checked ? Qt::Unchecked
                : checked == count ? Qt::Checked : Qt::PartiallyChecked);
        handleResultSelectionChanged();
    });
    connect(m_Replacement, &QLineEdit::textChanged, this, &FindInFilesDialog::handleResultSelectionChanged);
    connect(m_ResultsList, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
        if (!m_ReplaceMode->isChecked()) {
            onResultClicked(item);
        }
    });
    connect(m_ResultsList, &QListWidget::itemActivated, this, &FindInFilesDialog::onResultClicked);
    connect(m_ResultsList, &QListWidget::itemSelectionChanged, this, &FindInFilesDialog::handleResultSelectionChanged);
    m_Splitter->addWidget(m_ResultsList);
    
    // Preview text
    m_PreviewText = new QTextEdit(this);
    m_PreviewText->setReadOnly(true);
    m_PreviewText->setFont(Studio::editorFont());
    m_Splitter->addWidget(m_PreviewText);
    
    m_Splitter->setStretchFactor(0, 1);
    m_Splitter->setStretchFactor(1, 1);
    mainLayout->addWidget(m_Splitter, 1); // Add with stretch factor 1 to fill remaining space
    
    // Progress bar
    m_ProgressBar = new QProgressBar(this);
    m_ProgressBar->setVisible(false);
    m_ProgressBar->setMinimum(0);
    m_ProgressBar->setMaximum(0); // Indeterminate
    m_ProgressBar->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    mainLayout->addWidget(m_ProgressBar);
    
    // Buttons
    auto buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    mainLayout->addWidget(buttonBox);
    
    // Status label
    m_LabelStatus = new QLabel(tr("Ready"), this);
    m_LabelStatus->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    mainLayout->addWidget(m_LabelStatus);
    
    setLayout(mainLayout);
}

void FindInFilesDialog::setSearchRoot(const QString &rootPath)
{
    if (rootPath != m_SearchRoot) {
        m_SearchRoot = rootPath;
        m_Apply->setEnabled(false);
        m_Snapshots.clear();
        m_Matches.clear();
        m_ResultsList->clear();
        m_PreviewText->clear();
        m_LabelStatus->setText(tr("Ready"));
    }
}

void FindInFilesDialog::scanDirectory(const QString &dirPath, const QRegularExpression &pattern)
{
    const auto entries = QDir(dirPath).entryInfoList(
        QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name | QDir::DirsFirst);
    for (const QFileInfo &info : entries) {
        if (info.isSymLink() || info.isJunction() || info.fileName() == ".git") {
            continue;
        }
        if (info.isDir()) {
            scanDirectory(info.absoluteFilePath(), pattern);
            continue;
        }
        const auto path = info.absoluteFilePath();
        if (!SourceCodeEdit::isTextFile(path)) {
            continue;
        }
        const auto content = readText(path);
        if (content.isEmpty()) {
            continue;
        }
        const int before = m_Matches.size();
        int lineNumber = 0;
        for (auto view : QStringTokenizer{QStringView(content), u'\n'}) {
            if (view.endsWith(u'\r')) {
                view.chop(1);
            }
            const QString line = view.toString();
            ++lineNumber;
            auto matches = pattern.globalMatch(line);
            while (matches.hasNext()) {
                const auto match = matches.next();
                if (match.capturedLength() > 0) {
                    m_Matches.append(SearchMatch{path, lineNumber, line,
                        int(match.capturedStart()), int(match.capturedLength())});
                }
            }
        }
        if (m_Matches.size() > before) {
            m_Snapshots.insert(path, QCryptographicHash::hash(content.toUtf8(), QCryptographicHash::Sha256));
        }
    }
}

void FindInFilesDialog::performSearch()
{
    m_Snapshots.clear();
    m_Apply->setEnabled(false);
    QString searchTerm = m_EditSearch->text();
    if (searchTerm.isEmpty()) {
        m_LabelStatus->setText(tr("Please enter a search term."));
        return;
    }
    
    if (m_SearchRoot.isEmpty()) {
        m_LabelStatus->setText(tr("No project folder selected."));
        return;
    }
    
    m_Matches.clear();
    m_ResultsList->clear();
    m_PreviewText->clear();
    
    const auto pattern = makeSearchPattern(searchTerm, m_CheckRegexp->isChecked(),
                                          m_CheckWhole->isChecked(), m_CheckCase->isChecked());
    if (!pattern.isValid()) {
        m_LabelStatus->setText(tr("Invalid regular expression: %1").arg(pattern.errorString()));
        return;
    }
    m_ProgressBar->setVisible(true);
    m_LabelStatus->setText(tr("Searching..."));
    scanDirectory(m_SearchRoot, pattern);
    
    m_ProgressBar->setVisible(false);
    updateResults();
}

void FindInFilesDialog::updateResults()
{
    m_ResultsList->clear();
    
    int matchCount = m_Matches.size();
    m_Apply->setEnabled(matchCount && m_ReplaceMode->isChecked());
    if (matchCount == 0) {
        m_LabelStatus->setText(tr("No matches found."));
        return;
    }
    
    // Group matches by file
    QMap<QString, QList<SearchMatch>> fileMatches;
    for (const SearchMatch &match : m_Matches) {
        fileMatches[match.filePath].append(match);
    }
    
    // Add items to list
    for (auto it = fileMatches.begin(); it != fileMatches.end(); ++it) {
        QString filePath = it.key();
        QString relativePath = QDir(m_SearchRoot).relativeFilePath(filePath);
        
        // File header item
        auto headerItem = new QListWidgetItem(QString("%1 (%2 matches)").arg(relativePath).arg(it.value().size()));
        headerItem->setData(Qt::UserRole, QVariant::fromValue<QString>(QString())); // Empty string indicates header
        QFont headerFont = headerItem->font();
        headerFont.setBold(true);
        headerItem->setFont(headerFont);
        headerItem->setIcon(Studio::fileIcon(QFileInfo(filePath)));
        if (m_ReplaceMode->isChecked()) {
            headerItem->setCheckState(Qt::Checked);
        }
        m_ResultsList->addItem(headerItem);
        
        // Match items
        for (const SearchMatch &match : it.value()) {
            QString displayText = QString("  %1: %2").arg(match.lineNumber).arg(match.lineText.trimmed());
            if (displayText.length() > 100) {
                displayText = displayText.left(100) + "...";
            }
            auto item = new QListWidgetItem(displayText);
            item->setData(Qt::UserRole, QVariant::fromValue<SearchMatch>(match));
            if (m_ReplaceMode->isChecked()) {
                item->setCheckState(Qt::Checked);
            }
            m_ResultsList->addItem(item);
        }
    }
    
    m_LabelStatus->setText(tr("%1 match%2 in %3 file%4")
                          .arg(matchCount)
                          .arg(matchCount == 1 ? "" : "es")
                          .arg(fileMatches.size())
                          .arg(fileMatches.size() == 1 ? "" : "s"));
}

void FindInFilesDialog::handleSearch()
{
    performSearch();
}

void FindInFilesDialog::handleResultSelectionChanged()
{
    auto item = m_ResultsList->currentItem();
    if (!item) {
        m_PreviewText->clear();
        return;
    }
    
    const auto data = item->data(Qt::UserRole);
    if (!data.canConvert<SearchMatch>()) {
        m_PreviewText->clear();
        return;
    }
    const auto match = data.value<SearchMatch>();
    const auto content = readText(match.filePath);
    if (QCryptographicHash::hash(content.toUtf8(), QCryptographicHash::Sha256) != m_Snapshots.value(match.filePath)) {
        m_PreviewText->setPlainText(tr("File changed. Search again to refresh the preview."));
        return;
    }
    QString proposed = match.lineText;
    if (m_ReplaceMode->isChecked()) {
        // Matches on one line are contiguous. Apply them in reverse to keep offsets valid.
        int last = m_ResultsList->currentRow();
        auto sameLine = [this, &match](int row) {
            auto result = m_ResultsList->item(row);
            return result && result->data(Qt::UserRole).value<SearchMatch>() == match;
        };
        while (sameLine(last + 1)) {
            ++last;
        }
        for (int row = last; sameLine(row); --row) {
            const auto result = m_ResultsList->item(row);
            if (result->checkState() == Qt::Checked) {
                const auto part = result->data(Qt::UserRole).value<SearchMatch>();
                proposed.replace(part.matchStart, part.matchLength, m_Replacement->text());
            }
        }
    }
    const auto lines = content.split('\n');
    const int first = qMax(0, match.lineNumber - 6);
    const int end = qMin(lines.size(), match.lineNumber + 5);
    QString preview;
    int offset = 0;
    for (int i = first; i < end; ++i) {
        preview += QString::number(i + 1).rightJustified(4, ' ') + ": ";
        if (i + 1 == match.lineNumber) {
            offset = preview.size() + match.matchStart;
            preview += match.lineText + '\n';
            if (proposed != match.lineText) {
                preview += "   →  " + proposed + '\n';
            }
        } else {
            preview += lines[i].chopped(lines[i].endsWith('\r') ? 1 : 0) + '\n';
        }
    }
    m_PreviewText->setPlainText(preview);
    auto cursor = m_PreviewText->textCursor();
    cursor.setPosition(offset);
    cursor.setPosition(offset + match.matchLength, QTextCursor::KeepAnchor);
    m_PreviewText->setTextCursor(cursor);
    m_PreviewText->ensureCursorVisible();
}

void FindInFilesDialog::onResultClicked(QListWidgetItem *item)
{
    if (!item) {
        return;
    }
    
    QVariant data = item->data(Qt::UserRole);
    if (!data.canConvert<SearchMatch>()) {
        return; // Header item, do nothing
    }
    
    if (m_MainWindow && !m_MainWindow->openMatch(data.value<SearchMatch>())) {
        m_LabelStatus->setText(tr("The file changed. Run the search again."));
    }
}

void FindInFilesDialog::showReplacement()
{
    m_ReplaceMode->setChecked(true);
    m_EditSearch->setFocus();
}

QString FindInFilesDialog::readText(const QString &path, bool *bom) const
{
    if (m_MainWindow) {
        if (auto editor = qobject_cast<SourceCodeEdit *>(m_MainWindow->findTabWidget(path))) {
            return editor->document()->toRawText().replace(QChar::ParagraphSeparator, '\n');
        }
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const auto bytes = file.readAll();
    if (file.error() != QFile::NoError || !bytes.isValidUtf8() || bytes.contains('\0')) {
        return {};
    }
    if (bom) {
        *bom = bytes.startsWith("\xef\xbb\xbf");
    }
    return QString::fromUtf8(bytes);
}

void FindInFilesDialog::applyReplacements()
{
    QMap<QString, QList<SearchMatch>> selected;
    int total = 0;
    for (int i = 0; i < m_ResultsList->count(); ++i) {
        auto item = m_ResultsList->item(i);
        const auto value = item->data(Qt::UserRole);
        if (item->checkState() == Qt::Checked && value.canConvert<SearchMatch>()) {
            const auto match = value.value<SearchMatch>();
            selected[match.filePath] << match;
            ++total;
        }
    }
    if (!total) {
        m_LabelStatus->setText(tr("Check one or more matches to replace."));
        return;
    }
    const auto replacement = m_Replacement->text();
    if (QMessageBox::question(this, tr("Replace in files"),
            tr("Replace %1 matches in %2 files with “%3”?\nClosed files will be saved. Open files will stay editable with Undo.")
            .arg(total).arg(selected.size()).arg(replacement),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }
    QStringList skipped;
    int changed = 0;
    const auto root = QDir(m_SearchRoot).canonicalPath();
    for (auto it = selected.cbegin(); it != selected.cend(); ++it) {
        const auto path = it.key();
        const auto relative = QDir(root).relativeFilePath(QFileInfo(path).canonicalFilePath());
        bool bom = false;
        auto text = readText(path, &bom);
        if (root.isEmpty() || QDir::isAbsolutePath(relative) || relative.startsWith("../")
                || QFileInfo(path).isSymLink() || !QFileInfo(path).isFile()
                || QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256) != m_Snapshots.value(path)) {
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
        }
        changed += it.value().size();
    }
    if (m_MainWindow && changed) {
        m_MainWindow->invalidateOverview();
        m_MainWindow->scheduleProblems();
    }
    performSearch();
    m_LabelStatus->setText(tr("Replaced %1 matches. Skipped %2 changed or unwritable files.").arg(changed).arg(skipped.size()));
    if (!skipped.isEmpty()) {
        QMessageBox::warning(this, tr("Skipped files"), skipped.join('\n'));
    }
}
