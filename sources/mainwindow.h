#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QDockWidget>
#include <QFutureWatcher>
#include <QTimer>
#include <QElapsedTimer>
#include <QPointer>
#include <QSet>
#include <QFileSystemWatcher>
#include <QSplitter>
enum class BuildMode;
class SourceCodeEdit;
class QPushButton;
class Terminal;
class DeviceManager;
namespace Packages { struct Part; }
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
#include "tooltask.h"
#include "smalinavigation.h"
#include "sourceinsight.h"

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
    void closeEvent(QCloseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
private:
    friend class FileOpenHandler;
    friend class FindInFilesDialog;
    friend class StudioMcp;
    class StudioMcp *m_Mcp = nullptr;
    QDockWidget *m_DockSearch;
    QDockWidget *m_DockOutline;
    QPointer<QWidget> m_PreviewTab;
    QStringList m_ClosedTabs, m_RecentTabs;
    QSet<QString> m_Pinned;
    QList<QTextCursor> m_Forward;
    QAction *m_ActionForward;
    QAction *m_ActionProperties = nullptr;
    void applicationProperties();
    QWidget *m_InlineArea;
    QByteArray m_FocusState;
    bool m_Navigating = false;
    void travel(bool forward);
    void remember(const QTextCursor &cursor);
    void previewFile(const QString &path);
    void previewMatch(const SearchMatch &match);
    void updateTab(QWidget *widget);
    void keepTab(QWidget *widget);
    void setupTabs();
    void restoreSession();
    void saveSession();
    void toggleFocusMode();
    QPointer<SourceCodeEdit> m_LastEditor;
    QTreeWidgetItem *treeItem(const QString &path);
    void indexProjects();
    struct ProjectIndex { QStringList files, folders; QHash<QString, Insight::Catalog> resources; };
    QFutureWatcher<ProjectIndex> m_FileIndexJob;
    ProjectIndex m_Index;
    QToolButton *m_Breadcrumb;
    QHBoxLayout *m_PathSegments;
    void revealFolder(const QString &path);
    bool eventFilter(QObject *object, QEvent *event) override;
    QPoint m_TabPress;
    QPointer<QWidget> m_DragTab;

    QDockWidget *m_DockProblems;
    QDockWidget *m_DockTerminal;
    QDockWidget *m_DockDevices;
    DeviceManager *m_Devices;
    QDockWidget *m_DockLog;
    class DeviceConsole *m_Log;
    QAction *m_ActionRun;
    void showLogs(const QString &serial, const QString &package = {});
    void resourcesWindow();
    void setupCustomization();
    void customize();
    void quickSwitch();
    QByteArray m_DefaultLayout;
    QMap<QString,QAction *> m_Commands;
    QMap<QString,QAction *> m_ToolItems;
    QMap<QString,QWidget *> m_StatusItems;
    void applyCustomization();
    Terminal *m_Terminal;
    QListWidget *m_Outline;
    QTreeWidget *m_Problems;
    QLineEdit *m_ProblemFilter;
    QLabel *m_ProblemStatus;
    QLineEdit *m_OutlineFilter;
    QTimer m_ProblemDelay;
    struct CachedProblems {
        QByteArray hash;
        qint64 bytes = -1;
        qint64 modified = -1;
        QList<Smali::Diagnostic> diagnostics;
    };
    struct ProblemScan {
        QHash<QString, CachedProblems> byFile;
        QList<Smali::Diagnostic> issues;
    };
    QHash<QString, CachedProblems> m_ProblemCache;
    QFutureWatcher<ProblemScan> m_ProblemJob;
    QLabel *m_ProblemBadge = nullptr;
    QLabel *m_TaskBadge = nullptr;
    QToolButton *m_RowAction = nullptr;
    void setupPolish();
    void applyPreferences();
    QSplitter *m_Splitter;
    SourceCodeEdit *m_Split = nullptr;
    bool m_SplitActive = false;
    QList<QAction *> m_TextActions;
    QAction *m_ClearSplit;
    SourceCodeEdit *activeEditor() const;
    void splitEditor(Qt::Orientation orientation);
    void closeSplit();
    void createPanels();
    QList<QAction *> m_ResourceActions;
    QAction *m_SwitchSource = nullptr, *m_LineNote = nullptr;
    void setupInsights(QMenu *edit, QMenu *navigate);
    void bindEditor(SourceCodeEdit *editor);
    void switchSource();
    void renameMember();
    enum class Location { Definition, References, Related, Structure };
    void showLocations(Location kind);
    void setupEditorActions(QMenu *edit, QMenu *navigate, QMenu *view);
    void refreshOutline();
    void peekDefinition(SourceCodeEdit *edit);
    QPointer<QWidget> m_Peek;
    void refreshProblems();
    void scheduleProblems();
    void projectFileActions(QMenu &menu, const QString &path, int type);
    void changeFile(const QString &path, bool rename, bool remove);
    void refreshProjectFiles(const QString &path);
    QFileSystemWatcher m_FileWatcher;
    QTimer m_DiskDelay;
    QSet<QString> m_PendingPaths;
    bool m_CheckAll = false;
    QHash<QString, QByteArray> m_DiskState;
    QHash<QString, QByteArray> m_IgnoredState;
    void watchFile(const QString &path);
    void checkDisk();
    void reloadCurrent();
    bool canOverwrite(const QString &path, QString *error);
    QAction *m_ActionApk;
    QAction *m_ActionInspect;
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
    QAction *m_ActionFindInFiles = nullptr;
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
    QFrame *m_DropHint;
    QLabel *m_DropLabel;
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
    QFutureWatcher<QList<SearchMatch>> m_LauncherSearch;
    QMetaObject::Connection m_LauncherReady;
    QMetaObject::Connection m_NavigationReady;
    bool waitForOverview(SourceCodeEdit *editor, std::function<void()> ready);
    QString manifestText(const QString &folder);
    void buildProject(BuildMode mode);
    void setupBuildTools(QToolBar *top);
    void setupTasks();
    void attachNotifications();
    void signApk(QString path);
    void inspectPackages(const QStringList &paths, std::shared_ptr<class QTemporaryDir> temporary = {});
    void populateInspector(QWidget *host, const QList<Packages::Part> &parts, bool copyFirst);
    QHash<QWidget *, std::function<QVariantMap()>> m_InspectorStates;
    QVariantMap m_SavedInspections;
    bool reopenInspector(const QString &id);
    void openSmaliSource(QString type, const QString &method, int line = 0);
    void installedApps(const QString &serial);
    void openDex(const QString &path);
    void installApk(const QString &path);
    void installOnDevice(const QString &path, const QString &device);
    void startTask(const QString &title, const QString &folder, ToolTask::Job job,
                   std::function<QString(ToolTask::Result)> finish);
    QThread *m_Task = nullptr;
    QString m_TaskFolder;
    QString m_TaskTitle, m_TaskStage;
    QElapsedTimer m_TaskClock;
    QTimer m_TaskTick;
    QWidget *m_TaskStatus = nullptr;
    QToolButton *m_TaskLink = nullptr;
    QToolButton *m_TaskCancel = nullptr;
    QLabel *m_TaskTime = nullptr;
    QLabel *m_TaskResult = nullptr;
    void updateTaskStatus();
    void taskOutput(QThread *worker, const QStringList &lines);
    QMenu *m_BuildOptions = nullptr;
    QToolButton *m_OpenButton = nullptr;
    QToolButton *m_QuickButton = nullptr;
    QToolButton *m_ProjectTarget = nullptr;
    QToolButton *m_DeviceTarget = nullptr;
    QMenu *m_Notifications = nullptr;
    QWidget *m_TaskBar = nullptr;
    QLabel *m_TaskLabel = nullptr;
    class QProgressBar *m_TaskProgress = nullptr;
    class QPushButton *m_Stop = nullptr;
    QWidget *m_OutputActions = nullptr;
    QPushButton *m_OutputSign = nullptr;
    QPushButton *m_OutputInstall = nullptr;
    QString m_OutputPath;
    QTreeWidget *m_BuildErrors;
    void collectErrors(const QStringList &lines);
    void notifyUser(const QString &message, const QString &path = {});
    void refreshBuildOutput(const QString &folder, const QString &output);
    void refreshSignedFile(const QString &apk);
    QTreeWidget *m_ProjectsTree;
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
    void quickOpen(bool commands, const QString &initial = {});
    void appendConsole(const QString &text, QPalette::ColorRole role = QPalette::Text);
    QMenuBar *buildMenuBar();
    QDockWidget *buildProjectsDock();
    QStatusBar *buildStatusBar(const QMap<QString, QString> &versions);
    int findTabIndex(const QString& path);
    QString tabId(int index) const;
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
signals:
    void startupFinished();
private:
    bool saveTab(int index, QString *error = nullptr);
};

Q_DECLARE_METATYPE(MainWindow::TreeItemType);

#endif // MAINWINDOW_H
