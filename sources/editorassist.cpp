#include "sourcecodeedit.h"
#include "studio.h"
#include <QMenu>
#include <QApplication>
#include <QScrollBar>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVariantAnimation>
#include <QWheelEvent>

void SourceCodeEdit::smartSelect(bool shrink)
{
    const auto current = textCursor();
    if (shrink) {
        if (!m_SelectionHistory.isEmpty()) setTextCursor(m_SelectionHistory.takeLast());
        return;
    }
    const auto start = current.selectionStart();
    const auto end = current.selectionEnd();
    QTextCursor next(document());
    next.select(QTextCursor::Document);
    const auto consider = [&](int left, int right) {
        if (left <= start && right >= end && (left < start || right > end)
                && right - left < next.selectionEnd() - next.selectionStart()) {
            next.setPosition(left);
            next.setPosition(right, QTextCursor::KeepAnchor);
        }
    };
    auto token = current;
    token.select(QTextCursor::WordUnderCursor);
    consider(token.selectionStart(), token.selectionEnd());
    consider(current.block().position(), current.block().position() + current.block().length() - 1);
    auto owner = source();
    if (owner->m_StructureTimer->isActive()) owner->rebuildStructure();
    for (auto i = owner->m_Pairs.cbegin(); i != owner->m_Pairs.cend(); ++i) {
        if (i.key() < i.value()) {
            consider(i.key() + 1, i.value());
            consider(i.key(), i.value() + 1);
        }
    }
    for (auto i = owner->m_Folds.cbegin(); i != owner->m_Folds.cend(); ++i) {
        if (i.key() > current.blockNumber()) break;
        const auto last = document()->findBlockByNumber(i.value());
        consider(document()->findBlockByNumber(i.key()).position(), last.position() + last.length() - 1);
    }
    if (next.selectionStart() != start || next.selectionEnd() != end) {
        m_SelectionHistory.append(current);
        setTextCursor(next);
    }
}

void SourceCodeEdit::quickFix()
{
    const auto row = textCursor().blockNumber();
    const auto point = viewport()->mapToGlobal(cursorRect().bottomLeft());
    const auto issues = diagnostics();
    for (const auto &issue : issues) {
        if (issue.location.lineNumber != row + 1 || issue.fix == Smali::Diagnostic::None) continue;
        const bool close = issue.fix == Smali::Diagnostic::EndMethod;
        QMenu menu;
        menu.addAction(close ? tr("Insert missing .end method") : tr("Remove invalid directive"));
        // Syntax highlighting can advance the revision without editing text.
        const auto before = toPlainText();
        if (!menu.exec(point) || textCursor().blockNumber() != row || before != toPlainText()) return;
        auto cursor = textCursor();
        cursor.beginEditBlock();
        if (close) {
            auto block = cursor.block().next();
            while (block.isValid() && !block.text().trimmed().startsWith(".method ")) block = block.next();
            if (block.isValid()) {
                cursor.setPosition(block.position());
                cursor.insertText(".end method\n\n");
            } else {
                cursor.movePosition(QTextCursor::End);
                cursor.insertText("\n.end method\n");
            }
        } else {
            cursor.movePosition(QTextCursor::StartOfBlock);
            cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            cursor.removeSelectedText();
        }
        cursor.endEditBlock();
        setTextCursor(cursor);
        return;
    }
    QToolTip::showText(point, tr("No automatic fix for this line."), this);
}

void SourceCodeEdit::setSticky(bool on)
{
    m_ShowSticky = on;
    if (!m_Sticky) {
        m_Sticky = new QToolButton(this);
        m_Sticky->setObjectName("StickyMethod");
        m_Sticky->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        m_Sticky->setIcon(Studio::icon("code"));
        connect(m_Sticky, &QToolButton::clicked, this, [this] {
            gotoLine(m_StickyRow + 1);
            setFocus();
        });
        connect(verticalScrollBar(), &QScrollBar::valueChanged, this, &SourceCodeEdit::updateSticky);
    }
    m_Sticky->setVisible(on && m_FilePath.endsWith(".smali", Qt::CaseInsensitive));
    handleBlockCountChanged(0);
    updateSticky();
}

void SourceCodeEdit::updateSticky()
{
    if (!m_Sticky || m_Sticky->isHidden()) return;
    const auto owner = source();
    const auto top = firstVisibleBlock().blockNumber();
    const int cursor = textCursor().blockNumber();
    auto label = m_FilePath.section('/', -1).section('.', 0, 0);
    m_StickyRow = 0;
    auto it = owner->m_Methods.upperBound(top);
    if (it != owner->m_Methods.cbegin()) {
        --it;
        if (owner->m_Folds.value(it.key(), -1) >= top) m_StickyRow = it.key();
    }
    if (cursorRect().intersects(viewport()->rect()) || !m_StickyRow) {
        it = owner->m_Methods.upperBound(cursor);
        if (it != owner->m_Methods.cbegin()) {
            --it;
            if (owner->m_Folds.value(it.key(), -1) >= cursor) m_StickyRow = it.key();
        }
    }
    if (m_StickyRow) label += "   ›   " + owner->m_Methods.value(m_StickyRow);
    m_Sticky->setText(m_Sticky->fontMetrics().elidedText(label, Qt::ElideMiddle, qMax(0, width() - 64)));
    m_Sticky->setToolTip(tr("Go to %1 · line %2").arg(label.toHtmlEscaped()).arg(m_StickyRow + 1));
}

