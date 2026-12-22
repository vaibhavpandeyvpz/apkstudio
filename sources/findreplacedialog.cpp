#include "findreplacedialog.h"
#include "searchpattern.h"
#include "studio.h"
#include <QPushButton>
#include <QShortcut>
#include <QToolButton>
#include <QVBoxLayout>

FindReplaceDialog::FindReplaceDialog(bool replace, QWidget *parent)
    : QDialog(parent)
{
    if (parent) setWindowFlags(Qt::Widget);
    setObjectName("InlineFind");
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 4, 8, 4);
    auto line = new QHBoxLayout;
    m_EditFind = new QLineEdit(this);
    m_EditFind->setPlaceholderText(tr("Find in file"));
    m_EditFind->setAccessibleName(tr("Find in file"));
    m_EditFind->setClearButtonEnabled(true);
    m_EditFind->addAction(Studio::icon("search"), QLineEdit::LeadingPosition);
    line->addWidget(m_EditFind, 1);
    if (replace) {
        m_EditReplacement = new QLineEdit(this);
        m_EditReplacement->setPlaceholderText(tr("Replace with"));
        m_EditReplacement->setAccessibleName(tr("Replace with"));
        line->addWidget(m_EditReplacement, 1);
    }
    m_Buttons = new QDialogButtonBox(this);
    auto button = [this](const QString &label, auto handler) {
        auto b = m_Buttons->addButton(label, QDialogButtonBox::ActionRole);
        b->setAutoDefault(false);
        connect(b, &QPushButton::clicked, this, handler);
    };
    button(tr("↑"), [this] { m_Backwards = true; handleFind(); m_Backwards = false; });
    button(tr("↓"), &FindReplaceDialog::handleFind);
    const auto arrows = m_Buttons->buttons();
    arrows.first()->setAccessibleName(tr("Previous match"));
    arrows.last()->setAccessibleName(tr("Next match"));
    if (replace) {
        button(tr("Replace"), &FindReplaceDialog::handleReplace);
        button(tr("All"), &FindReplaceDialog::handleReplaceAll);
        connect(m_EditReplacement, &QLineEdit::returnPressed, this, &FindReplaceDialog::handleReplace);
    }
    connect(m_EditFind, &QLineEdit::returnPressed, this, &FindReplaceDialog::handleFind);
    arrows.first()->setToolTip(tr("Previous match"));
    arrows.last()->setToolTip(tr("Next match"));
    line->addWidget(m_Buttons);
    auto close = new QToolButton(this);
    close->setIcon(Studio::icon("close"));
    close->setToolTip(tr("Close (Esc)"));
    line->addWidget(close);
    connect(close, &QToolButton::clicked, this, &QDialog::reject);
    layout->addLayout(line);
    auto flags = new QHBoxLayout;
    flags->addWidget(m_CheckCase = new QCheckBox(tr("Match case"), this));
    flags->addWidget(m_CheckWhole = new QCheckBox(tr("Whole words"), this));
    flags->addWidget(m_CheckRegexp = new QCheckBox(tr("Regular expression"), this));
    m_CheckRegexp->setObjectName("RegularExpression");
    flags->addWidget(m_LabelMessage = new QLabel(this), 1);
    m_LabelMessage->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addLayout(flags);
    auto esc = new QShortcut(Qt::Key_Escape, this);
    esc->setContext(Qt::WidgetWithChildrenShortcut);
    connect(esc, &QShortcut::activated, this, &QDialog::reject);
    connect(this, &QDialog::finished, this, [this] { if (m_Edit) m_Edit->setFocus(); });
}

void FindReplaceDialog::focusQuery()
{
    if (m_Edit && m_Edit->textCursor().hasSelection()) {
        auto text = m_Edit->textCursor().selectedText();
        if (!text.contains(QChar::ParagraphSeparator)) m_EditFind->setText(text);
    }
    m_EditFind->setFocus();
    m_EditFind->selectAll();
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
    const bool down = !m_Backwards;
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
        if (m_Backwards) {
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
