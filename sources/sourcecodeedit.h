#ifndef SOURCECODEEDIT_H
#define SOURCECODEEDIT_H

#include <QPlainTextEdit>
#include <QPointer>
#include <QMap>
#include <QTextBlock>
#include "smalinavigation.h"
#include "sourceinsight.h"

class QCompleter;
class QTimer;

class SourceCodeSidebarWidget;

class SourceCodeEdit : public QPlainTextEdit
{
    Q_OBJECT
public:
    explicit SourceCodeEdit(QWidget *parent = nullptr);
    QRectF blockBoundingGeometryProxy(const QTextBlock &block);
    QRectF blockBoundingRectProxy(const QTextBlock &block);
    QPointF contentOffsetProxy();
    QString filePath();
    QTextBlock firstVisibleBlockProxy();
    void gotoLine(const int no);
    void moveCursor(const bool end);
    static bool isTextFile(const QString &path);
    bool open(const QString &path);
    bool save();
    void applyAppearance();
    void completeSmali();
    void toggleComment();
    void share(SourceCodeEdit *original);
    SourceCodeEdit *source() { return m_Original ? m_Original.data() : this; }
    void toggleFold(int line = -1);
    void unfoldAll();
    QVariantList foldedRows() const;
    void restoreFolds(const QVariantList &rows);
    void toggleBookmark(int line = -1);
    void nextBookmark(bool previous);
    void addCursor(int direction);
    void selectNextOccurrence();
    void smartSelect(bool shrink);
    void quickFix();
    void zoomEditor(int steps);
    int scrollOffset() const { return m_ScrollOffset; }
    void restoreScroll(int line, int offset);
    void updateSticky();
    void setSticky(bool on);
    void setSearchHits(const QList<SearchMatch> &hits);
    bool editCursors(int key, const QString &text = {}, bool select = false);
    int cursorCount() const { return m_Cursors.size() + 1; }
    void setMapVisible(bool on);
    void setGuidesVisible(bool on);
    const QMap<int, QString> &outline() const { return m_Outline; }
    bool reload();
    void persistBookmarks();
    Insight::Catalog resources;
    void setHintsVisible(bool on);
    QString noteAt(int row) const;
    void setNote(int row, const QString &text);
    void loadNotes();
    void persistNotes();
    void setOverview(const Smali::Overview &overview, bool showCounts);
    int lensHeight(const QTextBlock &block) const;
    QString hoverText(int line, int column) const;
signals:
    void structureChanged();
    void diagnosticsChanged();
    void referencesRequested(const QString &symbol);
public:
    QList<Smali::Diagnostic> diagnostics();
protected:
    bool eventFilter(QObject *object, QEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void insertFromMimeData(const QMimeData *data) override;
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event);
    void resizeEvent(QResizeEvent *event);
    void wheelEvent(QWheelEvent *event);
private:
    friend class SourceCodeSidebarWidget;
    QPointer<SourceCodeEdit> m_Original;
    QTimer *m_StructureTimer = nullptr;
    QWidget *m_Map = nullptr;
    class QToolButton *m_Sticky = nullptr;
    int m_StickyRow = -1;
    bool m_ShowSticky = true;
    QMap<int, QList<SearchMatch>> m_SearchHits;
    QList<QTextCursor> m_SelectionHistory;
    bool m_Hints = true;
    QMap<int, QString> m_Registers;
    QList<QPair<QTextCursor, QString>> m_Notes;
    QMap<int, QString> m_Messages;
    QMap<int, QString> m_Methods;
    QSet<int> m_ChangedRows;
    QStringList m_SavedLines;
    void markChanges();
    void resetChanges();
    int m_WheelPixels = 0;
    int m_ScrollOffset = 0;
    void scrollToPixel(int pixel);
    class QVariantAnimation *m_Scroll = nullptr;
    bool m_Reduced = false;
    bool m_Guides = true;
    bool m_ApplyingFolds = false;
    QMap<int, int> m_Folds;
    QMap<int, QString> m_Outline;
    QHash<int, int> m_Pairs;
    QList<QTextCursor> m_Folded, m_Bookmarks, m_Cursors;
    void setupFeatures();
    void rebuildStructure();
    void applyFolds();
    void revealCursor();
    void decorate(QList<QTextEdit::ExtraSelection> &selections);
    void drawGuides(QPainter &painter);
    void drawMap();
    void toggleCursor(const QTextCursor &cursor);
    bool pairCharacter(QKeyEvent *event);
    Smali::Overview m_Overview;
    bool m_ShowCounts = false;
    struct Lens { QRect rect; QString symbol; };
    QList<Lens> m_Lenses;
    void setupSmali();
    void analyzeSmali();
    QStringList m_LocalCompletions;
    QCompleter *m_Completer = nullptr;
    QTimer *m_AnalysisTimer = nullptr;
    QList<Smali::Diagnostic> m_Diagnostics;
    QList<QTextEdit::ExtraSelection> m_Underlines;
    class ThemedSyntaxHighlighter *m_Highlighter = nullptr;
    QString m_FilePath;
    bool m_Crlf = false;
    bool m_Utf8Bom = false;
    SourceCodeSidebarWidget *m_Sidebar;
    bool indentText(const bool forward);
    void moveSelection(const bool up);
    void transformText(const bool upper);
private slots:
    void handleBlockCountChanged(const int count);
    void handleCursorPositionChanged();
    void handleUpdateRequest(const QRect &rect, const int column);
    void handleTextChanged();
};

class SourceCodeSidebarWidget : public QWidget
{
    Q_OBJECT
public:
    explicit SourceCodeSidebarWidget(SourceCodeEdit *edit);
    QSize sizeHint() const;
protected:
    void mousePressEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event);
    void wheelEvent(QWheelEvent *event);
private:
    SourceCodeEdit *m_Edit;
};

#endif // SOURCECODEEDIT_H
