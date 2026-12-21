#ifndef SOURCECODEEDIT_H
#define SOURCECODEEDIT_H

#include <QPlainTextEdit>
#include "smalinavigation.h"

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
    QList<Smali::Diagnostic> diagnostics();
protected:
    void keyPressEvent(QKeyEvent *event);
    void paintEvent(QPaintEvent *event);
    void resizeEvent(QResizeEvent *event);
    void wheelEvent(QWheelEvent *event);
private:
    void setupSmali();
    void analyzeSmali();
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
