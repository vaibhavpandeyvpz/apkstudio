#include <QApplication>
#include <QToolButton>
#include <QDir>
#include <QToolTip>
#include <QHelpEvent>
#include <QRegularExpression>
#include <QAbstractItemView>
#include <QCompleter>
#include <QStringListModel>
#include <QTimer>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QPainter>
#include <QScrollBar>
#include <QSettings>
#include <QTextBlock>
#include "sourcecodeedit.h"
#include "themedsyntaxhighlighter.h"
#include "studio.h"

#define TAB_STOP_WIDTH 4

namespace {
// Reserve space in the view only. Extra document blocks would break offsets,
// syntax highlighting, undo and the exact bytes written by Save.
class SmaliLayout final : public QPlainTextDocumentLayout
{
public:
    explicit SmaliLayout(SourceCodeEdit *editor)
        : QPlainTextDocumentLayout(editor->document()), m_Editor(editor) {}

    QRectF blockBoundingRect(const QTextBlock &block) const override
    {
        auto rect = QPlainTextDocumentLayout::blockBoundingRect(block);
        if (block.isValid() && block.isVisible() && block.layout()->lineCount()) {
            auto line = block.layout()->lineAt(0);
            const int height = m_Editor->lensHeight(block);
            if (line.y() != height) {
                line.setPosition({line.x(), qreal(height)});
            }
            rect.setHeight(line.height() + height + (block.next().isValid() ? 0 : document()->documentMargin()));
        }
        return rect;
    }
private:
    SourceCodeEdit *m_Editor;
};
}

SourceCodeEdit::SourceCodeEdit(QWidget *parent)
    : QPlainTextEdit(parent)
{
    m_Sidebar = new SourceCodeSidebarWidget(this);
    setupFeatures();
    applyAppearance();
    setCursorWidth(2);
    setFrameStyle(QFrame::NoFrame);
    setTabChangesFocus(false);
    setAcceptDrops(false);
    setWordWrapMode(QTextOption::NoWrap);
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &SourceCodeEdit::handleCursorPositionChanged);
    connect(this, &QPlainTextEdit::blockCountChanged, this, &SourceCodeEdit::handleBlockCountChanged);
    connect(this, &QPlainTextEdit::textChanged, this, &SourceCodeEdit::handleTextChanged);
    connect(this, &QPlainTextEdit::updateRequest, this, &SourceCodeEdit::handleUpdateRequest);
}

QRectF SourceCodeEdit::blockBoundingGeometryProxy(const QTextBlock &block)
{
    return blockBoundingGeometry(block);
}

QRectF SourceCodeEdit::blockBoundingRectProxy(const QTextBlock &block)
{
    return blockBoundingRect(block);
}

QPointF SourceCodeEdit::contentOffsetProxy()
{
    return contentOffset();
}

QString SourceCodeEdit::filePath()
{
    return m_FilePath;
}

QTextBlock SourceCodeEdit::firstVisibleBlockProxy()
{
    return firstVisibleBlock();
}

void SourceCodeEdit::gotoLine(const int no)
{
    const QTextBlock block = document()->findBlockByNumber(no - 1);
    if (block.isValid()) {
        setTextCursor(QTextCursor(block));
        centerCursor();
    }
}

void SourceCodeEdit::handleBlockCountChanged(const int count)
{
    Q_UNUSED(count)
    const int width = m_Sidebar->sizeHint().width();
    const int mapWidth = m_Map->isHidden() ? 0 : 76;
    const int header = m_Sticky && !m_Sticky->isHidden() ? m_Sticky->fontMetrics().height() + 10 : 0;
    setViewportMargins(width, header - m_ScrollOffset, mapWidth, 0);
    if (header) {
        m_Sticky->setGeometry(0, 0, this->width(), header);
        m_Sticky->raise();
        updateSticky();
    }
    m_Map->setGeometry(viewport()->geometry().right() + 1, header, mapWidth, viewport()->height() - m_ScrollOffset);
    m_Sidebar->setGeometry(0, viewport()->y(), width, viewport()->height());
}