void SourceCodeEdit::resetChanges()
{
    m_SavedLines = toPlainText().split('\n');
    m_ChangedRows.clear();
    m_Sidebar->update();
}

void SourceCodeEdit::markChanges()
{
    m_ChangedRows.clear();
    if (!document()->isModified() || m_SavedLines.isEmpty()) return;
    int left = 0;
    auto first = document()->begin();
    while (first.isValid() && left < m_SavedLines.size() && first.text() == m_SavedLines.at(left)) {
        ++left;
        first = first.next();
    }
    int end = m_SavedLines.size();
    auto last = document()->lastBlock();
    while (last.isValid() && last.blockNumber() >= left && end > left && last.text() == m_SavedLines.at(end - 1)) {
        --end;
        last = last.previous();
    }
    for (auto block = first; block.isValid() && block.blockNumber() <= last.blockNumber(); block = block.next()) {
        if (m_SavedLines.value(block.blockNumber()) != block.text() || block.blockNumber() >= m_SavedLines.size()) {
            m_ChangedRows.insert(block.blockNumber());
        }
    }
    if (m_ChangedRows.isEmpty() && end > left) m_ChangedRows.insert(qMin(left, blockCount() - 1));
}

void SourceCodeEdit::setSearchHits(const QList<SearchMatch> &hits)
{
    m_SearchHits.clear();
    for (const auto &hit : hits) m_SearchHits[hit.lineNumber - 1].append(hit);
    viewport()->update();
}

void SourceCodeEdit::zoomEditor(int steps)
{
    m_ScrollOffset = 0;
    auto face = font();
    const int size = steps ? qBound(7, face.pointSize() + steps, 48) : Studio::editorFont().pointSize();
    face.setPointSize(size);
    setFont(face);
    setTabStopDistance(4 * fontMetrics().horizontalAdvance(' '));
    handleBlockCountChanged(0);
    document()->markContentsDirty(0, document()->characterCount());
}

void SourceCodeEdit::restoreScroll(int line, int offset)
{
    const int height = qMax(1, fontMetrics().height());
    scrollToPixel(qBound(0, line, verticalScrollBar()->maximum()) * height + qBound(0, offset, height - 1));
}

// The text layout scrolls by visual lines. Offset the viewport and gutter
// together for the fractional part of a touchpad or wheel movement.
void SourceCodeEdit::scrollToPixel(int pixel)
{
    auto bar = verticalScrollBar();
    const int height = qMax(1, fontMetrics().height());
    pixel = qBound(0, pixel, bar->maximum() * height);
    bar->setValue(pixel / height);
    if (m_ScrollOffset != pixel % height) {
        m_ScrollOffset = pixel % height;
        handleBlockCountChanged(0);
    }
}

void SourceCodeEdit::wheelEvent(QWheelEvent *event)
{
    const auto delta = event->angleDelta().y();
    if (event->modifiers() & Qt::ControlModifier) {
        if (delta) zoomEditor(delta > 0 ? 1 : -1);
        event->accept();
        return;
    }
    if (event->modifiers() || (!delta && !event->pixelDelta().y())) {
        QPlainTextEdit::wheelEvent(event);
        return;
    }
    const int step = qMax(1, fontMetrics().height());
    auto bar = verticalScrollBar();
    const int current = bar->value() * step + m_ScrollOffset;
    if (event->pixelDelta().y()) {
        if (m_Scroll) m_Scroll->stop();
        scrollToPixel(current - event->pixelDelta().y());
    } else {
        if (!m_Scroll) {
            m_Scroll = new QVariantAnimation(this);
            m_Scroll->setDuration(105);
            m_Scroll->setEasingCurve(QEasingCurve::OutQuad);
            connect(m_Scroll, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
                scrollToPixel(v.toInt());
            });
            connect(bar, &QScrollBar::sliderPressed, m_Scroll, &QVariantAnimation::stop);
            connect(this, &QPlainTextEdit::cursorPositionChanged, m_Scroll, &QVariantAnimation::stop);
        }
        const int base = m_Scroll->state() == QAbstractAnimation::Running ? m_Scroll->endValue().toInt() : current;
        m_Scroll->stop();
        m_WheelPixels -= delta * QApplication::wheelScrollLines() * step;
        const int target = qBound(0, base + m_WheelPixels / 120, bar->maximum() * step);
        m_WheelPixels %= 120;
        if (m_Reduced) {
            scrollToPixel(target);
        } else {
            m_Scroll->setStartValue(current);
            m_Scroll->setEndValue(target);
            m_Scroll->start();
        }
    }
    event->accept();
}
