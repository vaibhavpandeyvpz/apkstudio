#include "sourcecodeedit.h"
#include "studio.h"
#include <QApplication>
#include <QClipboard>
#include <QCompleter>
#include <QAbstractItemView>
#include <QFile>
#include <QFileInfo>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QSettings>
#include <QTimer>
#include <algorithm>

void SourceCodeEdit::setupFeatures()
{
    m_Map = new QWidget(this);
    m_Map->setObjectName("Minimap");
    m_Map->setAccessibleName(tr("Document minimap"));
    m_Map->setCursor(Qt::PointingHandCursor);
    m_Map->installEventFilter(this);
    m_Map->setVisible(QSettings().value("editor_minimap", false).toBool());
    m_Hints = QSettings().value("editor_hints", true).toBool();
    m_Guides = QSettings().value("editor_guides", true).toBool();
    m_Sidebar->setToolTip(tr("Click the left edge to bookmark a line or an arrow to fold code."));
    m_StructureTimer = new QTimer(this);
    m_StructureTimer->setSingleShot(true);
    connect(m_StructureTimer, &QTimer::timeout, this, &SourceCodeEdit::rebuildStructure);
    connect(this, &QPlainTextEdit::textChanged, this, [this] {
        if (!m_Original && !m_ApplyingFolds) {
            m_StructureTimer->start(160);
        }
    });
}

void SourceCodeEdit::share(SourceCodeEdit *original)
{
    m_Original = original;
    setReadOnly(original->isReadOnly());
    m_FilePath = original->filePath();
    setDocument(original->document());
    setSticky(m_ShowSticky);
    setAccessibleName(tr("Split view of %1").arg(QFileInfo(m_FilePath).fileName()));
    if (original->m_Completer) {
        setupSmali();
    }
    setOverview(original->m_Overview, original->m_ShowCounts);
    setTextCursor(original->textCursor());
    connect(original, &SourceCodeEdit::structureChanged, this, [this] {
        handleCursorPositionChanged();
        m_Sidebar->update();
        viewport()->update();
    });
}