void SourceCodeEdit::handleCursorPositionChanged()
{
    QList<QTextEdit::ExtraSelection> selections;
    if (!isReadOnly()) {
        QTextEdit::ExtraSelection selection;
        QColor highlight = palette().color(QPalette::Highlight);
        highlight.setAlpha(110);
        selection.format.setBackground(highlight);
        selection.format.setProperty(QTextCharFormat::FullWidthSelection, true);
        selection.cursor = textCursor();
        selection.cursor.clearSelection();
        selections.append(selection);
    }
    revealCursor();
    updateSticky();
    decorate(selections);
    selections.append(m_Underlines);
    setExtraSelections(selections);
}

void SourceCodeEdit::handleUpdateRequest(const QRect &rect, const int column)
{
    m_Map->update();
    if (column) {
        m_Sidebar->scroll(0, column);
    }
    m_Sidebar->update(0, rect.y(), m_Sidebar->width(), rect.height());
    if (rect.contains(viewport()->rect())) {
        handleBlockCountChanged(0);
    }
}

void SourceCodeEdit::handleTextChanged()
{
    m_SelectionHistory.clear();
    m_SearchHits.clear();
    m_Messages.clear();
    if (m_AnalysisTimer) {
        m_Underlines.clear();
        m_AnalysisTimer->start();
    }
    handleCursorPositionChanged();
    handleBlockCountChanged(0);
}

bool SourceCodeEdit::indentText(const bool forward)
{
    const auto selection = textCursor();
    const bool selected = selection.hasSelection();
    if (!selected && forward) {
        return false;
    }
    const int first = document()->findBlock(selection.selectionStart()).blockNumber();
    const int end = selected ? selection.selectionEnd() - 1 : selection.position();
    const int last = document()->findBlock(end).blockNumber();
    QTextCursor cursor(document());
    cursor.beginEditBlock();
    for (int i = first; i <= last; ++i) {
        const auto block = document()->findBlockByNumber(i);
        cursor.setPosition(block.position());
        if (forward) {
            cursor.insertText(QString(TAB_STOP_WIDTH, ' '));
        } else {
            const QString text = block.text();
            const bool tab = text.startsWith('\t');
            int count = tab ? 1 : 0;
            while (!tab && count < TAB_STOP_WIDTH && count < text.size() && text.at(count) == ' ') {
                ++count;
            }
            cursor.setPosition(block.position() + count, QTextCursor::KeepAnchor);
            cursor.removeSelectedText();
        }
    }
    cursor.endEditBlock();
    if (selected) {
        cursor.setPosition(document()->findBlockByNumber(first).position());
        cursor.setPosition(document()->findBlockByNumber(last).position(), QTextCursor::KeepAnchor);
        cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        setTextCursor(cursor);
    }
    return true;
}

void SourceCodeEdit::toggleComment()
{
    if (!m_Completer || isReadOnly()) {
        return;
    }
    auto cursor = textCursor();
    const auto first = document()->findBlock(cursor.selectionStart());
    const auto last = document()->findBlock(qMax(cursor.selectionStart(), cursor.selectionEnd() - 1));
    const bool selection = cursor.hasSelection();
    bool remove = true;
    for (auto block = first; block.isValid() && block != last.next(); block = block.next()) {
        const auto text = block.text().trimmed();
        if (!text.isEmpty() && !text.startsWith('#')) {
            remove = false;
        }
    }
    cursor.beginEditBlock();
    for (auto block = first; block.isValid() && block != last.next(); block = block.next()) {
        const auto line = block.text();
        int indent = 0;
        while (indent < line.size() && line.at(indent).isSpace()) {
            ++indent;
        }
        if (indent == line.size() && first != last) {
            continue;
        }
        cursor.setPosition(block.position() + indent);
        if (remove && indent < line.size()) {
            cursor.deleteChar();
            if (line.mid(indent + 1, 1) == " ") {
                cursor.deleteChar();
            }
        } else {
            cursor.insertText("# ");
        }
    }
    cursor.endEditBlock();
    if (selection) {
        cursor.setPosition(first.position());
        cursor.setPosition(last.position() + last.length() - 1, QTextCursor::KeepAnchor);
        setTextCursor(cursor);
    }
}

