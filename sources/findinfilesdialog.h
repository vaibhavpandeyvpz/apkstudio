#pragma once
#include <QFutureWatcher>
#include <QTimer>
#include <QPointer>
#include <QWidget>
#include "searchmatch.h"

class MainWindow;
class SearchResults;
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeView;
class QTextEdit;

struct FileMatches {
    QString path;
    QByteArray snapshot;
    QList<SearchMatch> hits;
    // A final result with no path reports limits reached during the search.
    int oversized = 0;
    bool truncated = false;
};

class FindInFilesDialog : public QWidget
{
    Q_OBJECT
public:
    explicit FindInFilesDialog(MainWindow *parent);
    ~FindInFilesDialog() override;
    void showReplacement();
    void setSearchRoot(const QString &rootPath);
    void focusQuery();
    void findLiteral(const QString &text);
    void cancelSearch();
private slots:
    void handleSearch();
private:
    MainWindow *m_MainWindow;
    QLineEdit *m_EditSearch;
    QLineEdit *m_Replacement;
    QCheckBox *m_ReplaceMode;
    QPushButton *m_Apply;
    QCheckBox *m_CheckCase;
    QCheckBox *m_CheckWhole;
    QCheckBox *m_CheckRegexp;
    QLabel *m_LabelStatus;
    QTreeView *m_ResultsList;
    QTextEdit *m_PreviewText;
    SearchResults *m_Model;
    QTimer m_Delay;
    QPointer<class SourceCodeEdit> m_Highlighted;
    QFutureWatcher<FileMatches> m_Job;
    QHash<QString, QByteArray> m_Snapshots;
    QString m_SearchRoot;
    void reset();
    void preview();
    void applyReplacements();
    QString readText(const QString &path, bool *bom = nullptr) const;
};
