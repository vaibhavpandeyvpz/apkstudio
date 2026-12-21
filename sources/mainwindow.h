#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QDockWidget>
#include <QFutureWatcher>
#include <QTimer>
#include <QFileSystemWatcher>
#include <QSplitter>
class SourceCodeEdit;
class Terminal;
#include <QListWidget>
#include <QToolButton>
#include <QLabel>
#include <QListView>
#include <QMainWindow>
#include <QMap>
#include <QStackedWidget>
#include <QLineEdit>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QTextEdit>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>
#include "findreplacedialog.h"
#include "processutils.h"
#include "smalinavigation.h"

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    enum TreeItemType {
        Project = 0,
        Folder,
        File
    };
    explicit MainWindow(const QMap<QString, QString> &versions, QWidget *parent = nullptr);
    ~MainWindow();
    void openApkFile(const QString &apkPath);
    void openFile(const QString &file);
    bool openMatch(const SearchMatch &match);
    QWidget* findTabWidget(const QString& path);
protected:
    void closeEvent(QCloseEvent *event);
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
private:
    friend class FindInFilesDialog;
    QDockWidget *m_DockOutline;
    QDockWidget *m_DockProblems;
    QDockWidget *m_DockTerminal;
    Terminal *m_Terminal;
    QListWidget *m_Outline;
    QTreeWidget *m_Problems;
    QLineEdit *m_OutlineFilter;
    QTimer m_ProblemDelay;
    QFutureWatcher<QList<Smali::Diagnostic>> m_ProblemJob;
    QSplitter *m_Splitter;
    SourceCodeEdit *m_Split = nullptr;
    bool m_SplitActive = false;
    QList<QAction *> m_TextActions;
    QAction *m_ClearSplit;
    SourceCodeEdit *activeEditor() const;
    void splitEditor(Qt::Orientation orientation);
    void closeSplit();
    void createPanels();
    void setupEditorActions(QMenu *edit, QMenu *navigate, QMenu *view);
    void refreshOutline();
    void refreshProblems();
    void scheduleProblems();
    void projectFileActions(QMenu &menu, const QString &path, int type);
    void changeFile(const QString &path, bool rename, bool remove);
    void refreshProjectFiles(const QString &path);
    QFileSystemWatcher m_FileWatcher;
    QTimer m_DiskDelay;
    QHash<QString, QByteArray> m_DiskState;
    QHash<QString, QByteArray> m_IgnoredState;
    void watchFile(const QString &path);
    void checkDisk();
    void reloadCurrent();
    bool canOverwrite(const QString &path);
    QAction *m_ActionApk;
    QAction *m_ActionFolder;
    QAction *m_ActionFile;
    QAction *m_ActionQuickOpen;
    QAction *m_ActionCommands;
    QAction *m_ActionSettings;
    QAction *m_ActionReveal;
    QAction *m_ActionBuild;
    QAction *m_ActionClose;
    QAction *m_ActionCloseAll;
    QAction *m_ActionCopy;
    QAction *m_ActionCut;
    QAction *m_ActionFind;
    QAction *m_ActionFindInFiles;
    QAction *m_ActionGoto;
    QList<QAction *> m_SmaliActions;
    QAction *m_ActionBack;
    QList<QTextCursor> m_JumpHistory;
    QAction *m_ActionInstall;
    QAction *m_ActionPaste;
    QAction *m_ActionRedo;
    QAction *m_ActionReplace;
    QAction *m_ActionSave;
    QAction *m_ActionSaveAll;
    QAction *m_ActionSign;
    QAction *m_ActionUndo;
    QListWidget *m_Recent;
    QWidget *m_RecentPanel;
    QStackedWidget *m_CentralStack;
    QDockWidget *m_DockProject;
    QDockWidget *m_DockFiles;
    QDockWidget *m_DockConsole;
    QTextEdit *m_EditConsole;
    QList<QMetaObject::Connection> m_EditorConnections;
    FindReplaceDialog *m_FindReplaceDialog;
    class FindInFilesDialog *m_FindInFilesDialog;
    QLineEdit *m_SearchFiles;
    QLineEdit *m_SearchProjects;
    QListView *m_ListOpenFiles;
    QToolBar *m_MainToolBar;
    QStandardItemModel *m_ModelOpenFiles;
    QSortFilterProxyModel *m_FilesProxyModel;
    QAction *m_ActionDeploy;
    QAction *m_ActionLauncher;
    void showLauncher();
    QString manifestText(const QString &folder);
    void buildProject(bool deploy);
    void refreshBuildOutput(const QString &folder, const QString &output);
    void refreshSignedFile(const QString &apk);
    QTreeWidget *m_ProjectsTree;
    QLabel *m_Breadcrumb;
    QToolButton *m_StatusCursor;
    QLabel *m_StatusType;
    QLabel *m_StatusMessage;
    QTabWidget *m_TabEditors;
    QMap<QString, QString> m_UpdatedVersions;
    int m_VersionCheck = 0;
    class ToolUpdates *m_ToolUpdates;
    QWidget *buildCentralWidget();
    QDockWidget *buildConsoleDock();
    QDockWidget *buildFilesDock();
    void buildToolBars(QMenu *view);
    QWidget *buildWelcome();
    void refreshRecent();
    void revealFile();
    void updateFileLocation(const QString &path);
    void quickOpen(bool commands);
    void appendConsole(const QString &text, QPalette::ColorRole role = QPalette::Text);
    QMenuBar *buildMenuBar();
    QDockWidget *buildProjectsDock();
    QStatusBar *buildStatusBar(const QMap<QString, QString> &versions);
    int findTabIndex(const QString& path);
    QString selectedApk() const;
    void showSettings(int page);
    static bool tabModified(QWidget *widget);
    bool confirmClose(int index);
    void removeTab(int index);
    void updateSaveAll();
    QString activeProjectFolder() const;
    void navigateSmali(Smali::Lookup lookup, const QString &target = {});
    void updateSmaliOverview();
    void invalidateOverview(bool edited = false);
    bool m_OverviewDirty = false;
    QHash<QString, QString> smaliBuffers() const;
    Smali::Overview m_Overview;
    QFutureWatcher<Smali::Overview> m_OverviewJob;
    QTimer m_OverviewDelay;
    QString m_OverviewRoot;
    QAction *m_ActionCounts;
    void goBack();
    QString projectForFile(const QString &path) const;
    void updateBuildActions();
    int apktoolMajor() const;
    void refreshToolVersions();