bool SourceCodeEdit::pairCharacter(QKeyEvent *event)
{
    if (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) {
        return false;
    }
    auto cursor = textCursor();
    const auto line = cursor.block().text();
    const int column = cursor.positionInBlock();
    const QString opens = "([{\"'";
    const QString closes = ")]}\"'";
    if (event->key() == Qt::Key_Backspace && !cursor.hasSelection() && column && column < line.size()) {
        const int pair = opens.indexOf(line.at(column - 1));
        if (pair >= 0 && closes.at(pair) == line.at(column)) {
            cursor.beginEditBlock();
            cursor.deletePreviousChar();
            cursor.deleteChar();
            cursor.endEditBlock();
            return true;
        }
    }
    const auto typed = event->text();
    if (typed.size() != 1 || (!opens.contains(typed) && !closes.contains(typed))) {
        return false;
    }
    const int index = opens.indexOf(typed);
    if (cursor.hasSelection() && index >= 0) {
        const auto from = cursor.selectionStart();
        const auto to = cursor.selectionEnd();
        cursor.beginEditBlock();
        cursor.setPosition(to);
        cursor.insertText(closes.mid(index, 1));
        cursor.setPosition(from);
        cursor.insertText(typed);
        cursor.endEditBlock();
        cursor.setPosition(from + 1);
        cursor.setPosition(to + 1, QTextCursor::KeepAnchor);
        setTextCursor(cursor);
        return true;
    }
    QChar quote;
    bool escaped = false;
    for (int i = 0; i < column; ++i) {
        const auto c = line.at(i);
        if (quote.isNull()) {
            if (c == '#') {
                return false;
            }
            if (c == '"' || c == '\'') {
                quote = c;
            }
        } else {
            if (!escaped && c == quote) {
                quote = {};
            }
            escaped = !escaped && c == '\\';
        }
    }
    if (escaped || (!quote.isNull() && typed.at(0) != quote)) {
        return false;
    }
    if (closes.contains(typed) && line.mid(column, 1) == typed) {
        cursor.movePosition(QTextCursor::Right);
        setTextCursor(cursor);
        return true;
    }
    // '[' introduces a Smali array descriptor. It has no closing delimiter.
    if (!quote.isNull() || index < 0 || typed == "["
            || (column < line.size() && !line.at(column).isSpace() && !closes.contains(line.at(column)))) {
        return false;
    }
    cursor.insertText(typed + closes.at(index));
    cursor.movePosition(QTextCursor::Left);
    setTextCursor(cursor);
    return true;
}

