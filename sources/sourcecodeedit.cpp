#include <QApplication>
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

#define TAB_STOP_WIDTH 4

SourceCodeEdit::SourceCodeEdit(QWidget *parent)
    : QPlainTextEdit(parent)
{
    m_Sidebar = new SourceCodeSidebarWidget(this);
    QSettings settings;
    QFont font;
#ifdef Q_OS_WIN
    font.setFamily(settings.value("editor_font", "Courier New").toString());
#elif defined(Q_OS_MACOS)
    font.setFamily(settings.value("editor_font", "Monaco").toString());
#else
    font.setFamily(settings.value("editor_font", "Ubuntu Mono").toString());
#endif
    font.setFixedPitch(true);
    font.setPointSize(settings.value("editor_font_size", 10).toInt());
    font.setStyleHint(QFont::Monospace);
    const bool whitespaces = settings.value("editor_whitespaces", false).toBool();
    if (whitespaces) {
        QTextOption options;
        options.setFlags(QTextOption::ShowTabsAndSpaces);
        document()->setDefaultTextOption(options);
    }
    setCursorWidth(2);
    setFrameStyle(QFrame::NoFrame);
    setFont(font);
    setTabChangesFocus(false);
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
    setViewportMargins(m_Sidebar->sizeHint().width(), 0, 0, 0);
}

void SourceCodeEdit::handleCursorPositionChanged()
{
    QList<QTextEdit::ExtraSelection> selections;
    if (!isReadOnly()) {
        QTextEdit::ExtraSelection selection;
        static QColor highlight = palette().color(QPalette::Text);
        highlight.setAlpha(25);
        selection.format.setBackground(highlight);
        selection.format.setProperty(QTextCharFormat::FullWidthSelection, true);
        selection.cursor = textCursor();
        selection.cursor.clearSelection();
        selections.append(selection);
    }
    selections.append(m_Underlines);
    setExtraSelections(selections);
}

void SourceCodeEdit::handleUpdateRequest(const QRect &rect, const int column)
{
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

void SourceCodeEdit::keyPressEvent(QKeyEvent *event)
{
    if (isReadOnly()) {
        QPlainTextEdit::keyPressEvent(event);
        return;
    }
    const auto modifiers = event->modifiers();
    const int key = event->key();
    if (m_Completer) {
        if (m_Completer->popup()->isVisible() && (key == Qt::Key_Enter || key == Qt::Key_Return
                || key == Qt::Key_Tab || key == Qt::Key_Backtab || key == Qt::Key_Escape)) {
            event->ignore();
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
    return extensions.contains(QFileInfo(path).suffix().toLower());
}

bool SourceCodeEdit::open(const QString &path)
{
    QFile file(path);
    if (!file.open(QFile::ReadOnly)) {
        return false;
    }
    const QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        return false;
    }
    m_Crlf = bytes.contains("\r\n");
    m_Utf8Bom = bytes.startsWith("\xef\xbb\xbf");
    setPlainText(QString::fromUtf8(bytes));
    const bool dark = QSettings().value("dark_theme", false).toBool();
    new ThemedSyntaxHighlighter(
        ThemedSyntaxHighlighter::theme(dark ? "dark" : "light"),
        ThemedSyntaxHighlighter::definitions(QFileInfo(path).suffix().toLower()),
        document());
    m_FilePath = path;
    if (path.endsWith(".smali", Qt::CaseInsensitive)) {
        setupSmali();
    }
    return true;
}

void SourceCodeEdit::paintEvent(QPaintEvent *event)
{
    QPainter line(viewport());
    const int offset = static_cast<int>((fontMetrics().horizontalAdvance('8') * 80)
                                        + contentOffset().x()
                                        + document()->documentMargin());
    QPen pen = line.pen();
    static QColor eol = palette().color(QPalette::Text);
    eol.setAlpha(50);
    pen.setColor(eol);
    pen.setStyle(Qt::DotLine);
    line.setPen(pen);
    line.drawLine(offset, 0, offset, viewport()->height());
    QPlainTextEdit::paintEvent(event);
}

void SourceCodeEdit::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    QRect rect = contentsRect();
    m_Sidebar->setGeometry(QRect(rect.left(), rect.top(), m_Sidebar->sizeHint().width(), rect.height()));
}

void SourceCodeEdit::setupSmali()
{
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
    const auto result = Smali::analyze(m_FilePath, toPlainText());
    auto model = static_cast<QStringListModel *>(m_Completer->model());
    if (model->stringList() != result.completions) {
        model->setStringList(result.completions);
    }
    m_Diagnostics = result.diagnostics;
    m_Underlines.clear();
    for (const auto &problem : m_Diagnostics) {
        const auto &match = problem.location;
        const auto block = document()->findBlockByNumber(match.lineNumber - 1);
        QTextEdit::ExtraSelection mark;
        mark.cursor = QTextCursor(block);
        mark.cursor.setPosition(block.position() + match.matchStart);
        mark.cursor.setPosition(mark.cursor.position() + match.matchLength, QTextCursor::KeepAnchor);
        mark.format.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);
        mark.format.setUnderlineColor(QColor(Qt::red));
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

void SourceCodeEdit::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const int delta = event->angleDelta().y();
#else
        const int delta = event->delta();
#endif
        if (delta > 0) {
            zoomIn();
        } else if (delta < 0) {
            zoomOut();
        }
    } else {
        QPlainTextEdit::wheelEvent(event);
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
    while (block.isValid() && (top <= full.bottom())) {
        if (block.isVisible() && (bottom >= full.top())) {
            QRect box(0, top, width(), m_Edit->fontMetrics().height());
            QFont font = painter.font();
            font.setFamily(m_Edit->font().family());
            font.setPointSize(m_Edit->font().pointSize());
            if (m_Edit->textCursor().blockNumber() == i) {
                painter.fillRect(box, palette().color(QPalette::Highlight));
                painter.setPen(palette().color(QPalette::HighlightedText));
                font.setWeight(QFont::Bold);
            } else {
                font.setWeight(QFont::Normal);
                painter.setPen(palette().color(QPalette::Text));
            }
            painter.setFont(font);
            painter.drawText(box.left(), box.top(), box.width(), box.height(), Qt::AlignRight, QString::number(i + 1).append(' '));
            painter.setPen(palette().color(QPalette::Highlight));
            painter.drawLine(full.topRight(), full.bottomRight());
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
    return QSize((3 + (m_Edit->fontMetrics().horizontalAdvance('8') * digits)), 0);
}

void SourceCodeSidebarWidget::wheelEvent(QWheelEvent *e)
{
    QApplication::sendEvent(m_Edit->viewport(), e);
}