private slots:
    void handleActionAbout();
    void handleActionApk();
    void handleActionBuild();
    void handleActionClose();
    void handleActionCloseAll();
    void handleActionContribute();
    void handleActionCopy();
    void handleActionCut();
    void handleActionDocumentation();
    void handleActionFile();
    void handleActionFind();
    void handleActionFindInFiles();
    void handleActionFolder();
    void handleActionGoto();
    void handleActionInstall();
    void handleActionInstallFramework();
    void handleActionPaste();
    void handleActionQuit();
    void handleActionRedo();
    void handleActionReplace();
    void handleActionReportIssues();
    void handleActionSave();
    void handleActionSaveAll();
    void handleActionSayThanks();
    void handleActionSettings();
    void handleActionSign();
    void handleActionUndo();
    void handleClipboardDataChanged();
    void handleCommandFinished(const ProcessResult &result);
    void handleCommandStarting(const QString &exe, const QStringList &args);
    void handleCursorPositionChanged();
    void handleFilesSelectionChanged(const QItemSelection &selected, const QItemSelection &deselected);
    void handleTabChanged(const int index);
    void handleTabCloseRequested(const int index);
    void handleFilesSearchChanged(const QString &text);
    void handleProjectsSearchChanged(const QString &text);
    void handleTreeContextMenu(const QPoint &point);
    void handleTreeActivated(const QModelIndex &index);
    void handleTreeSelectionChanged(const QItemSelection &selected, const QItemSelection &deselected);
    void openFindReplaceDialog(QPlainTextEdit *edit, const bool replace);
    void openProject(const QString &path, const bool last = false);
    void reloadChildren(QTreeWidgetItem *item);
    void filterProjectTreeItems(QTreeWidgetItem *item, const QString &filter);
    void updateWindowTitle();
#ifdef Q_OS_LINUX
    void checkAndInstallDesktopFile();
#endif
private:
    bool saveTab(int index);
};

Q_DECLARE_METATYPE(MainWindow::TreeItemType);

#endif // MAINWINDOW_H