void SourceCodeEdit::keyPressEvent(QKeyEvent *event)
{
    if (isReadOnly()) return QPlainTextEdit::keyPressEvent(event);
    if (isReadOnly()) {
        QPlainTextEdit::keyPressEvent(event);
        return;
    }
    const auto modifiers = event->modifiers();
    const int key = event->key();
    if (event->matches(QKeySequence::Undo) || event->matches(QKeySequence::Redo)) {
        m_Cursors.clear();
    }
    if (!m_Cursors.isEmpty() && !(modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
            && editCursors(key, event->text(), modifiers.testFlag(Qt::ShiftModifier))) {
        return;
    }
    if (m_Completer) {
        if (m_Completer->popup()->isVisible() && (key == Qt::Key_Enter || key == Qt::Key_Return
                || key == Qt::Key_Tab || key == Qt::Key_Backtab || key == Qt::Key_Escape)) {
            event->ignore();
            return;
        }
        if (key == Qt::Key_Slash && modifiers == Qt::ControlModifier) {
            toggleComment();
            return;
        }
        if (pairCharacter(event)) {
            m_Completer->popup()->hide();
            return;
        }
        if (key == Qt::Key_Space && modifiers == Qt::ControlModifier) {
            completeSmali();
            return;
        }
    }
    if (key == Qt::Key_U && (modifiers == Qt::ControlModifier
            || modifiers == (Qt::ControlModifier | Qt::ShiftModifier))) {
        transformText(modifiers == Qt::ControlModifier);
        return;
    }
    if ((key == Qt::Key_Up || key == Qt::Key_Down)
            && modifiers == (Qt::ControlModifier | Qt::ShiftModifier)) {
        moveSelection(key == Qt::Key_Up);
        return;
    }
    QTextCursor cursor = textCursor();
    switch (key) {
    case Qt::Key_Backtab:
    case Qt::Key_Tab: {
        const bool forward = key == Qt::Key_Tab && !modifiers.testFlag(Qt::ShiftModifier);
        if (indentText(forward)) {
            event->accept();
            return;
        } else if (forward) {
            cursor.insertText(QString(TAB_STOP_WIDTH, ' '));
            setTextCursor(cursor);
            event->accept();
            return;
        }
        break;
    }
    case Qt::Key_Down:
    case Qt::Key_Up:
    case Qt::Key_PageDown:
    case Qt::Key_PageUp:
        if (modifiers == Qt::ControlModifier) {
            if (key == Qt::Key_PageUp || key == Qt::Key_PageDown) {
                verticalScrollBar()->triggerAction(key == Qt::Key_PageDown
                    ? QAbstractSlider::SliderPageStepAdd : QAbstractSlider::SliderPageStepSub);
            } else {
                verticalScrollBar()->triggerAction(key == Qt::Key_Down
                    ? QAbstractSlider::SliderSingleStepAdd : QAbstractSlider::SliderSingleStepSub);
            }
            event->accept();
            return;
        }
        break;
    case Qt::Key_Escape:
        if (cursor.hasSelection()) {
            cursor.clearSelection();
            setTextCursor(cursor);
            event->accept();
            return;
        }
        break;
    case Qt::Key_Home:
    case Qt::Key_End:
        if (!event->modifiers().testFlag(Qt::ControlModifier)) {
            moveCursor(event->key() == Qt::Key_End);
            event->accept();
            return;
        }
        break;
    default:
        break;
    }
    QPlainTextEdit::keyPressEvent(event);
    if (m_Completer && !modifiers.testFlag(Qt::ControlModifier) && !modifiers.testFlag(Qt::AltModifier)
            && (!event->text().isEmpty() || key == Qt::Key_Backspace)) {
        const auto current = textCursor();
        const auto prefix = Smali::completionPrefix(current.block().text().left(current.positionInBlock()));
        if (prefix.size() >= 3 && !prefix.endsWith(';')) {
            completeSmali();
        } else {
            m_Completer->popup()->hide();
        }
    }
}

void SourceCodeEdit::moveCursor(const bool end)
{
    QTextCursor cursor = textCursor();
    const QString line = cursor.block().text();
    const int edge = end ? line.size() : 0;
    int target = edge;
    if (end) {
        while (target > 0 && line.at(target - 1).isSpace()) {
            --target;
        }
    } else {
        while (target < line.size() && line.at(target).isSpace()) {
            ++target;
        }
    }
    if (target == cursor.positionInBlock() || target == (end ? 0 : line.size())) {
        target = edge;
    }
    const auto mode = QApplication::keyboardModifiers().testFlag(Qt::ShiftModifier)
        ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor;
    cursor.setPosition(cursor.block().position() + target, mode);
    setTextCursor(cursor);
}

void SourceCodeEdit::moveSelection(const bool up)
{
    auto cursor = textCursor();
    const bool selected = cursor.hasSelection();
    const int column = cursor.positionInBlock();
    const auto first = document()->findBlock(cursor.selectionStart());
    const auto last = document()->findBlock(selected ? cursor.selectionEnd() - 1 : cursor.position());
    const auto adjacent = up ? first.previous() : last.next();
    if (!adjacent.isValid()) {
        return;
    }

    cursor.setPosition(first.position());
    cursor.setPosition(last.position() + last.length() - 1, QTextCursor::KeepAnchor);
    const QString lines = cursor.selectedText();
    const QString neighbor = adjacent.text();
    const int start = up ? adjacent.position() : first.position();
    const int end = up ? cursor.selectionEnd() : adjacent.position() + adjacent.length() - 1;
    cursor.setPosition(start);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
    cursor.insertText(up ? lines + '\n' + neighbor : neighbor + '\n' + lines);
    const int moved = up ? start : start + neighbor.length() + 1;
    if (selected) {
        cursor.setPosition(moved);
        cursor.setPosition(moved + lines.size(), QTextCursor::KeepAnchor);
    } else {
        cursor.setPosition(moved + column);
    }
    setTextCursor(cursor);
}

bool SourceCodeEdit::isTextFile(const QString &path)
{
    static const QStringList extensions{
        "java", "html", "properties", "smali", "txt", "xml", "yaml", "yml", "cpp",
        "h", "c", "hpp", "cc", "cxx", "js", "ts", "json", "css", "md", "sh",
        "bat", "cmake", "py", "gradle", "kt", "pro", "pri", "qrc", "ui", "qml"
    };
    if (!extensions.contains(QFileInfo(path).suffix().toLower())) {
        return false;
    }
    // Original APK resources can contain binary XML with a text extension.
    QFile file(path);
    return file.open(QIODevice::ReadOnly) && !file.peek(4096).contains('\0');
}

bool SourceCodeEdit::open(const QString &path)
{
    QFile file(path);
    if (!file.open(QFile::ReadOnly)) {
        return false;
    }
    const QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError || bytes.size() != file.size()
            || !bytes.isValidUtf8() || bytes.contains('\0')) {
        return false;
    }
    m_Crlf = bytes.contains("\r\n");
    m_Utf8Bom = bytes.startsWith("\xef\xbb\xbf");
    if (path.endsWith(".smali", Qt::CaseInsensitive)) {
        document()->setDocumentLayout(new SmaliLayout(this));
    }
    setPlainText(QString::fromUtf8(bytes));
    m_FilePath = path;
    loadNotes();
    resetChanges();
    rebuildStructure();
    const auto marks = QSettings().value("editor_bookmarks").toMap().value(path).toList();
    for (const auto &mark : marks) {
        const auto block = document()->findBlockByNumber(mark.toInt());
        if (block.isValid()) {
            m_Bookmarks << QTextCursor(block);
        }
    }
    setAccessibleName(QFileInfo(path).fileName());
    applyAppearance();
    if (path.endsWith(".smali", Qt::CaseInsensitive)) {
        setupSmali();
    }
    return true;
}