bool SourceCodeEdit::reload()
{
    QFile file(m_FilePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const auto bytes = file.readAll();
    if (file.error() != QFile::NoError || bytes.size() != file.size()
            || !bytes.isValidUtf8() || bytes.contains('\0')) {
        return false;
    }
    const auto line = textCursor().blockNumber();
    m_Utf8Bom = bytes.startsWith("\xef\xbb\xbf");
    m_Crlf = bytes.contains("\r\n");
    m_Cursors.clear();
    m_Folded.clear();
    QList<int> marks;
    for (const auto &mark : std::as_const(m_Bookmarks)) {
        marks << mark.blockNumber();
    }
    m_Bookmarks.clear();
    setPlainText(QString::fromUtf8(bytes));
    for (const int n : marks) {
        if (n < blockCount()) {
            m_Bookmarks << QTextCursor(document()->findBlockByNumber(n));
        }
    }
    document()->setModified(false);
    resetChanges();
    loadNotes();
    rebuildStructure();
    gotoLine(qMin(line + 1, blockCount()));
    return true;
}

void SourceCodeEdit::rebuildStructure()
{
    m_StructureTimer->stop();
    if (m_Original) {
        return;
    }
    m_Pairs.clear();
    m_Folds.clear();
    m_Outline.clear();
    m_Methods.clear();
    markChanges();
    const auto suffix = QFileInfo(m_FilePath).suffix().toLower();
    const bool smali = suffix == "smali";
    m_Registers.clear();
    if (smali && m_Hints) m_Registers = Insight::registerHints(toPlainText().split('\n'));
    const bool xml = suffix == "xml" || suffix == "html" || suffix == "ui" || suffix == "qrc";
    const bool hashComment = smali || suffix == "py" || suffix == "sh" || suffix == "yaml" || suffix == "yml";
    static const QRegularExpression directive(R"(^\.(end\s+)?(method|annotation|subannotation|packed-switch|sparse-switch|array-data)\b)");
    static const QRegularExpression tags(R"(<(/?)([\w:.-]+)([^<>]*)(/?)>)");
    static const QRegularExpression heading(R"(^((?:#{1,6}\s+)|(?:.*\b(?:class|interface|enum|def|fun|function|struct|namespace)\s+)|(?:[\w<>:.$\[\]\s]+\s+[\w$]+\s*\([^;]*\)\s*(?:throws\s+[\w., ]+)?\s*\{)|(?:["'][^"']+["']\s*:\s*[\[{])))");
    QHash<QString, QList<int>> sections;
    QList<QPair<QChar, int>> stack;
    const QString open = "([{", close = ")]}";
    const auto fold = [this](int start, int end) {
        if (end > start) {
            m_Folds.insert(start, qMax(m_Folds.value(start), end));
        }
    };
    bool comment = false;
    for (auto block = document()->begin(); block.isValid(); block = block.next()) {
        const int row = block.blockNumber();
        const QString line = block.text();
        const auto text = line.trimmed();
        if (smali && text.startsWith('.')) {
            const auto match = directive.match(text);
            if (match.hasMatch()) {
                auto &lines = sections[match.captured(2)];
                if (match.captured(1).isEmpty()) {
                    lines.append(row);
                } else if (!lines.isEmpty()) {
                    fold(lines.takeLast(), row);
                }
            }
            if (text.startsWith(".class ") || text.startsWith(".method ") || text.startsWith(".field ")) {
                if (text.startsWith(".method ")) m_Methods.insert(row, text.simplified().section(' ', -1));
                m_Outline.insert(row, text.section('=', 0, 0).simplified().section(' ', -1));
            }
        } else if (!smali && !xml && !comment && heading.match(text).hasMatch()) {
            m_Outline.insert(row, text.left(160));
        }
        if (xml) {
            if (text.contains("<!--")) {
                comment = true;
            }
            if (comment) {
                comment = !text.contains("-->");
                continue;
            }
            auto matches = tags.globalMatch(line);
            while (matches.hasNext()) {
                const auto tag = matches.next();
                auto &lines = sections[tag.captured(2)];
                if (tag.captured(1).isEmpty()) {
                    m_Outline.insert(row, tag.captured().left(140));
                    if (!tag.captured().endsWith("/>")) {
                        lines << row;
                    }
                } else if (!lines.isEmpty()) {
                    fold(lines.takeLast(), row);
                }
            }
        }
        QChar quote;
        for (int i = 0; i < line.size(); ++i) {
            const auto ch = line.at(i);
            const auto next = i + 1 < line.size() ? line.at(i + 1) : QChar();
            if (comment) {
                if (ch == '*' && next == '/') {
                    comment = false;
                    ++i;
                }
            } else if (!quote.isNull()) {
                if (ch == '\\') {
                    ++i;
                } else if (ch == quote) {
                    quote = {};
                }
            } else if (ch == '"' || ch == '\'') {
                quote = ch;
            } else if ((hashComment && ch == '#') || (!hashComment && !xml && ch == '/' && next == '/')) {
                break;
            } else if (!hashComment && !xml && ch == '/' && next == '*') {
                comment = true;
                ++i;
            } else if (open.contains(ch) && !(smali && ch == '[')) {
                stack.append({ch, block.position() + i});
            } else if (!stack.isEmpty() && close.indexOf(ch) == open.indexOf(stack.last().first)) {
                const int start = stack.takeLast().second;
                const int end = block.position() + i;
                m_Pairs[start] = end;
                m_Pairs[end] = start;
                if (ch != ')') {
                    fold(document()->findBlock(start).blockNumber(), row);
                }
            }
        }
    }
    if (!m_Folded.isEmpty()) {
        applyFolds();
    }
    handleCursorPositionChanged();
    m_Sidebar->update();
    viewport()->update();
    emit structureChanged();
}

void SourceCodeEdit::applyFolds()
{
    m_ApplyingFolds = true;
    QSet<int> rows;
    m_Folded.removeIf([this, &rows](const QTextCursor &cursor) {
        const int row = cursor.blockNumber();
        if (!m_Folds.contains(row) || rows.contains(row)) {
            return true;
        }
        rows.insert(row);
        return false;
    });
    int through = -1;
    for (auto block = document()->begin(); block.isValid(); block = block.next()) {
        const auto row = block.blockNumber();
        const bool visible = row > through;
        if (block.isVisible() != visible) {
            block.setVisible(visible);
            block.setLineCount(visible ? 1 : 0);
        }
        if (rows.contains(row)) {
            through = qMax(through, m_Folds.value(row));
        }
    }
    document()->markContentsDirty(0, document()->characterCount());
    m_ApplyingFolds = false;
    viewport()->update();
    m_Sidebar->update();
}

void SourceCodeEdit::toggleFold(int line)
{
    auto owner = source();
    if (owner->m_StructureTimer->isActive()) {
        owner->rebuildStructure();
    }
    if (line < 0) {
        line = textCursor().blockNumber();
        auto it = owner->m_Folds.upperBound(line);
        while (it != owner->m_Folds.begin()) {
            --it;
            if (it.value() >= line) {
                line = it.key();
                break;
            }
        }
    }
    if (!owner->m_Folds.contains(line)) {
        return;
    }
    if (!owner->m_Folded.removeIf([line](const QTextCursor &c) { return c.blockNumber() == line; })) {
        auto start = QTextCursor(document()->findBlockByNumber(line));
        if (textCursor().blockNumber() > line && textCursor().blockNumber() <= owner->m_Folds.value(line)) {
            setTextCursor(start);
        }
        owner->m_Folded << start;
    }
    owner->applyFolds();
    viewport()->update();
    m_Sidebar->update();
}

QVariantList SourceCodeEdit::foldedRows() const
{
    QVariantList rows;
    for (const auto &c : m_Folded) rows.append(c.blockNumber());
    return rows;
}

void SourceCodeEdit::restoreFolds(const QVariantList &rows)
{
    m_Folded.clear();
    for (const auto &row : rows) {
        const int line = row.toInt();
        if (m_Folds.contains(line)) m_Folded.append(QTextCursor(document()->findBlockByNumber(line)));
    }
    applyFolds();
    revealCursor();
}

void SourceCodeEdit::unfoldAll()
{
    source()->m_Folded.clear();
    source()->applyFolds();
}

void SourceCodeEdit::revealCursor()
{
    auto owner = source();
    if (!owner->m_ApplyingFolds && !textCursor().block().isVisible()) {
        const int row = textCursor().blockNumber();
        owner->m_Folded.removeIf([owner, row](const QTextCursor &c) {
            return c.blockNumber() < row && owner->m_Folds.value(c.blockNumber()) >= row;
        });
        owner->applyFolds();
    }
}

void SourceCodeEdit::persistBookmarks()
{
    persistNotes();
    if (m_FilePath.isEmpty() || m_Original) {
        return;
    }
    QVariantList lines;
    for (const auto &mark : std::as_const(m_Bookmarks)) {
        lines << mark.blockNumber();
    }
    QSettings settings;
    auto all = settings.value("editor_bookmarks").toMap();
    if (lines.isEmpty()) {
        all.remove(m_FilePath);
    } else {
        all.insert(m_FilePath, lines);
    }
    settings.setValue("editor_bookmarks", all);
}

void SourceCodeEdit::toggleBookmark(int line)
{
    if (line < 0) {
        line = textCursor().blockNumber();
    }
    auto owner = source();
    if (!owner->m_Bookmarks.removeIf([line](const QTextCursor &c) { return c.blockNumber() == line; })) {
        owner->m_Bookmarks << QTextCursor(document()->findBlockByNumber(line));
    }
    owner->persistBookmarks();
    owner->m_Sidebar->update();
    m_Sidebar->update();
    m_Map->update();
    emit owner->structureChanged();
}

void SourceCodeEdit::nextBookmark(bool previous)
{
    QList<int> rows;
    for (const auto &mark : std::as_const(source()->m_Bookmarks)) {
        rows << mark.blockNumber();
    }
    if (rows.isEmpty()) {
        return;
    }
    std::sort(rows.begin(), rows.end());
    if (previous) {
        std::reverse(rows.begin(), rows.end());
    }
    const int current = textCursor().blockNumber();
    for (int row : rows) {
        if (previous ? row < current : row > current) {
            gotoLine(row + 1);
            return;
        }
    }
    gotoLine(rows.first() + 1);
}

void SourceCodeEdit::decorate(QList<QTextEdit::ExtraSelection> &selections)
{
    const auto &pairs = source()->m_Pairs;
    int position = textCursor().position();
    if (!pairs.contains(position)) {
        --position;
    }
    if (!source()->m_StructureTimer->isActive() && pairs.contains(position)) {
        for (int at : {position, pairs.value(position)}) {
            QTextEdit::ExtraSelection match;
            match.cursor = QTextCursor(document());
            match.cursor.setPosition(at);
            match.cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
            match.format.setBackground(palette().link());
            match.format.setForeground(palette().base());
            selections << match;
        }
    }
    for (const auto &cursor : std::as_const(m_Cursors)) {
        if (cursor.hasSelection()) {
            QTextEdit::ExtraSelection selection;
            selection.cursor = cursor;
            selection.format.setBackground(palette().highlight());
            selection.format.setForeground(palette().highlightedText());
            selections << selection;
        }
    }
    m_Map->update();
}

void SourceCodeEdit::drawGuides(QPainter &painter)
{
    painter.save();
    auto ink = palette().color(QPalette::Text);
    ink.setAlpha(46);
    const int step = qMax(1, qRound(tabStopDistance()));
    const int space = fontMetrics().horizontalAdvance(' ');
    const int left = qRound(contentOffset().x() + document()->documentMargin());
    const auto owner = source();
    const auto &folds = owner->m_Folds;
    int scopeStart = -1, scopeEnd = -1, scopeColumn = -1;
    const int caret = textCursor().blockNumber();
    auto scope = folds.upperBound(caret);
    while (scope != folds.cbegin()) {
        --scope;
        if (scope.value() >= caret) {
            scopeStart = scope.key();
            scopeEnd = scope.value();
            const auto header = document()->findBlockByNumber(scopeStart).text();
            scopeColumn = 0;
            for (auto ch : header) {
                if (!ch.isSpace()) break;
                scopeColumn += ch == '\t' ? step : space;
            }
            break;
        }
    }
    auto block = firstVisibleBlock();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    for (; block.isValid() && top < viewport()->height(); block = block.next()) {
        if (!block.isVisible()) {
            continue;
        }
        const int bottom = top + qRound(blockBoundingRect(block).height());
        if (m_Guides) {
            painter.setPen(ink);
            int width = 0;
            const auto line = block.text();
            for (const auto ch : line) {
                if (!ch.isSpace()) {
                    break;
                }
                width += ch == '\t' ? step - width % step : space;
            }
            for (int x = left; x < left + width && x < viewport()->width(); x += step) {
                const bool active = block.blockNumber() > scopeStart && block.blockNumber() <= scopeEnd && x == left + scopeColumn;
                painter.setPen(active ? palette().link().color() : ink);
                painter.drawLine(x, top, x, bottom);
            }
        }
        if (m_SearchHits.contains(block.blockNumber())) {
            auto color = palette().link().color();
            color.setAlpha(62);
            for (const auto &hit : m_SearchHits.value(block.blockNumber())) {
                if (hit.lineText != block.text()) continue;
                QTextCursor c(block);
                c.setPosition(block.position() + hit.matchStart);
                auto box = cursorRect(c);
                c.setPosition(c.position() + hit.matchLength);
                box.setRight(cursorRect(c).left());
                painter.fillRect(box, color);
            }
        }
        const int row = block.blockNumber();
        QStringList hints;
        const bool problem = m_Messages.contains(row);
        if (problem) hints << m_Messages.value(row);
        const auto note = noteAt(row);
        if (!note.isEmpty()) hints << tr("Note · %1").arg(note.simplified());
        if (!problem && m_Hints) {
            static const QRegularExpression id(R"(\b0[xX][\da-fA-F]{8}\b)");
            if (!owner->resources.ids.isEmpty() && block.text().contains("0x", Qt::CaseInsensitive)) {
                const auto code = m_Completer ? Smali::maskLiterals(block.text()) : block.text();
                for (auto it = id.globalMatch(code); it.hasNext();) {
                    const auto key = owner->resources.ids.value(it.next().captured().toLower());
                    if (!key.isEmpty()) hints << "R." + key.mid(1).replace('/', '.');
                }
            }
            if (!owner->m_StructureTimer->isActive() && owner->m_Registers.contains(row))
                hints << owner->m_Registers.value(row);
        }
        if (!hints.isEmpty()) {
            QTextCursor end(block);
            end.movePosition(QTextCursor::EndOfBlock);
            const int x = cursorRect(end).right() + 24;
            painter.setPen(problem ? Studio::error() : note.isEmpty() ? Studio::muted() : palette().link().color());
            painter.drawText(x, bottom - fontMetrics().descent(), fontMetrics().elidedText(
                hints.join("   ·   "), Qt::ElideRight, qMax(0, viewport()->width() - x - 4)));
        }
        if (block.next().isValid() && !block.next().isVisible()) {
            painter.setPen(palette().link().color());
            painter.drawText(cursorRect(QTextCursor(block)).left() + fontMetrics().horizontalAdvance(block.text()) + 8,
                             bottom - fontMetrics().descent(), QStringLiteral("…"));
        }
        top = bottom;
    }
    for (const auto &cursor : std::as_const(m_Cursors)) {
        painter.fillRect(cursorRect(cursor), palette().text());
    }
    painter.restore();
}

void SourceCodeEdit::setGuidesVisible(bool on)
{
    m_Guides = on;
    viewport()->update();
}

void SourceCodeEdit::setMapVisible(bool on)
{
    m_Map->setVisible(on);
    handleBlockCountChanged(blockCount());
}

void SourceCodeEdit::drawMap()
{
    QPainter painter(m_Map);
    painter.fillRect(m_Map->rect(), palette().base());
    const int h = qMax(1, m_Map->height());
    const int n = blockCount();
    const auto y = [h, n](int row) { return int(qint64(row) * h / n); };
    QColor ink = palette().color(QPalette::Text);
    ink.setAlpha(85);
    for (int i = 0; i < qMin(n, h); ++i) {
        int row = n <= h ? i : int(qint64(i) * n / h);
        const auto text = document()->findBlockByNumber(row).text().left(100);
        const auto trimmed = text.trimmed();
        if (!trimmed.isEmpty()) {
            const int x = 5 + text.indexOf(trimmed);
            painter.fillRect(x, y(row), qMax(0, qMin(66 - x, int(trimmed.size()))), qBound(1, h / n - 1, 2),
                             source()->m_Outline.contains(row) ? palette().link().color() : ink);
        }
    }
    auto tint = palette().link().color();
    tint.setAlpha(36);
    const int top = y(firstVisibleBlock().blockNumber());
    const int end = y(cursorForPosition(viewport()->rect().bottomLeft()).blockNumber() + 1);
    painter.fillRect(0, top, m_Map->width(), qMax(4, end - top), tint);
    painter.fillRect(0, y(textCursor().blockNumber()), m_Map->width(), 1, palette().link());
    for (const auto &mark : std::as_const(source()->m_Bookmarks)) {
        painter.fillRect(0, y(mark.blockNumber()), 5, 3, palette().link());
    }
    for (const auto &issue : std::as_const(m_Diagnostics)) {
        painter.fillRect(71, y(issue.location.lineNumber - 1), 5, 3, Studio::error());
    }
}

bool SourceCodeEdit::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_Map && event->type() == QEvent::MouseButtonRelease) {
        return true;
    }
    if (object == m_Map && event->type() == QEvent::Paint) {
        drawMap();
        return true;
    }
    if (object == m_Map && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseMove)) {
        const auto mouse = static_cast<QMouseEvent *>(event);
        if (mouse->buttons().testFlag(Qt::LeftButton)) {
            gotoLine(qBound(1, 1 + int(mouse->position().y() * blockCount() / qMax(1, m_Map->height())), blockCount()));
            setFocus();
            return true;
        }
    }
    return QPlainTextEdit::eventFilter(object, event);
}

