#ifndef FINDINFILESDIALOG_H
#define FINDINFILESDIALOG_H

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QProgressBar>
#include <QSplitter>
#include <QTextEdit>
#include <QTreeWidget>
#include "searchmatch.h"

class MainWindow;

class FindInFilesDialog : public QDialog
{
    Q_OBJECT
public:
    explicit FindInFilesDialog(MainWindow *parent = nullptr);
    void showReplacement();
    void setSearchRoot(const QString &rootPath);
private:
    MainWindow *m_MainWindow;
    QLineEdit *m_EditSearch;
    QLineEdit *m_Replacement;
    QPushButton *m_Apply;
    QCheckBox *m_ReplaceMode;
    QHash<QString, QByteArray> m_Snapshots;
    void applyReplacements();
    QString readText(const QString &path, bool *bom = nullptr) const;
    QCheckBox *m_CheckCase;
    QCheckBox *m_CheckWhole;
    QCheckBox *m_CheckRegexp;
    QListWidget *m_ResultsList;
    QTextEdit *m_PreviewText;
    QLabel *m_LabelStatus;
    QProgressBar *m_ProgressBar;
    QSplitter *m_Splitter;
    QString m_SearchRoot;
    QList<SearchMatch> m_Matches;
    
    void buildUI();
    void performSearch();
    void updateResults();
    void onResultClicked(QListWidgetItem *item);
    void scanDirectory(const QString &dirPath, const QRegularExpression &pattern);
private slots:
    void handleSearch();
    void handleResultSelectionChanged();
};

#endif // FINDINFILESDIALOG_H