void SourceCodeEdit::applyAppearance()
{
    setFont(Studio::editorFont());
    m_ScrollOffset = 0;
    m_Reduced = QSettings().value("reduce_motion", false).toBool();
    setSticky(QSettings().value("editor_sticky", true).toBool());
    setTabStopDistance(TAB_STOP_WIDTH * fontMetrics().horizontalAdvance(' '));
    auto options = document()->defaultTextOption();
    options.setFlags(options.flags().setFlag(QTextOption::ShowTabsAndSpaces,
                     QSettings().value("editor_whitespaces", false).toBool()));
    document()->setDefaultTextOption(options);
    if (!m_FilePath.isEmpty() && !m_Original) {
        delete m_Highlighter;
        m_Highlighter = new ThemedSyntaxHighlighter(
            ThemedSyntaxHighlighter::theme(Studio::dark() ? "dark" : "light"),
            ThemedSyntaxHighlighter::definitions(QFileInfo(m_FilePath).suffix().toLower()), document());
    }
    handleBlockCountChanged(blockCount());
    handleCursorPositionChanged();
    m_Sidebar->update();
}

void SourceCodeEdit::setOverview(const Smali::Overview &overview, bool showCounts)
{
    m_Overview = overview;
    if (m_AnalysisTimer && !overview.root.isEmpty()) {
        m_AnalysisTimer->start();
    }
    m_Lenses.clear();
    if (m_ShowCounts != showCounts) {
        m_ShowCounts = showCounts;
        viewport()->setCursor(Qt::IBeamCursor);
        document()->markContentsDirty(0, document()->characterCount());
        m_Sidebar->update();
    }
    viewport()->update();
}

int SourceCodeEdit::lensHeight(const QTextBlock &block) const
{
    if (!m_ShowCounts || !block.isValid()) {
        return 0;
    }
    const auto text = block.text();
    const auto trimmed = QStringView(text).trimmed();
    if (!trimmed.startsWith(u".class") && !trimmed.startsWith(u".method") && !trimmed.startsWith(u".field")) {
        return 0;
    }
    return Smali::declarationName(text, {}).isEmpty() ? 0 : fontMetrics().height();
}