void SourceCodeEdit::toggleCursor(const QTextCursor &cursor)
{
    if (m_Completer) {
        m_Completer->popup()->hide();
    }
    if (cursor.position() != textCursor().position()
            && !m_Cursors.removeIf([cursor](const QTextCursor &c) { return c.position() == cursor.position(); })) {
        m_Cursors << cursor;
    }
    handleCursorPositionChanged();
    viewport()->update();
}

void SourceCodeEdit::addCursor(int direction)
{
    auto cursor = textCursor();
    for (const auto &other : std::as_const(m_Cursors)) {
        if (direction < 0 ? other.position() < cursor.position() : other.position() > cursor.position()) {
            cursor = other;
        }
    }
    if (cursor.movePosition(direction < 0 ? QTextCursor::Up : QTextCursor::Down)) {
        m_Cursors << textCursor();
        setTextCursor(cursor);
        ensureCursorVisible();
    }
}

void SourceCodeEdit::selectNextOccurrence()
{
    auto cursor = textCursor();
    if (!cursor.hasSelection()) {
        cursor.select(QTextCursor::WordUnderCursor);
        setTextCursor(cursor);
        return;
    }
    const auto text = cursor.selectedText();
    const auto next = document()->find(text, cursor.selectionEnd(), QTextDocument::FindCaseSensitively);
    if (!next.isNull()) {
        m_Cursors << cursor;
        setTextCursor(next);
        ensureCursorVisible();
    }
}

