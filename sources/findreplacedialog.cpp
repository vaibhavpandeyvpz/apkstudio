#include <QFormLayout>
#include <QGroupBox>
#include <QMainWindow>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>
#include "findreplacedialog.h"
#include "searchpattern.h"

FindReplaceDialog::FindReplaceDialog(const bool replace, QWidget *parent)
    : QDialog(parent), m_Edit(nullptr)
{
    auto layout = new QVBoxLayout(this);
    layout->addLayout(buildForm(replace));
    layout->addWidget(buildButtonBox(replace));
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);
    setMinimumSize(420, 192);
    setWindowTitle(tr(replace ? "Find & Replace" : "Find"));
    m_EditFind->setFocus();
    m_RadioDown->setChecked(true);
}

QWidget *FindReplaceDialog::buildButtonBox(const bool replace)
{
    m_Buttons = new QDialogButtonBox(this);
    auto find = m_Buttons->addButton(tr("Find"), QDialogButtonBox::AcceptRole);
    find->setDefault(true);
    connect(find, &QPushButton::clicked, this, &FindReplaceDialog::handleFind);
    if (replace) {
        auto replaceb = m_Buttons->addButton(tr("Replace"), QDialogButtonBox::ActionRole);
        auto replaceall = m_Buttons->addButton(tr("Replace all"), QDialogButtonBox::ActionRole);
        connect(replaceb, &QPushButton::clicked, this, &FindReplaceDialog::handleReplace);
        connect(replaceall, &QPushButton::clicked, this, &FindReplaceDialog::handleReplaceAll);
    }
    return m_Buttons;
}

QLayout *FindReplaceDialog::buildForm(const bool replace)
{
    auto directions = new QGroupBox(tr("Direction"), this);
    auto flags = new QGroupBox(tr("Options"), this);
    auto directionsl = new QVBoxLayout(directions);
    auto flagsl = new QVBoxLayout(flags);
    auto form = new QFormLayout;
    directionsl->addWidget(new QRadioButton(tr("Up"), this));
    directionsl->addWidget(m_RadioDown = new QRadioButton(tr("Down"), this));
    flagsl->addWidget(m_CheckCase = new QCheckBox(tr("Match case"), this));
    flagsl->addWidget(m_CheckWhole = new QCheckBox(tr("Whole words"), this));
    flagsl->addWidget(m_CheckRegexp = new QCheckBox(tr("Regular expression"), this));
    m_CheckRegexp->setObjectName("RegularExpression");
    form->addRow(tr("Find"), m_EditFind = new QLineEdit(this));
    if (replace) {
        form->addRow(tr("Replace"), m_EditReplacement = new QLineEdit(this));
    }
    auto options = new QHBoxLayout;
    options->addWidget(directions);
    options->addWidget(flags);
    auto layout = new QVBoxLayout;
    layout->addLayout(form);
    layout->addLayout(options);
    layout->addWidget(m_LabelMessage = new QLabel(tr("Ready"), this));
    m_LabelMessage->setAlignment(Qt::AlignTop | Qt::AlignRight);
    m_LabelMessage->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    return layout;
}

bool FindReplaceDialog::searchPattern(QRegularExpression &pattern)
{
    const QString term = m_EditFind->text();
    if (!m_Edit || term.isEmpty()) {
        m_LabelMessage->setText(tr("Enter a search term."));
        return false;
    }
    pattern = makeSearchPattern(term, m_CheckRegexp->isChecked(),
                                m_CheckWhole->isChecked(), m_CheckCase->isChecked());
    if (!pattern.isValid()) {
        m_LabelMessage->setText(pattern.errorString());
        return false;
    }
    m_LabelMessage->clear();
    return true;
}

void FindReplaceDialog::handleFind()
{
    QRegularExpression pattern;
    if (!searchPattern(pattern)) {
        return;
    }
    auto cursor = m_Edit->textCursor();
    const bool down = m_RadioDown->isChecked();
    const QString text = m_Edit->toPlainText();
    auto matches = pattern.globalMatch(text, down ? cursor.selectionEnd() : 0);
    QRegularExpressionMatch target;
    while (matches.hasNext()) {
        const auto match = matches.next();
        if (!down && match.capturedEnd() > cursor.selectionStart()) {
            break;
        }
        if (match.capturedLength()) {
            target = match;
            if (down) {
                break;
            }
        }
    }
    if (!target.hasMatch()) {
        m_LabelMessage->setText(tr("No further matches."));
        return;
    }
    cursor.setPosition(target.capturedStart());
    cursor.setPosition(target.capturedEnd(), QTextCursor::KeepAnchor);
    m_Edit->setTextCursor(cursor);
    m_Edit->ensureCursorVisible();
}

void FindReplaceDialog::handleReplace()
{
    QRegularExpression pattern;
    if (!m_EditReplacement || !searchPattern(pattern) || m_Edit->isReadOnly()) {
        return;
    }
    auto cursor = m_Edit->textCursor();
    const int start = cursor.selectionStart();
    const auto match = pattern.match(m_Edit->toPlainText(), start);
    if (cursor.hasSelection() && match.hasMatch() && match.capturedStart() == start
            && match.capturedEnd() == cursor.selectionEnd()) {
        cursor.insertText(m_EditReplacement->text());
        if (!m_RadioDown->isChecked()) {
            cursor.setPosition(start);
        }
        m_Edit->setTextCursor(cursor);
    }
    handleFind();
}

void FindReplaceDialog::handleReplaceAll()
{
    QRegularExpression pattern;
    if (!m_EditReplacement || !searchPattern(pattern) || m_Edit->isReadOnly()) {
        return;
    }
    // Search the original text once. Applying edits in reverse keeps offsets
    // valid even when replacements contain the search term.
    const QString text = m_Edit->toPlainText();
    auto matches = pattern.globalMatch(text);
    QList<QPair<int, int>> ranges;
    while (matches.hasNext()) {
        const auto match = matches.next();
        if (match.capturedLength() > 0) {
            ranges.append(qMakePair(int(match.capturedStart()), int(match.capturedEnd())));
        }
    }
    auto cursor = m_Edit->textCursor();
    cursor.beginEditBlock();
    for (auto it = ranges.crbegin(); it != ranges.crend(); ++it) {
        cursor.setPosition(it->first);
        cursor.setPosition(it->second, QTextCursor::KeepAnchor);
        cursor.insertText(m_EditReplacement->text());
    }
    cursor.endEditBlock();
    m_LabelMessage->setText(tr("Replaced %1 occurrences.").arg(ranges.size()));
}

void FindReplaceDialog::setTextEdit(QPlainTextEdit *edit)
{
    m_Edit = edit;
    m_Buttons->setEnabled(edit != nullptr);
}
