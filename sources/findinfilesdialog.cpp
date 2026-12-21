#include <QApplication>
#include <QBrush>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QListWidgetItem>
#include <QMap>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSizePolicy>
#include <QStringConverter>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextStream>
#include <QVBoxLayout>
#include "findinfilesdialog.h"
#include "mainwindow.h"
#include "sourcecodeedit.h"
#include "searchpattern.h"

FindInFilesDialog::FindInFilesDialog(MainWindow *parent)
    : QDialog(parent), m_MainWindow(parent), m_SearchRoot()
{
    setWindowTitle(tr("Find in Files"));
    setMinimumSize(512, 384);
    resize(640, 480);
    
#ifdef Q_OS_WIN
    setWindowIcon(QIcon(":/icons/fugue/binocular.png"));
#endif
    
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
    m_EditSearch->setPlaceholderText(tr("Enter search term..."));
    searchLayout->addWidget(m_EditSearch);
    
    auto searchButton = new QPushButton(tr("Search"), this);
    searchButton->setDefault(true);
    connect(searchButton, &QPushButton::clicked, this, &FindInFilesDialog::handleSearch);
    searchLayout->addWidget(searchButton);
    mainLayout->addLayout(searchLayout);
    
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
    
    // Splitter for results and preview
    m_Splitter = new QSplitter(Qt::Horizontal, this);
    
    // Results list
    m_ResultsList = new QListWidget(this);
    m_ResultsList->setAlternatingRowColors(true);
    connect(m_ResultsList, &QListWidget::itemClicked, this, &FindInFilesDialog::onResultClicked);
    connect(m_ResultsList, &QListWidget::itemSelectionChanged, this, &FindInFilesDialog::handleResultSelectionChanged);
    m_Splitter->addWidget(m_ResultsList);
    
    // Preview text
    m_PreviewText = new QTextEdit(this);
    m_PreviewText->setReadOnly(true);
    m_PreviewText->setFont(QFont("Consolas", 10));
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
        if (info.isSymLink() || info.isJunction()) {
            continue;
        }
        if (info.isDir()) {
            scanDirectory(info.absoluteFilePath(), pattern);
            continue;
        }
        QFile file(info.absoluteFilePath());
        if (!SourceCodeEdit::isTextFile(file.fileName()) || !file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            continue;
        }
        QTextStream in(&file);
        in.setEncoding(QStringConverter::Utf8);
        int lineNumber = 0;
        while (!in.atEnd()) {
            const QString line = in.readLine();
            ++lineNumber;
            auto matches = pattern.globalMatch(line);
            while (matches.hasNext()) {
                const auto match = matches.next();
                if (match.capturedLength() > 0) {
                    m_Matches.append(SearchMatch{file.fileName(), lineNumber, line,
                        int(match.capturedStart()), int(match.capturedLength())});
                }
            }
        }
    }
}

void FindInFilesDialog::performSearch()
{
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
        // Use palette color that adapts to theme (AlternateBase for light gray in light mode, dark gray in dark mode)
        headerItem->setBackground(QBrush(palette().color(QPalette::AlternateBase)));
        headerItem->setForeground(QBrush(palette().color(QPalette::Text)));
        m_ResultsList->addItem(headerItem);
        
        // Match items
        for (const SearchMatch &match : it.value()) {
            QString displayText = QString("  %1: %2").arg(match.lineNumber).arg(match.lineText.trimmed());
            if (displayText.length() > 100) {
                displayText = displayText.left(100) + "...";
            }
            auto item = new QListWidgetItem(displayText);
            item->setData(Qt::UserRole, QVariant::fromValue<SearchMatch>(match));
            // Use neutral styling - Base background and Text foreground, normal font weight
            item->setBackground(QBrush(palette().color(QPalette::Base)));
            item->setForeground(QBrush(palette().color(QPalette::Text)));
            QFont itemFont = item->font();
            itemFont.setBold(false);
            item->setFont(itemFont);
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
    
    QVariant data = item->data(Qt::UserRole);
    if (data.canConvert<SearchMatch>()) {
        SearchMatch match = data.value<SearchMatch>();
        
        // Load file content for preview
        QFile file(match.filePath);
        if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QTextStream in(&file);
            in.setEncoding(QStringConverter::Utf8);
            QString content = in.readAll();
            file.close();
            
            // Show context around the match (5 lines before and after)
            QStringList lines = content.split('\n');
            int startLine = qMax(0, match.lineNumber - 6);
            int endLine = qMin(lines.size(), match.lineNumber + 5);
            
            QString preview;
            for (int i = startLine; i < endLine; i++) {
                QString lineNum = QString::number(i + 1).rightJustified(4, ' ');
                QString line = lines[i];
                preview += QString("%1: %2\n").arg(lineNum).arg(line);
            }
            
            m_PreviewText->setPlainText(preview);
            
            // Highlight the matching line
            QTextCursor cursor = m_PreviewText->textCursor();
            int targetLine = match.lineNumber - startLine - 1;
            cursor.movePosition(QTextCursor::Start);
            for (int i = 0; i < targetLine; i++) {
                cursor.movePosition(QTextCursor::Down);
            }
            cursor.movePosition(QTextCursor::EndOfLine);
            m_PreviewText->setTextCursor(cursor);
            m_PreviewText->ensureCursorVisible();
        }
    } else {
        m_PreviewText->clear();
    }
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
    
    SearchMatch match = data.value<SearchMatch>();
    
    if (!m_MainWindow) {
        return;
    }
    m_MainWindow->openFile(match.filePath);
    auto edit = qobject_cast<SourceCodeEdit *>(m_MainWindow->findTabWidget(match.filePath));
    if (!edit) {
        return;
    }
    const auto block = edit->document()->findBlockByNumber(match.lineNumber - 1);
    if (!block.isValid() || block.text() != match.lineText) {
        m_LabelStatus->setText(tr("The file changed. Run the search again."));
        return;
    }
    QTextCursor cursor(block);
    cursor.setPosition(block.position() + match.matchStart);
    cursor.setPosition(cursor.position() + match.matchLength, QTextCursor::KeepAnchor);
    edit->setTextCursor(cursor);
    edit->ensureCursorVisible();
}