void SourceCodeEdit::insertFromMimeData(const QMimeData *data)
{
    if (!data->hasText() || !editCursors(0, data->text())) {
        QPlainTextEdit::insertFromMimeData(data);
    }
}

bool SourceCodeEdit::editCursors(int key, const QString &text, bool select)
{
    if (m_Cursors.isEmpty() || isReadOnly()) {
        return false;
    }
    if (key == Qt::Key_Escape) {
        m_Cursors.clear();
        handleCursorPositionChanged();
        viewport()->update();
        return true;
    }
    const QHash<int, QTextCursor::MoveOperation> moves{
        {Qt::Key_Left, QTextCursor::Left}, {Qt::Key_Right, QTextCursor::Right},
        {Qt::Key_Up, QTextCursor::Up}, {Qt::Key_Down, QTextCursor::Down},
        {Qt::Key_Home, QTextCursor::StartOfBlock}, {Qt::Key_End, QTextCursor::EndOfBlock}
    };
    QString insert = text;
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        insert = "\n";
    } else if (key == Qt::Key_Tab) {
        insert = QString(4, ' ');
    } else if (key != Qt::Key_Delete && key != Qt::Key_Backspace && !moves.contains(key) && insert.isEmpty()) {
        return false;
    }
    auto cursors = m_Cursors;
    cursors.prepend(textCursor());
    if (moves.contains(key)) {
        for (auto &cursor : cursors) {
            cursor.movePosition(moves.value(key), select ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor);
        }
    } else {
        // Freeze offsets before editing. Live cursor anchors move when adjacent selections touch.
        struct Range { int start, end; bool primary; };
        QList<Range> ranges;
        for (auto cursor : std::as_const(cursors)) {
            if (!cursor.hasSelection() && (key == Qt::Key_Delete || key == Qt::Key_Backspace)) {
                cursor.movePosition(key == Qt::Key_Delete ? QTextCursor::NextCharacter : QTextCursor::PreviousCharacter,
                                    QTextCursor::KeepAnchor);
            }
            ranges.append({cursor.selectionStart(), cursor.selectionEnd(), ranges.isEmpty()});
        }
        std::sort(ranges.begin(), ranges.end(), [](const Range &a, const Range &b) {
            return a.start < b.start || (a.start == b.start && a.end < b.end);
        });
        cursors.clear();
        auto group = textCursor();
        group.beginEditBlock();
        while (!ranges.isEmpty()) {
            auto range = ranges.takeLast();
            while (!ranges.isEmpty() && (ranges.last().end > range.start || ranges.last().start == range.start)) {
                const auto previous = ranges.takeLast();
                range.start = previous.start;
                range.end = qMax(range.end, previous.end);
                range.primary |= previous.primary;
            }
            QTextCursor cursor(document());
            cursor.setPosition(range.start);
            cursor.setPosition(range.end, QTextCursor::KeepAnchor);
            if (key == Qt::Key_Delete || key == Qt::Key_Backspace) {
                cursor.removeSelectedText();
            } else {
                cursor.insertText(insert);
            }
            if (range.primary) {
                cursors.prepend(cursor);
            } else {
                cursors.append(cursor);
            }
        }
        group.endEditBlock();
    }
    setTextCursor(cursors.takeFirst());
    m_Cursors.clear();
    QSet<int> positions{textCursor().position()};
    for (const auto &cursor : std::as_const(cursors)) {
        if (!positions.contains(cursor.position())) {
            m_Cursors << cursor;
            positions.insert(cursor.position());
        }
    }
    handleCursorPositionChanged();
    viewport()->update();
    return true;
}