QString SourceCodeEdit::hoverText(int line, int column) const
{
    const auto owner = m_Original ? m_Original.data() : this;
    const auto text = document()->findBlockByNumber(line - 1).text();
    const auto note = noteAt(line - 1);
    if (!note.isEmpty() && column >= text.size()) return note.toHtmlEscaped().replace("\n", "<br>");
    const auto &catalog = owner->resources;
    const auto key = catalog.at(m_Completer ? Smali::maskLiterals(text) : text, column);
    if (!key.isEmpty() && catalog.entries.contains(key)) return catalog.hint(key);
    if (m_Completer) {
        const auto doc = Insight::opcodeHelp(text, column);
        if (!doc.isEmpty()) return doc;
        static const QRegularExpression reg(R"(\b[vp]\d+\b)");
        if (text.contains(reg)) {
            auto block = document()->findBlockByNumber(line - 1);
            QStringList method;
            while (block.isValid()) {
                method.prepend(block.text());
                if (method.first().trimmed().startsWith(".method ")) break;
                block = block.previous();
            }
            const auto info = Insight::registerHelp(method, method.size() - 1, column);
            if (!info.isEmpty()) return info;
        }
    }
    if (m_Overview.root.isEmpty()) {
        return {};
    }
    const auto symbol = Smali::symbolAt(toPlainText(), line, column);
    const auto match = m_Overview.definitions.value(m_Overview.resolve(symbol));
    if (match.filePath.isEmpty()) {
        return {};
    }
    return QString("<b>%1</b><br><code>%2</code><br>%3:%4")
        .arg(symbol.toHtmlEscaped(), match.lineText.trimmed().toHtmlEscaped(),
             QDir(m_Overview.root).relativeFilePath(match.filePath).toHtmlEscaped()).arg(match.lineNumber);
}

bool SourceCodeEdit::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress) {
        const auto mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton && mouse->modifiers().testFlag(Qt::AltModifier)) {
            toggleCursor(cursorForPosition(mouse->position().toPoint()));
            return true;
        }
        if (!m_Cursors.isEmpty()) {
            m_Cursors.clear();
            handleCursorPositionChanged();
        }
    }
    if (event->type() == QEvent::ToolTip) {
        auto help = static_cast<QHelpEvent *>(event);
        const auto cursor = cursorForPosition(help->pos());
        const auto tip = hoverText(cursor.blockNumber() + 1, cursor.positionInBlock());
        if (!tip.isEmpty()) {
            QToolTip::showText(help->globalPos(), tip, viewport());
            return true;
        }
    }
    if (m_ShowCounts && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseMove)) {
        auto mouse = static_cast<QMouseEvent *>(event);
        for (const auto &lens : std::as_const(m_Lenses)) {
            if (lens.rect.contains(mouse->position().toPoint())) {
                if (mouse->button() == Qt::LeftButton) {
                    const auto symbol = lens.symbol;
                    emit referencesRequested(symbol);
                    return true;
                }
                viewport()->setCursor(Qt::PointingHandCursor);
                return true;
            }
        }
        viewport()->setCursor(Qt::IBeamCursor);
    }
    return QPlainTextEdit::viewportEvent(event);
}

void SourceCodeEdit::paintEvent(QPaintEvent *event)
{
    QPlainTextEdit::paintEvent(event);
    QPainter line(viewport());
    drawGuides(line);
    const int offset = static_cast<int>((fontMetrics().horizontalAdvance('8') * 80)
                                        + contentOffset().x()
                                        + document()->documentMargin());
    QPen pen = line.pen();
    QColor eol = palette().color(QPalette::Text);
    eol.setAlpha(50);
    pen.setColor(eol);
    pen.setStyle(Qt::DotLine);
    line.setPen(pen);
    line.drawLine(offset, 0, offset, viewport()->height());
    if (!m_ShowCounts) {
        return;
    }
    auto small = QApplication::font();
    small.setPointSizeF(qMax(8.0, font().pointSizeF() - 2));
    line.setFont(small);
    line.setPen(palette().link().color());
    m_Lenses.clear();
    const QString owner = m_Overview.owners.value(m_FilePath);
    auto block = firstVisibleBlock();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    while (block.isValid() && top < viewport()->height()) {
        const int height = block.isVisible() ? lensHeight(block) : 0;
        if (height) {
            const auto symbol = Smali::declarationName(block.text(), owner);
            const int count = m_Overview.counts.value(symbol);
            const auto text = count == 1 ? tr("1 reference") : tr("%1 references").arg(count);
            const QRect rect(qRound(document()->documentMargin()), top, line.fontMetrics().horizontalAdvance(text) + 8, height);
            line.drawText(rect, Qt::AlignLeft | Qt::AlignVCenter, text);
            m_Lenses.append({rect, symbol});
        }
        top += int(blockBoundingRect(block).height());
        block = block.next();
    }
}

void SourceCodeEdit::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    handleBlockCountChanged(blockCount());
}