void SourceCodeEdit::setHintsVisible(bool on)
{
    m_Hints = on;
    if (!m_Original) rebuildStructure();
    viewport()->update();
}

QString SourceCodeEdit::noteAt(int row) const
{
    const auto owner = m_Original ? m_Original.data() : this;
    for (const auto &note : std::as_const(owner->m_Notes))
        if (note.first.blockNumber() == row) return note.second;
    return {};
}

void SourceCodeEdit::setNote(int row, const QString &text)
{
    if (m_Original) return m_Original->setNote(row, text);
    const auto block = document()->findBlockByNumber(row);
    if (!block.isValid()) return;
    m_Notes.removeIf([row](const auto &note) { return note.first.blockNumber() == row; });
    if (!text.trimmed().isEmpty()) m_Notes.append({QTextCursor(block), text.trimmed()});
    persistNotes();
    viewport()->update();
    emit structureChanged();
}

void SourceCodeEdit::persistNotes()
{
    if (m_Original || m_FilePath.isEmpty() || property("ephemeral").toBool()) return;
    QSettings settings;
    auto all = settings.value("editor_notes").toMap();
    QVariantMap lines;
    for (const auto &note : std::as_const(m_Notes)) {
        const auto symbol = m_FilePath.endsWith(".smali")
            ? Smali::declarationName(note.first.block().text(), {}) : QString();
        lines[QString::number(note.first.blockNumber())] = QVariantMap{
            {"text", note.second}, {"symbol", symbol}};
    }
    if (lines.isEmpty()) all.remove(m_FilePath);
    else all[m_FilePath] = lines;
    settings.setValue("editor_notes", all);
}

void SourceCodeEdit::loadNotes()
{
    m_Notes.clear();
    const auto lines = QSettings().value("editor_notes").toMap().value(m_FilePath).toMap();
    if (lines.isEmpty()) return;
    QHash<QString, QTextBlock> declarations;
    if (m_FilePath.endsWith(".smali")) {
        for (auto block = document()->begin(); block.isValid(); block = block.next()) {
            if (!block.text().trimmed().startsWith('.')) continue;
            const auto symbol = Smali::declarationName(block.text(), {});
            if (!symbol.isEmpty()) declarations.insert(symbol, block);
        }
    }
    for (auto it = lines.begin(); it != lines.end(); ++it) {
        const auto data = it.value().toMap();
        const auto block = declarations.value(data.value("symbol").toString(),
                                              document()->findBlockByNumber(it.key().toInt()));
        if (block.isValid()) m_Notes.append({QTextCursor(block), data.value("text").toString()});
    }
}