void SourceCodeEdit::setupSmali()
{
    viewport()->setMouseTracking(true);
    m_Completer = new QCompleter(this);
    m_Completer->setModel(new QStringListModel(m_Completer));
    m_Completer->setWidget(this);
    m_Completer->setModelSorting(QCompleter::CaseSensitivelySortedModel);
    m_Completer->setWrapAround(false);
    connect(m_Completer, qOverload<const QString &>(&QCompleter::activated), this, [this](const QString &text) {
        auto cursor = textCursor();
        const auto prefix = Smali::completionPrefix(cursor.block().text().left(cursor.positionInBlock()));
        if (text.startsWith(prefix)) {
            cursor.insertText(text.mid(prefix.size()));
            setTextCursor(cursor);
        }
    });
    m_AnalysisTimer = new QTimer(this);
    m_AnalysisTimer->setInterval(400);
    m_AnalysisTimer->setSingleShot(true);
    connect(m_AnalysisTimer, &QTimer::timeout, this, &SourceCodeEdit::analyzeSmali);
    analyzeSmali();
}

void SourceCodeEdit::completeSmali()
{
    if (!m_Completer || isReadOnly()) {
        return;
    }
    const auto cursor = textCursor();
    const QString before = cursor.block().text().left(cursor.positionInBlock());
    const auto prefix = Smali::completionPrefix(before);
    if (prefix.isEmpty() && !before.trimmed().isEmpty()) {
        m_Completer->popup()->hide();
        return;
    }
    QStringList suggestions = m_LocalCompletions;
    if (prefix.startsWith('L')) {
        const auto instruction = before.simplified().section(' ', 0, 0);
        const auto project = m_Overview.completions(prefix, instruction);
        if (prefix.contains("->") && m_Overview.definitions.contains(prefix.section("->", 0, 0))) {
            suggestions = project;
        } else {
            suggestions.append(project);
        }
        suggestions.removeDuplicates();
        suggestions.sort();
    }
    auto model = static_cast<QStringListModel *>(m_Completer->model());
    if (model->stringList() != suggestions) {
        model->setStringList(suggestions);
    }
    m_Completer->setCompletionPrefix(prefix);
    if (m_Completer->completionCount() == 0 ||
            (m_Completer->completionCount() == 1 && m_Completer->currentCompletion() == prefix)) {
        m_Completer->popup()->hide();
        return;
    }
    m_Completer->popup()->setCurrentIndex(m_Completer->completionModel()->index(0, 0));
    auto rect = cursorRect();
    rect.setWidth(qBound(240, m_Completer->popup()->sizeHintForColumn(0) + 32, 620));
    m_Completer->complete(rect);
}

void SourceCodeEdit::analyzeSmali()
{
    m_AnalysisTimer->stop();
    const auto result = Smali::analyze(m_FilePath, toPlainText(), m_Overview);
    m_LocalCompletions = result.completions;
    m_Diagnostics = result.diagnostics;
    m_Messages.clear();
    emit diagnosticsChanged();
    m_Underlines.clear();
    for (const auto &problem : m_Diagnostics) {
        const auto &match = problem.location;
        m_Messages.insert(match.lineNumber - 1, problem.message);
        const auto block = document()->findBlockByNumber(match.lineNumber - 1);
        QTextEdit::ExtraSelection mark;
        mark.cursor = QTextCursor(block);
        mark.cursor.setPosition(block.position() + match.matchStart);
        mark.cursor.setPosition(mark.cursor.position() + match.matchLength, QTextCursor::KeepAnchor);
        mark.format.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);
        mark.format.setUnderlineColor(Studio::error());
        mark.format.setToolTip(problem.message);
        m_Underlines.append(mark);
    }
    handleCursorPositionChanged();
}

QList<Smali::Diagnostic> SourceCodeEdit::diagnostics()
{
    if (m_AnalysisTimer && m_AnalysisTimer->isActive()) {
        analyzeSmali();
    }
    return m_Diagnostics;
}

bool SourceCodeEdit::save()
{
    if (isReadOnly()) return false;
    QSaveFile file(m_FilePath);
    if (!file.open(QIODevice::WriteOnly)) {
        return false;
    }
    QString text = document()->toRawText();
    text.replace(QChar::ParagraphSeparator, '\n');
    QByteArray bytes = text.toUtf8();
    if (m_Crlf) {
        bytes.replace("\n", "\r\n");
    }
    if (m_Utf8Bom) {
        bytes.prepend("\xef\xbb\xbf");
    }
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        return false;
    }
    document()->setModified(false);
    persistBookmarks();
    resetChanges();
    return true;
}

void SourceCodeEdit::transformText(const bool upper)
{
    QTextCursor cursor = textCursor();
    if (!cursor.hasSelection()) {
        cursor.select(QTextCursor::WordUnderCursor);
    }
    QString before = cursor.selectedText();
    QString after = upper ? before.toUpper() : before.toLower();
    if (before != after) {
        cursor.beginEditBlock();
        cursor.insertText(after);
        cursor.endEditBlock();
        setTextCursor(cursor);
    }
}

SourceCodeSidebarWidget::SourceCodeSidebarWidget(SourceCodeEdit *edit)
    : QWidget(edit), m_Edit(edit)
{
}

void SourceCodeSidebarWidget::paintEvent(QPaintEvent *e)
{
    QPainter painter(this);
    QTextBlock block = m_Edit->firstVisibleBlockProxy();
    int i = block.blockNumber();
    int top = static_cast<int>(m_Edit->blockBoundingGeometryProxy(block).translated(m_Edit->contentOffsetProxy()).top());
    int bottom = top + static_cast<int>(m_Edit->blockBoundingRectProxy(block).height());
    QRect full = e->rect();
    painter.fillRect(full, palette().color(QPalette::Base));
    auto source = m_Edit->source();
    QSet<int> marks;
    for (const auto &mark : std::as_const(source->m_Bookmarks)) {
        marks.insert(mark.blockNumber());
    }
    while (block.isValid() && (top <= full.bottom())) {
        if (block.isVisible() && (bottom >= full.top())) {
            QRect box(0, top + m_Edit->lensHeight(block), width(), m_Edit->fontMetrics().height());
            QFont font = painter.font();
            font.setFamily(m_Edit->font().family());
            font.setPointSize(m_Edit->font().pointSize());
            if (m_Edit->textCursor().blockNumber() == i) {
                painter.fillRect(box, palette().color(QPalette::Highlight));
                painter.setPen(palette().color(QPalette::HighlightedText));
                font.setWeight(QFont::Bold);
            } else {
                font.setWeight(QFont::Normal);
                painter.setPen(Studio::muted());
            }
            painter.setFont(font);
            painter.drawText(box.adjusted(12, 0, -18, 0), Qt::AlignRight | Qt::AlignVCenter, QString::number(i + 1));
            painter.setRenderHint(QPainter::Antialiasing);
            const int y = box.center().y();
            if (source->m_ChangedRows.contains(i)) {
                painter.fillRect(width() - 3, box.top(), 3, box.height(), palette().link());
            }
            if (marks.contains(i)) {
                painter.fillRect(3, y - 5, 7, 10, palette().link());
            }
            if (source->m_Folds.contains(i)) {
                painter.setPen(QPen(Studio::muted(), 1.6));
                const int x = width() - 9;
                if (block.next().isVisible()) {
                    painter.drawPolyline(QPolygon{{x - 4, y - 2}, {x, y + 2}, {x + 4, y - 2}});
                } else {
                    painter.drawPolyline(QPolygon{{x - 2, y - 4}, {x + 2, y}, {x - 2, y + 4}});
                }
            }
        }
        block = block.next();
        top = bottom;
        bottom = (top + static_cast<int>(m_Edit->blockBoundingRectProxy(block).height()));
        ++i;
    }
}

void SourceCodeSidebarWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        QTextCursor cursor = m_Edit->cursorForPosition(QPoint(0, event->position().toPoint().y()));
        if (event->position().x() >= width() - 17) {
            m_Edit->toggleFold(cursor.blockNumber());
            return;
        }
        if (event->position().x() < 13) {
            m_Edit->toggleBookmark(cursor.blockNumber());
            return;
        }
        cursor.select(QTextCursor::LineUnderCursor);
        m_Edit->setTextCursor(cursor);
    }
}

QSize SourceCodeSidebarWidget::sizeHint() const
{
    int digits = 1;
    int blocks = qMax(1, m_Edit->blockCount());
    while (blocks >= 10) {
        blocks /= 10;
        digits++;
    }
    digits++;
    digits++;
    return QSize((24 + (m_Edit->fontMetrics().horizontalAdvance('8') * digits)), 0);
}

void SourceCodeSidebarWidget::wheelEvent(QWheelEvent *e)
{
    QApplication::sendEvent(m_Edit->viewport(), e);
}
