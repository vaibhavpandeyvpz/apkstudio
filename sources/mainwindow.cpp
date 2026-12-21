#include <algorithm>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDebug>
#include <QDesktopServices>
#include <QEvent>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHeaderView>
#include <QInputDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QProcess>
#include <QProgressDialog>
#include <QProcessEnvironment>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QTextStream>
#include <QTextBlock>
#include <QTextDocumentFragment>
#include <QThread>
#include <QTimer>
#include <QTreeWidgetItem>
#include <QUrl>
#include "adbinstallworker.h"
#include "apkdecompiledialog.h"
#include "apkdecompileworker.h"
#include "apkrecompileworker.h"
#include "apksignworker.h"
#include "builddialog.h"
#include "desktopdatabaseupdateworker.h"
#include "deviceselectiondialog.h"
#include "findinfilesdialog.h"
#include "findreplacedialog.h"
#include "frameworkdialog.h"
#include "hexedit.h"
#include "imageviewerwidget.h"
#include "tooldownloaddialog.h"
#include "tooldownloadworker.h"
#include "toolupdates.h"
#include "versionresolveworker.h"
#include "mainwindow.h"
#include "manifest.h"
#include "settingsdialog.h"
#include "signingconfigdialog.h"
#include "sourcecodeedit.h"
#include "smalinavigationdialog.h"

#include "studio.h"

#define URL_CONTRIBUTE "https://github.com/vaibhavpandeyvpz/apkstudio"
#define URL_DOCUMENTATION "https://vaibhavpandey.com/apkstudio/"
#define URL_ISSUES URL_CONTRIBUTE "/issues"
#define URL_THANKS "https://forum.xda-developers.com/showthread.php?t=2493107"

#define WINDOW_WIDTH 1200
#define WINDOW_HEIGHT 800

MainWindow::MainWindow(const QMap<QString, QString> &versions, QWidget *parent)
    : QMainWindow(parent), m_FindReplaceDialog(nullptr), m_FindInFilesDialog(nullptr), m_UpdatedVersions(versions)
{
    addDockWidget(Qt::LeftDockWidgetArea, m_DockProject = buildProjectsDock());
    addDockWidget(Qt::LeftDockWidgetArea, m_DockFiles = buildFilesDock());
    addDockWidget(Qt::BottomDockWidgetArea, m_DockConsole = buildConsoleDock());
    createPanels();
    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    m_MainToolBar = new QToolBar(tr("Main toolbar"), this);
    m_MainToolBar->setObjectName("MainToolbar");
    setMenuBar(buildMenuBar());
    setCentralWidget(buildCentralWidget());
    setAcceptDrops(true);
    m_OverviewDelay.setSingleShot(true);
    connect(&m_OverviewDelay, &QTimer::timeout, this, &MainWindow::updateSmaliOverview);
    connect(&m_OverviewJob, &QFutureWatcherBase::finished, this, [this] {
        if (!m_OverviewJob.isCanceled() && !m_OverviewRoot.isEmpty()) {
            // Hidden editors will pick up the latest snapshot when activated.
            // Release old project data before replacing the active snapshot.
            for (int i = 0; i < m_TabEditors->count(); ++i) {
                auto edit = qobject_cast<SourceCodeEdit *>(m_TabEditors->widget(i));
                if (edit && (!m_Split || edit != m_Split->source()) && i != m_TabEditors->currentIndex() && edit->filePath().endsWith(".smali", Qt::CaseInsensitive)) {
                    edit->setOverview({}, false);
                }
            }
            m_Overview = m_OverviewJob.result();
            m_OverviewDirty = false;
            m_OverviewRoot.clear();
            updateSmaliOverview();
        }
    });
    m_ToolUpdates = new ToolUpdates(this);
    connect(m_ToolUpdates, &ToolUpdates::installed, this, &MainWindow::refreshToolVersions);
    auto updateTimer = new QTimer(this);
    const auto check = [this] { m_ToolUpdates->check(m_UpdatedVersions, false); };
    connect(updateTimer, &QTimer::timeout, this, check);
    updateTimer->start(60 * 60 * 1000);
    QTimer::singleShot(3000, this, check);
    setMinimumSize(780, 540);
    setStatusBar(buildStatusBar(versions));
    updateWindowTitle();
    
#ifdef Q_OS_LINUX
    // Set window icon explicitly for Linux window managers
    // This ensures the icon appears in the sidebar/dock when the window is running
    setWindowIcon(QIcon(":/images/icon.png"));
#endif
    
    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, &MainWindow::handleClipboardDataChanged);
    QSettings settings;
    if (settings.value("app_maximized").toBool()) {
        showMaximized();
    } else {
        resize(settings.value("app_size", QSize(WINDOW_WIDTH, WINDOW_HEIGHT)).toSize());
    }
    const QVariant state = settings.value("dock_state");
    if (!state.isValid() || !restoreState(state.toByteArray(), 1)) {
        resizeDocks({m_DockProject}, {280}, Qt::Horizontal);
        m_DockFiles->hide();
        m_DockConsole->hide();
        m_DockProject->hide();
    }

    // Ensure main window gets focus instead of search boxes
    setFocus();
    
#ifdef Q_OS_LINUX
    // Check and install desktop file on Linux (after window is shown)
    QTimer::singleShot(500, this, &MainWindow::checkAndInstallDesktopFile);
#endif
    
    QTimer::singleShot(500, this, [this, versions] {
        QSettings settings;
        const QStringList files = settings.value("open_files").toStringList();
        const QString project = settings.value("open_project").toString();
        if (!project.isEmpty() && QDir(project).exists() && std::any_of(files.cbegin(), files.cend(),
                [&](const QString &file) { return file.startsWith(project + '/') && QFile::exists(file); })) {
            openProject(project, true);
        }
        foreach (const QString &file, files) {
            if (QFile::exists(file)) {
                openFile(file);
            }
        }
        const int active = findTabIndex(settings.value("active_file").toString());
        if (active >= 0) {
            m_TabEditors->setCurrentIndex(active);
        }
        // A failed version probe can mean an incompatible Java runtime.
        // Offer downloads only for missing tools, with Java first.
        QList<ToolDownloadWorker::ToolType> missing;
        QStringList names;
        const auto check = [&](const QString &key, const QString &path,
                               ToolDownloadWorker::ToolType tool, const QString &name) {
            if (versions.contains(key) && path.isEmpty()) {
                missing << tool;
                names << name;
            }
        };
        check("java", ProcessUtils::javaExe(), ToolDownloadWorker::Java, tr("Java"));
        check("apktool", ProcessUtils::apktoolJar(), ToolDownloadWorker::Apktool, tr("Apktool"));
        check("jadx", ProcessUtils::jadxExe(), ToolDownloadWorker::Jadx, tr("JADX"));
        check("adb", ProcessUtils::adbExe(), ToolDownloadWorker::Adb, tr("ADB"));
        check("uas", ProcessUtils::uberApkSignerJar(), ToolDownloadWorker::UberApkSigner, tr("Uber APK Signer"));
        if (missing.isEmpty()) {
            return;
        }

        QMessageBox msgBox(this);
        msgBox.setWindowTitle(tr("Requirements"));
        msgBox.setText(tr("Missing tools: %1").arg(names.join(", ")));
        msgBox.setInformativeText(tr("Download the missing tools or configure their paths in Settings."));
        auto downloadButton = msgBox.addButton(tr("Download"), QMessageBox::AcceptRole);
        auto settingsButton = msgBox.addButton(tr("Settings"), QMessageBox::ActionRole);
        msgBox.addButton(tr("Cancel"), QMessageBox::RejectRole);
        msgBox.exec();
        if (msgBox.clickedButton() == downloadButton) {
            ToolDownloadDialog downloadDialog(missing, this);
            downloadDialog.exec();
            refreshToolVersions();
        } else if (msgBox.clickedButton() == settingsButton) {
            showSettings(1);
        }
    });
}

QDockWidget *MainWindow::buildConsoleDock()
{
    auto dock = new QDockWidget(tr("Console"), this);
    m_EditConsole = new QTextEdit(dock);
    m_EditConsole->setAccessibleName(tr("Command output"));
    m_EditConsole->setFont(Studio::editorFont());
    m_EditConsole->setFrameStyle(QFrame::NoFrame);
    m_EditConsole->setReadOnly(true);
    m_EditConsole->document()->setMaximumBlockCount(10000);
    m_EditConsole->setLineWrapMode(QTextEdit::NoWrap);
    connect(ProcessOutput::instance(), &ProcessOutput::commandFinished, this, &MainWindow::handleCommandFinished);
    connect(ProcessOutput::instance(), &ProcessOutput::commandStarting, this, &MainWindow::handleCommandStarting);
    dock->setObjectName("ConsoleDock");
    dock->setWidget(m_EditConsole);
    return dock;
}

QDockWidget *MainWindow::buildFilesDock()
{
    auto dock = new QDockWidget(tr("Open files"), this);
    auto widget = new QWidget(this);
    auto layout = new QVBoxLayout(widget);
    layout->setSpacing(2);
    m_SearchFiles = new QLineEdit(this);
    widget->setObjectName("DockBody");
    layout->setContentsMargins(6, 4, 6, 4);
    m_SearchFiles->addAction(Studio::icon("search"), QLineEdit::LeadingPosition);
    m_SearchFiles->setPlaceholderText(tr("Search in open files..."));
    m_SearchFiles->setClearButtonEnabled(true);
    m_SearchFiles->setAccessibleName(m_SearchFiles->placeholderText());
    connect(m_SearchFiles, &QLineEdit::textChanged, this, &MainWindow::handleFilesSearchChanged);
    layout->addWidget(m_SearchFiles);
    
    m_ListOpenFiles = new QListView(this);
    m_ListOpenFiles->setAccessibleName(tr("Open files"));
    m_ListOpenFiles->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_ListOpenFiles->setMinimumWidth(240);
    m_ModelOpenFiles = new QStandardItemModel(m_ListOpenFiles);
    m_FilesProxyModel = new QSortFilterProxyModel(this);
    m_FilesProxyModel->setSourceModel(m_ModelOpenFiles);
    m_FilesProxyModel->setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_FilesProxyModel->setFilterRole(Qt::DisplayRole);
    m_ListOpenFiles->setModel(m_FilesProxyModel);
    m_ListOpenFiles->setSelectionBehavior(QAbstractItemView::SelectItems);
    m_ListOpenFiles->setSelectionMode(QAbstractItemView::SingleSelection);
    // Get selection model after model is set to ensure it uses proxy model indices
    QItemSelectionModel *selectionModel = m_ListOpenFiles->selectionModel();
    if (selectionModel) {
        connect(selectionModel, &QItemSelectionModel::selectionChanged, this, &MainWindow::handleFilesSelectionChanged);
    }
    layout->addWidget(m_ListOpenFiles);
    
    dock->setObjectName("FilesDock");
    dock->setWidget(widget);
    return dock;
}

QMenuBar *MainWindow::buildMenuBar()
{
    auto menubar = new QMenuBar(this);
    auto file = menubar->addMenu(tr("&File"));
    m_ActionApk = file->addAction(Studio::icon("package_2"), tr("Open APK..."), QKeySequence::New, this, &MainWindow::handleActionApk);
    m_ActionFolder = file->addAction(Studio::icon("folder_open"), tr("Open folder..."), QKeySequence::Open, this, &MainWindow::handleActionFolder);
    m_ActionFile = file->addAction(Studio::icon("file_open"), tr("Open file..."), Qt::CTRL | Qt::ALT | Qt::Key_O, this, &MainWindow::handleActionFile);
    file->addAction(tr("Open Apktool project..."), this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Open Apktool project"),
            QSettings().value("open_project").toString(), tr("Apktool project (apktool.yml)"));
        if (!path.isEmpty()) {
            openProject(QFileInfo(path).absolutePath());
        }
    });
    file->addSeparator();
    file->addAction(Studio::icon("draft"), tr("New file..."), QKeySequence::New, this, [this] {
        auto item = m_ProjectsTree->currentItem();
        const auto path = item ? item->data(0, Qt::UserRole + 2).toString() : QString();
        const auto folder = path.isEmpty() ? QFileDialog::getExistingDirectory(this, tr("Choose folder"))
            : QFileInfo(path).isDir() ? path : QFileInfo(path).absolutePath();
        if (!folder.isEmpty()) {
            changeFile(folder, false, false);
        }
    });
    file->addAction(Studio::icon("refresh"), tr("Reload from disk"), Qt::CTRL | Qt::ALT | Qt::Key_R, this, &MainWindow::reloadCurrent);
    m_ActionClose = file->addAction(Studio::icon("close"), tr("Close"), QKeySequence::Close, this, &MainWindow::handleActionClose);
    m_ActionClose->setEnabled(false);
    m_ActionCloseAll = file->addAction(Studio::icon("close"), tr("Close all"), this, &MainWindow::handleActionCloseAll);
    m_ActionCloseAll->setEnabled(false);
    file->addSeparator();
    m_ActionSave = file->addAction(Studio::icon("save"), tr("Save"), QKeySequence::Save, this, &MainWindow::handleActionSave);
    m_ActionSave->setEnabled(false);
    m_ActionSaveAll = file->addAction(Studio::icon("save_as"), tr("Save all"), this, &MainWindow::handleActionSaveAll);
    m_ActionSaveAll->setEnabled(false);
    file->addSeparator();
    file->addAction(tr("Quit"), QKeySequence::Quit, this, &MainWindow::handleActionQuit);
    auto edit = menubar->addMenu(tr("&Edit"));
    m_ActionUndo = edit->addAction(Studio::icon("undo"), tr("Undo"), QKeySequence::Undo, this, &MainWindow::handleActionUndo);
    m_ActionUndo->setEnabled(false);
    m_ActionRedo = edit->addAction(Studio::icon("redo"), tr("Redo"), QKeySequence::Redo, this, &MainWindow::handleActionRedo);
    m_ActionRedo->setEnabled(false);
    edit->addSeparator();
    m_ActionCut = edit->addAction(Studio::icon("content_cut"), tr("Cut"), QKeySequence::Cut, this, &MainWindow::handleActionCut);
    m_ActionCut->setEnabled(false);
    m_ActionCopy = edit->addAction(Studio::icon("content_copy"), tr("Copy"), QKeySequence::Copy, this, &MainWindow::handleActionCopy);
    m_ActionCopy->setEnabled(false);
    m_ActionPaste = edit->addAction(Studio::icon("content_paste"), tr("Paste"), QKeySequence::Paste, this, &MainWindow::handleActionPaste);
    m_ActionPaste->setEnabled(false);
    edit->addSeparator();
    m_ActionFind = edit->addAction(Studio::icon("search"), tr("Find"), QKeySequence::Find, this, &MainWindow::handleActionFind);
    m_ActionFind->setEnabled(false);
    m_ActionFindInFiles = edit->addAction(Studio::icon("find_in_page"), tr("Find in files"), Qt::CTRL | Qt::SHIFT | Qt::Key_F, this, &MainWindow::handleActionFindInFiles);
    m_ActionFindInFiles->setEnabled(false);
    m_ActionReplace = edit->addAction(Studio::icon("find_replace"), tr("Replace"), QKeySequence::Replace, this, &MainWindow::handleActionReplace);
    m_ActionReplace->setEnabled(false);
    auto navigate = menubar->addMenu(tr("&Navigate"));
    m_ActionQuickOpen = navigate->addAction(Studio::icon("search"), tr("Quick open..."), Qt::CTRL | Qt::Key_P, this, [this] { quickOpen(false); });
    m_ActionCommands = navigate->addAction(Studio::icon("keyboard_command_key"), tr("Command palette..."), Qt::CTRL | Qt::SHIFT | Qt::Key_P, this, [this] { quickOpen(true); });
    m_ActionLauncher = navigate->addAction(Studio::icon("android"), tr("Go to launcher activity"), this, &MainWindow::showLauncher);
    m_ActionLauncher->setEnabled(false);
    m_ActionReveal = navigate->addAction(Studio::icon("my_location"), tr("Reveal in project"), this, &MainWindow::revealFile);
    m_ActionReveal->setEnabled(false);
    navigate->addSeparator();
    m_ActionGoto = navigate->addAction(tr("Go to line..."), Qt::CTRL | Qt::Key_G, this, &MainWindow::handleActionGoto);
    m_ActionGoto->setEnabled(false);
    m_ActionBack = navigate->addAction(Studio::icon("arrow_back"), tr("Go back"), Qt::ALT | Qt::Key_Left, this, &MainWindow::goBack);
    m_ActionBack->setEnabled(false);
    const auto addNavigation = [&](const QString &label, QKeySequence key, Smali::Lookup lookup, const QString &icon) {
        auto action = navigate->addAction(Studio::icon(icon), label, key, this, [this, lookup] { navigateSmali(lookup); });
        action->setEnabled(false);
        m_SmaliActions << action;
    };
    auto complete = edit->addAction(tr("Complete Smali"), QKeySequence(Qt::CTRL | Qt::Key_Space), this, [this] {
        if (auto editor = activeEditor()) {
            editor->setFocus();
            editor->completeSmali();
        }
    });
    complete->setEnabled(false);
    m_SmaliActions << complete;
    auto comment = edit->addAction(tr("Toggle line comment"), Qt::CTRL | Qt::Key_Slash, this, [this] {
        if (auto editor = activeEditor()) {
            editor->toggleComment();
        }
    });
    comment->setEnabled(false);
    m_SmaliActions << comment;
    addNavigation(tr("Type hierarchy..."), Qt::CTRL | Qt::SHIFT | Qt::Key_T, Smali::Lookup::Types, "account_tree");
    addNavigation(tr("Smali diagnostics..."), Qt::CTRL | Qt::SHIFT | Qt::Key_M, Smali::Lookup::Diagnostics, "warning");
    addNavigation(tr("Call hierarchy..."), Qt::CTRL | Qt::ALT | Qt::Key_H, Smali::Lookup::Calls, "account_tree");
    addNavigation(tr("Go to symbol..."), Qt::CTRL | Qt::SHIFT | Qt::Key_O, Smali::Lookup::Symbols, "data_object");
    addNavigation(tr("Go to definition"), Qt::Key_F12, Smali::Lookup::Definition, "code");
    addNavigation(tr("Find references"), Qt::SHIFT | Qt::Key_F12, Smali::Lookup::References, "find_in_page");
    edit->addSeparator();
    m_ActionSettings = edit->addAction(Studio::icon("settings"), tr("Settings"), Qt::CTRL | Qt::Key_Comma, this, &MainWindow::handleActionSettings);
    auto view = menubar->addMenu(tr("&View"));
    const auto addDock = [view](QDockWidget *dock, const QString &icon, QKeySequence shortcut) {
        auto action = dock->toggleViewAction();
        action->setIcon(Studio::icon(icon));
        action->setShortcut(shortcut);
        view->addAction(action);
    };
    addDock(m_DockProject, "folder", Qt::ALT | Qt::Key_1);
    addDock(m_DockFiles, "list_alt", Qt::ALT | Qt::Key_2);
    addDock(m_DockConsole, "code", Qt::ALT | Qt::Key_4);
    addDock(m_DockOutline, "account_tree", Qt::ALT | Qt::Key_3);
    addDock(m_DockProblems, "warning", Qt::ALT | Qt::Key_5);
    addDock(m_DockTerminal, "terminal", Qt::ALT | Qt::Key_F12);
    setupEditorActions(edit, navigate, view);
    view->addSeparator();
    m_ActionCounts = view->addAction(tr("Smali reference counts"));
    m_ActionCounts->setCheckable(true);
    m_ActionCounts->setChecked(QSettings().value("smali_counts", true).toBool());
    connect(m_ActionCounts, &QAction::toggled, this, [this](bool on) {
        QSettings().setValue("smali_counts", on);
        updateSmaliOverview();
    });
    view->addAction(m_MainToolBar->toggleViewAction());
    auto project = menubar->addMenu(tr("&Project"));
    m_ActionBuild = project->addAction(Studio::icon("build"), tr("Build"), Qt::CTRL | Qt::Key_B, this, &MainWindow::handleActionBuild);
    m_ActionBuild->setEnabled(false);
    m_ActionDeploy = project->addAction(Studio::icon("deployed_code"), tr("Build, sign and install..."),
        Qt::CTRL | Qt::SHIFT | Qt::Key_B, this, [this] { buildProject(true); });
    m_ActionDeploy->setEnabled(false);
    project->addSeparator();
    m_ActionSign = project->addAction(Studio::icon("signature"), tr("Sign / export"), this, &MainWindow::handleActionSign);
    m_ActionSign->setEnabled(false);
    m_ActionInstall = project->addAction(Studio::icon("android"), tr("Install"), this, &MainWindow::handleActionInstall);
    m_ActionInstall->setEnabled(false);
    project->addSeparator();
    project->addAction(tr("Install framework"), this, &MainWindow::handleActionInstallFramework);
    project->addAction(tr("Framework cache..."), this, [this] {
        FrameworkDialog(apktoolMajor(), this).exec();
    });
    auto help = menubar->addMenu(tr("&Help"));
    help->addAction(Studio::icon("info"), tr("About"), this, &MainWindow::handleActionAbout);
    help->addAction(Studio::icon("menu_book"), tr("Documentation"), this, &MainWindow::handleActionDocumentation);
    help->addAction(Studio::icon("download"), tr("Check for tool updates..."), this, [this] {
        statusBar()->showMessage(tr("Checking for tool updates..."), 4000);
        m_ToolUpdates->check(m_UpdatedVersions, true);
    });
    help->addSeparator();
    auto feedback = help->addMenu(tr("Feedback"));
    feedback->addAction(tr("Say Thanks"), this, &MainWindow::handleActionSayThanks);
    feedback->addAction(Studio::icon("bug_report"), tr("Report Issues"), this, &MainWindow::handleActionReportIssues);
    help->addAction(tr("Contribute"), this, &MainWindow::handleActionContribute);
    buildToolBars(view);
    return menubar;
}

QDockWidget *MainWindow::buildProjectsDock()
{
    auto dock = new QDockWidget(tr("Project"), this);
    auto widget = new QWidget(this);
    auto layout = new QVBoxLayout(widget);
    layout->setSpacing(2);
    m_SearchProjects = new QLineEdit(this);
    widget->setObjectName("DockBody");
    layout->setContentsMargins(6, 4, 6, 4);
    m_SearchProjects->addAction(Studio::icon("search"), QLineEdit::LeadingPosition);
    m_SearchProjects->setPlaceholderText(tr("Search in project..."));
    m_SearchProjects->setClearButtonEnabled(true);
    m_SearchProjects->setAccessibleName(m_SearchProjects->placeholderText());
    connect(m_SearchProjects, &QLineEdit::textChanged, this, &MainWindow::handleProjectsSearchChanged);
    layout->addWidget(m_SearchProjects);
    
    m_ProjectsTree = new QTreeWidget(this);
    m_ProjectsTree->setUniformRowHeights(true);
    m_ProjectsTree->setIndentation(14);
    m_ProjectsTree->setAccessibleName(tr("Project files"));
    m_ProjectsTree->header()->hide();
    m_ProjectsTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_ProjectsTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_ProjectsTree->setMinimumWidth(240);
    m_ProjectsTree->setSelectionBehavior(QAbstractItemView::SelectItems);
    m_ProjectsTree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_ProjectsTree->setSortingEnabled(false);
    connect(m_ProjectsTree, &QTreeWidget::currentItemChanged, this, &MainWindow::updateBuildActions);
    connect(m_ProjectsTree, &QTreeWidget::customContextMenuRequested, this, &MainWindow::handleTreeContextMenu);
    connect(m_ProjectsTree, &QTreeWidget::activated, this, &MainWindow::handleTreeActivated);
    connect(m_ProjectsTree->selectionModel(), &QItemSelectionModel::selectionChanged, this, &MainWindow::handleTreeSelectionChanged);
    layout->addWidget(m_ProjectsTree);
    
    dock->setObjectName("ProjectsDock");
    dock->setWidget(widget);
    return dock;
}

QStatusBar *MainWindow::buildStatusBar(const QMap<QString, QString> &versions)
{
    auto statusbar = new QStatusBar(this);
    statusbar->addWidget(m_StatusMessage = new QLabel(tr("Ready"), statusbar), 1);
    m_StatusMessage->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    statusbar->addPermanentWidget(m_StatusType = new QLabel(statusbar));
    m_StatusCursor = Studio::button(m_ActionGoto, statusbar, true);
    statusbar->addPermanentWidget(m_StatusCursor);
    handleCursorPositionChanged();
    QString jadx = versions.value("jadx");
    QString hint;
    if (jadx.isEmpty() && !ProcessUtils::jadxExe().isEmpty()) {
        const QString java = versions.value("java");
        const int index = java.startsWith("1.") ? 1 : 0;
        const int major = java.section('.', index, index).toInt();
        if (major > 0 && major < 11) {
            jadx = tr("Needs Java 11+");
            hint = tr("JADX failed to start with Java %1. Select Java 11 or newer in Settings > Binaries.").arg(java);
        } else {
            jadx = tr("Unavailable");
            hint = tr("JADX failed its version check. Check the Java and JADX paths in Settings > Binaries.");
        }
        appendConsole(hint, QPalette::BrightText);
    }
    auto versionsAction = new QAction(Studio::icon(hint.isEmpty() ? "tune" : "warning"), tr("Tools"), statusbar);
    auto tools = Studio::button(versionsAction, statusbar, true);
    tools->setToolTip(hint.isEmpty() ? tr("Tool versions and paths") : hint);
    tools->setPopupMode(QToolButton::InstantPopup);
    auto menu = new QMenu(tools);
    auto version = [&](const QString &tool, const QString &value) {
        menu->addAction(tool + "    " + (value.isEmpty() ? tr("Unavailable") : value),
                        this, [this] { showSettings(1); });
    };
    version(tr("Java"), versions.value("java"));
    version(tr("Apktool"), versions.value("apktool"));
    version(tr("JADX"), jadx);
    version(tr("ADB"), versions.value("adb"));
    version(tr("Uber APK Signer"), versions.value("uas"));
    menu->addSeparator();
    menu->addAction(Studio::icon("settings"), tr("Configure tools..."), this, [this] { showSettings(1); });
    tools->setMenu(menu);
    statusbar->addPermanentWidget(tools);
    return statusbar;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    for (int i = 0; i < m_TabEditors->count(); ++i) {
        if (!confirmClose(i)) {
            event->ignore();
            return;
        }
    }
    QSettings settings;
    bool maximized = isMaximized();
    settings.setValue("app_maximized", maximized);
    if (!maximized) {
        settings.setValue("app_size", size());
    }
    settings.setValue("dock_state", saveState(1));
    QStringList files;
    for (int i = 0; i < m_TabEditors->count(); ++i) {
        files << m_TabEditors->tabToolTip(i);
    }
    settings.setValue("open_files", files);
    settings.setValue("active_file", m_TabEditors->tabToolTip(m_TabEditors->currentIndex()));
    settings.sync();
}

static QString editorPath(QWidget *widget)
{
    if (auto edit = qobject_cast<SourceCodeEdit *>(widget)) {
        return edit->filePath();
    }
    if (auto hex = qobject_cast<HexEdit *>(widget)) {
        return hex->filePath();
    }
    if (auto image = qobject_cast<ImageViewerWidget *>(widget)) {
        return image->filePath();
    }
    return {};
}

int MainWindow::findTabIndex(const QString &path)
{
    for (int i = 0; i < m_TabEditors->count(); ++i) {
        if (editorPath(m_TabEditors->widget(i)) == path) {
            return i;
        }
    }
    return -1;
}

void MainWindow::handleActionAbout()
{
    QMessageBox box;
    box.setIconPixmap(QPixmap(":/images/icon.png").scaledToWidth(128));
    QFile about(":/about.html");
    if (about.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream stream(&about);
        box.setInformativeText(stream.readAll());
        about.close();
    }
    box.setText(QString("<strong>Tag</strong>: %1<br><strong>Commit</strong>: %2").arg(GIT_TAG).arg(GIT_COMMIT_FULL));
    box.setWindowTitle(tr("About"));
    box.exec();
}

void MainWindow::handleActionApk()
{
    const QString path = QFileDialog::getOpenFileName(this,
                                                      tr("Browse APK"),
                                                      QString(),
                                                      tr("Android APK File(s) (*.apk)"));
#ifdef QT_DEBUG
    qDebug() << "User selected to open" << path;
#endif
    if (!path.isEmpty()) {
        openApkFile(path);
    }
}

void MainWindow::openApkFile(const QString &apkPath)
{
    if (apkPath.isEmpty() || !QFile::exists(apkPath)) {
        return;
    }
    
    ApkDecompileDialog dialog(QDir::toNativeSeparators(apkPath), this, apktoolMajor());
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const auto apk = dialog.apk();
    const auto folder = dialog.folder();
    const auto options = dialog.options();
    QStringList warnings;
    const auto result = ToolTask::run(this, tr("Decompiling APK"), [&](const ToolTask::Progress &report) {
        ApkDecompileWorker worker(apk, folder, options);
        connect(&worker, &ApkDecompileWorker::decompileProgress, &worker, report);
        connect(&worker, &ApkDecompileWorker::decompileFinished, &worker,
                [&](const QString &, const QString &, const QStringList &messages) { warnings = messages; });
        return worker.decompile();
    });
    if (result != ToolTask::Succeeded) {
        m_StatusMessage->setText(result == ToolTask::Cancelled ? tr("Decompilation cancelled.") : tr("Decompilation failed."));
        return;
    }
    m_StatusMessage->setText(tr("Decompilation finished."));
    openProject(folder);
    if (!warnings.isEmpty()) {
        QMessageBox::warning(this, tr("Project opened with warnings"), warnings.join("\n\n"));
    }
}

QString MainWindow::activeProjectFolder() const
{
    auto item = m_ProjectsTree->currentItem();
    while (item && item->parent()) {
        item = item->parent();
    }
    return item ? item->data(0, Qt::UserRole + 2).toString() : QString();
}

static bool canBuildProject(const QString &folder)
{
    return !folder.isEmpty() && QFileInfo(QDir(folder).filePath("apktool.yml")).isFile();
}

void MainWindow::updateBuildActions()
{
    scheduleProblems();
    const bool enabled = canBuildProject(activeProjectFolder());
    m_ActionBuild->setEnabled(enabled);
    m_ActionDeploy->setEnabled(enabled);
    m_ActionLauncher->setEnabled(QFileInfo(QDir(activeProjectFolder()).filePath("AndroidManifest.xml")).isFile()
                                 && !activeProjectFolder().isEmpty());
    updateWindowTitle();
}

int MainWindow::apktoolMajor() const
{
    return ToolUpdates::version(m_UpdatedVersions.value("apktool")).majorVersion();
}

QString MainWindow::manifestText(const QString &folder)
{
    const auto path = QDir(folder).filePath("AndroidManifest.xml");
    if (auto editor = qobject_cast<SourceCodeEdit *>(findTabWidget(path))) {
        return editor->toPlainText();
    }
    QFile file(path);
    return file.open(QFile::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

void MainWindow::showLauncher()
{
    const QString folder = activeProjectFolder();
    const auto activities = Manifest::launchers(manifestText(folder));
    if (activities.isEmpty()) {
        statusBar()->showMessage(tr("No enabled launcher activity found in AndroidManifest.xml."), 6000);
        return;
    }
    QStringList names;
    for (const auto &entry : activities) {
        names << (entry.name == entry.target ? entry.name : entry.name + " \u2192 " + entry.target);
    }
    int index = 0;
    if (names.size() > 1) {
        bool ok = false;
        const auto choice = QInputDialog::getItem(this, tr("Launcher activities"), tr("Activity"), names, 0, false, &ok);
        if (!ok) {
            return;
        }
        index = names.indexOf(choice);
    }
    const auto &entry = activities.at(index);
    const auto descriptor = "L" + QString(entry.target).replace('.', '/') + ";";
    QFutureWatcher<QList<SearchMatch>> search;
    QProgressDialog wait(tr("Locating %1...").arg(entry.target), tr("Cancel"), 0, 0, this);
    connect(&search, &QFutureWatcherBase::finished, &wait, &QDialog::accept);
    search.setFuture(Smali::search(folder, smaliBuffers(), descriptor, Smali::Lookup::Definition));
    if (wait.exec() != QDialog::Accepted) {
        search.cancel();
        return;
    }
    const auto matches = search.result();
    if (matches.isEmpty() || !openMatch(matches.first())) {
        const auto path = QDir(folder).filePath("AndroidManifest.xml");
        openFile(path);
        if (auto editor = qobject_cast<SourceCodeEdit *>(findTabWidget(path))) {
            editor->gotoLine(entry.line);
        }
        statusBar()->showMessage(tr("Launcher %1 has no matching Smali source.").arg(entry.target), 7000);
    }
}

void MainWindow::handleActionBuild()
{
    buildProject(false);
}

void MainWindow::buildProject(bool deploy)
{
    const QString folder = activeProjectFolder();
    if (!canBuildProject(folder)) {
        updateBuildActions();
        QMessageBox::information(this, tr("Build"), tr("Select a project folder containing apktool.yml."));
        return;
    }
    BuildDialog options(folder, apktoolMajor(), this, deploy);
    if (options.exec() != QDialog::Accepted) {
        return;
    }
    const auto arguments = options.arguments();
    QString serial;
    if (deploy) {
        if (ProcessUtils::uberApkSignerJar().isEmpty() || ProcessUtils::adbExe().isEmpty()) {
            QMessageBox::warning(this, tr("Deploy"), tr("Configure the APK signer and ADB in Settings first."));
            return;
        }
        DeviceSelectionDialog device(this);
        if (device.exec() != QDialog::Accepted || device.selectedDeviceSerial().isEmpty()) {
            return;
        }
        serial = device.selectedDeviceSerial();
        QList<int> modified;
        for (int i = 0; i < m_TabEditors->count(); ++i) {
            if (tabModified(m_TabEditors->widget(i)) && projectForFile(m_TabEditors->tabToolTip(i)) == folder) {
                modified << i;
            }
        }
        if (!modified.isEmpty()) {
            if (QMessageBox::question(this, tr("Save project changes"),
                    tr("Save changes to this project's open files before building and installing?"),
                    QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Save) != QMessageBox::Save) {
                return;
            }
            for (const auto index : modified) {
                if (!saveTab(index)) {
                    return;
                }
            }
        }
    }
    QString output, error;
    const auto result = ToolTask::run(this, deploy ? tr("Build, sign and install") : tr("Building APK"),
        [&](const ToolTask::Progress &report) {
            if (deploy) {
                return ApkRecompileWorker::deploy(folder, arguments, serial, report, output, error);
            }
            return ApkRecompileWorker::build(folder, arguments, output, error);
        });
    if (!output.isEmpty()) {
        refreshBuildOutput(folder, output);
    }
    if (result == ToolTask::Cancelled) {
        m_StatusMessage->setText(tr("Operation cancelled."));
    } else if (result == ToolTask::Failed) {
        m_StatusMessage->setText(error.isEmpty() ? tr("Build failed.") : error);
        if (!error.isEmpty()) {
            QMessageBox::warning(this, deploy ? tr("Deploy") : tr("Build"), error);
        }
    } else {
        m_StatusMessage->setText(deploy ? tr("Installed on %1.").arg(serial) : tr("Built %1").arg(QDir::toNativeSeparators(output)));
    }
}

void MainWindow::handleActionClose()
{
    if (m_SplitActive) {
        closeSplit();
        return;
    }
    int i = m_TabEditors->currentIndex();
    if (i >= 0) {
        handleTabCloseRequested(i);
    }
}

void MainWindow::handleActionCloseAll()
{
    int i = m_TabEditors->count();
    for (int j = --i; j >= 0; j--) {
        if (!confirmClose(j)) {
            return;
        }
        removeTab(j);
    }
}

void MainWindow::handleActionContribute()
{
    QDesktopServices::openUrl(QUrl(URL_CONTRIBUTE));
}

void MainWindow::handleActionCopy()
{
    auto edit = activeEditor();
    edit->copy();
}

void MainWindow::handleActionCut()
{
    auto edit = activeEditor();
    edit->cut();
}

void MainWindow::handleActionDocumentation()
{
    QDesktopServices::openUrl(QUrl(URL_DOCUMENTATION));
}

void MainWindow::handleActionFile()
{
    const QString path = QFileDialog::getOpenFileName(this,
                                                      tr("Browse File"),
                                                      QString());
#ifdef QT_DEBUG
    qDebug() << "User selected to open" << path;
#endif
    if (!path.isEmpty()) {
        openFile(path);
    }
}

void MainWindow::handleActionFind()
{
    auto edit = activeEditor();
    openFindReplaceDialog(edit, false);
}

void MainWindow::handleActionFindInFiles()
{
    const QString root = activeProjectFolder();
    if (root.isEmpty()) {
        QMessageBox::information(this, tr("Find in Files"), tr("No project folder is open. Please open a project first."));
        return;
    }
    
    if (!m_FindInFilesDialog) {
        m_FindInFilesDialog = new FindInFilesDialog(this);
        connect(m_FindInFilesDialog, &QDialog::finished, [=] {
            m_FindInFilesDialog->deleteLater();
            m_FindInFilesDialog = nullptr;
        });
    }
    
    m_FindInFilesDialog->setSearchRoot(root);
    m_FindInFilesDialog->show();
    m_FindInFilesDialog->raise();
    m_FindInFilesDialog->activateWindow();
}

void MainWindow::handleActionFolder()
{
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Open folder"),
        QSettings().value("open_project").toString());
    if (!folder.isEmpty()) {
        openProject(folder);
    }
}

QString MainWindow::projectForFile(const QString &path) const
{
    QString best;
    for (int i = 0; i < m_ProjectsTree->topLevelItemCount(); ++i) {
        const QDir root(m_ProjectsTree->topLevelItem(i)->data(0, Qt::UserRole + 2).toString());
        const QString relative = root.relativeFilePath(path);
        if (!QDir::isAbsolutePath(relative) && !relative.startsWith("../") && root.absolutePath().size() > best.size()) {
            best = root.absolutePath();
        }
    }
    return best;
}

QHash<QString, QString> MainWindow::smaliBuffers() const
{
    QHash<QString, QString> buffers;
    for (int i = 0; i < m_TabEditors->count(); ++i) {
        auto tab = qobject_cast<SourceCodeEdit *>(m_TabEditors->widget(i));
        if (tab && tab->filePath().endsWith(".smali", Qt::CaseInsensitive)) {
            buffers.insert(QFileInfo(tab->filePath()).absoluteFilePath(), tab->toPlainText());
        }
    }
    return buffers;
}

void MainWindow::invalidateOverview(bool edited)
{
    m_OverviewJob.cancel();
    m_OverviewRoot.clear();
    if (!edited) {
        m_Overview = {};
    }
    m_OverviewDirty = true;
    m_OverviewDelay.start(650);
}

void MainWindow::updateSmaliOverview()
{
    auto editor = activeEditor();
    if (!editor || !editor->filePath().endsWith(".smali", Qt::CaseInsensitive)) {
        return;
    }
    const auto root = projectForFile(editor->filePath());
    if (root.isEmpty() || (!m_OverviewDirty && m_Overview.root == root)) {
        auto original = editor->source();
        original->setOverview(root.isEmpty() ? Smali::Overview{} : m_Overview,
                              !root.isEmpty() && m_ActionCounts->isChecked());
        if (m_Split && m_Split->source() == original) {
            m_Split->setOverview(root.isEmpty() ? Smali::Overview{} : m_Overview,
                                 !root.isEmpty() && m_ActionCounts->isChecked());
        }
        return;
    }
    if (m_OverviewRoot != root) {
        m_OverviewJob.cancel();
        m_OverviewRoot = root;
        m_OverviewDelay.stop();
        auto buffers = smaliBuffers();
        buffers.removeIf([&](auto it) { return projectForFile(it.key()) != root; });
        m_OverviewJob.setFuture(Smali::overview(root, buffers, m_Overview));
    }
}

void MainWindow::navigateSmali(Smali::Lookup lookup, const QString &target)
{
    auto edit = activeEditor();
    if (!edit) {
        return;
    }
    SmaliNavigationDialog dialog(lookup, this);
    if (lookup == Smali::Lookup::Diagnostics) {
        dialog.showDiagnostics(edit->diagnostics());
    } else if (lookup == Smali::Lookup::Symbols) {
        dialog.showSymbols(edit->filePath(), edit->toPlainText());
    } else {
        const QString root = projectForFile(edit->filePath());
        if (root.isEmpty()) {
            statusBar()->showMessage(tr("Open the folder containing this file to search Smali symbols."), 6000);
            return;
        }
        auto cursor = edit->textCursor();
        cursor.setPosition(cursor.selectionStart());
        const auto lookupAt = lookup == Smali::Lookup::Calls ? Smali::methodAt : Smali::symbolAt;
        QString symbol = target.isEmpty() ? lookupAt(edit->toPlainText(), cursor.blockNumber() + 1, cursor.positionInBlock()) : target;
        if (lookup == Smali::Lookup::Types) {
            updateSmaliOverview();
            if (m_OverviewDirty || m_Overview.root != root) {
                QProgressDialog wait(tr("Reading Smali declarations..."), tr("Cancel"), 0, 0, this);
                connect(&m_OverviewJob, &QFutureWatcherBase::finished, &wait, &QDialog::accept);
                if (wait.exec() != QDialog::Accepted || m_OverviewDirty || m_Overview.root != root) {
                    return;
                }
            }
            symbol = symbol.isEmpty() ? m_Overview.owners.value(edit->filePath()) : symbol.section("->", 0, 0);
            if (symbol.isEmpty()) {
                statusBar()->showMessage(tr("No class declaration found."), 5000);
                return;
            }
            TypeHierarchyDialog types(m_Overview, symbol, this);
            if (types.exec() == QDialog::Accepted && !openMatch(types.selectedMatch())) {
                statusBar()->showMessage(tr("The file changed. Try again."), 5000);
            }
            return;
        }
        if (symbol.isEmpty()) {
            statusBar()->showMessage(lookup == Smali::Lookup::Calls ? tr("Place the cursor inside a method or on an invocation.")
                : tr("Place the cursor on a Smali class, method or field name."), 6000);
            return;
        }
        const auto buffers = smaliBuffers();
        const auto data = m_OverviewDirty ? Smali::Overview{} : m_Overview;
        if (lookup == Smali::Lookup::Calls) {
            CallHierarchyDialog calls(root, buffers, symbol, this, data);
            if (calls.exec() == QDialog::Accepted && !openMatch(calls.selectedMatch())) {
                statusBar()->showMessage(tr("The file changed. Run the search again."), 6000);
            }
            return;
        }
        dialog.search(root, buffers, symbol, data);
    }
    if (dialog.exec() == QDialog::Accepted && !openMatch(dialog.selectedMatch())) {
        statusBar()->showMessage(tr("The file changed. Run the search again."), 6000);
    }
}

bool MainWindow::openMatch(const SearchMatch &match)
{
    if (match.filePath.isEmpty()) {
        return false;
    }
    auto previous = activeEditor();
    const auto origin = previous ? previous->textCursor() : QTextCursor();
    openFile(match.filePath);
    auto edit = qobject_cast<SourceCodeEdit *>(findTabWidget(match.filePath));
    if (!edit) {
        return false;
    }
    const auto block = edit->document()->findBlockByNumber(match.lineNumber - 1);
    if (!block.isValid() || block.text() != match.lineText) {
        return false;
    }
    QTextCursor cursor(block);
    cursor.setPosition(block.position() + match.matchStart);
    cursor.setPosition(cursor.position() + match.matchLength, QTextCursor::KeepAnchor);
    if (!origin.isNull() && (previous != edit || origin.position() != cursor.position() || origin.anchor() != cursor.anchor())) {
        if (m_JumpHistory.size() >= 100) {
            m_JumpHistory.removeFirst();
        }
        m_JumpHistory.append(origin);
        m_ActionBack->setEnabled(true);
    }
    edit->setTextCursor(cursor);
    edit->centerCursor();
    edit->setFocus();
    return true;
}

void MainWindow::goBack()
{
    if (m_JumpHistory.isEmpty()) {
        return;
    }
    const auto cursor = m_JumpHistory.takeLast();
    m_ActionBack->setEnabled(!m_JumpHistory.isEmpty());
    for (int i = 0; i < m_TabEditors->count(); ++i) {
        auto edit = qobject_cast<SourceCodeEdit *>(m_TabEditors->widget(i));
        if (edit && edit->document() == cursor.document()) {
            m_TabEditors->setCurrentIndex(i);
            edit->setTextCursor(cursor);
            edit->centerCursor();
            edit->setFocus();
            return;
        }
    }
}

void MainWindow::handleActionGoto()
{
    auto edit = activeEditor();
    if (!edit) {
        return;
    }
    bool ok;
    const int line = QInputDialog::getInt(this, tr("Go to"), tr("Line number"),
        edit->textCursor().blockNumber() + 1, 1, edit->blockCount(), 1, &ok);
    if (ok) {
        edit->gotoLine(line);
    }
}

QString MainWindow::selectedApk() const
{
    const auto items = m_ProjectsTree->selectedItems();
    if (items.isEmpty() || items.first()->data(0, Qt::UserRole + 1).toInt() != File) {
        return {};
    }
    const QString path = items.first()->data(0, Qt::UserRole + 2).toString();
    return path.endsWith(".apk", Qt::CaseInsensitive) && QFileInfo(path).isFile() ? path : QString();
}

void MainWindow::handleActionInstall()
{
    const QString path = selectedApk();
    if (path.isEmpty()) {
        return;
    }
#ifdef QT_DEBUG
    qDebug() << "User wishes to install" << path;
#endif
    
    // Show device selection dialog
    DeviceSelectionDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    
    QString deviceSerial = dialog.selectedDeviceSerial();
    if (deviceSerial.isEmpty()) {
        QMessageBox::warning(this, tr("Error"), tr("No device selected."));
        return;
    }
    
    auto result = ToolTask::run(this, tr("Installing APK"), [&](const ToolTask::Progress &) {
        return AdbInstallWorker(path, deviceSerial).install();
    });
    m_StatusMessage->setText(result == ToolTask::Cancelled ? tr("Installation cancelled.")
        : result == ToolTask::Succeeded ? tr("Installation finished.") : tr("Installation failed."));
}

void MainWindow::handleActionInstallFramework()
{
    const QString frameworkPath = QFileDialog::getOpenFileName(this,
                                                                 tr("Select framework APK"),
                                                                 QString(),
                                                                 tr("Android APK File(s) (*.apk)"));
    if (frameworkPath.isEmpty()) {
        return;
    }
    
    bool ok;
    const QString tag = QInputDialog::getText(this,
                                               tr("Framework tag"),
                                               tr("Enter an optional framework tag (leave empty for default):"),
                                               QLineEdit::Normal,
                                               QString(),
                                               &ok);
    if (!ok) {
        return;
    }
    
    const QString java = ProcessUtils::javaExe();
    const QString apktool = ProcessUtils::apktoolJar();
    if (java.isEmpty() || apktool.isEmpty()) {
        QMessageBox::warning(this, tr("Error"), tr("Java or Apktool not found. Please configure them in Settings."));
        return;
    }
    
    QString heap("-Xmx%1m");
    heap = heap.arg(QString::number(ProcessUtils::javaHeapSize()));
    QStringList args;
    args << heap << "-jar" << apktool;
    args << "if" << QDir::toNativeSeparators(frameworkPath);
    if (!tag.trimmed().isEmpty()) {
        args << "-t" << tag.trimmed();
    }
    
    ProcessResult result;
    if (ToolTask::run(this, tr("Installing framework"), [&](const ToolTask::Progress &) {
            result = ProcessUtils::runCommand(java, args);
            return result.code == 0;
        }) == ToolTask::Cancelled) {
        m_StatusMessage->setText(tr("Framework installation cancelled."));
        return;
    }
    
    if (result.code == 0) {
        QString message = tr("Framework installed successfully!");
        if (!result.output.isEmpty()) {
            message += "\n\n" + result.output.join("\n");
        }
        QMessageBox::information(this, tr("Success"), message);
    } else {
        QString error = tr("Framework installation failed!");
        if (!result.error.isEmpty()) {
            error += "\n\n" + result.error.join("\n");
        } else if (!result.output.isEmpty()) {
            error += "\n\n" + result.output.join("\n");
        }
        QMessageBox::warning(this, tr("Error"), error);
    }
}

void MainWindow::handleActionPaste()
{
    auto edit = activeEditor();
    if (edit && edit->canPaste()) {
        edit->paste();
    }
}

void MainWindow::handleActionQuit()
{
    close();
}

void MainWindow::handleActionRedo()
{
    auto edit = activeEditor();
    edit->editCursors(Qt::Key_Escape);
    edit->redo();
}

void MainWindow::handleActionReplace()
{
    auto edit = activeEditor();
    openFindReplaceDialog(edit, true);
}

void MainWindow::handleActionReportIssues()
{
    QDesktopServices::openUrl(QUrl(URL_ISSUES));
}

void MainWindow::handleActionSave()
{
    auto i = m_SplitActive && m_Split ? findTabIndex(m_Split->filePath()) : m_TabEditors->currentIndex();
    if (i >= 0 && tabModified(m_TabEditors->widget(i))) {
        saveTab(i);
    }
}

void MainWindow::handleActionSaveAll()
{
    for (int i = 0; i < m_TabEditors->count(); ++i) {
        if (tabModified(m_TabEditors->widget(i)) && !saveTab(i)) {
            return;
        }
    }
}

void MainWindow::handleActionSayThanks()
{
    QDesktopServices::openUrl(QUrl(URL_THANKS));
}

void MainWindow::handleActionSettings()
{
    showSettings(0);
}

void MainWindow::showSettings(int page)
{
    if ((new SettingsDialog(page, this))->exec() != QDialog::Accepted) {
        return;
    }
    Studio::applyTheme(QSettings().value("dark_theme", Studio::dark()).toBool());
    m_EditConsole->setFont(Studio::editorFont());
    for (auto block = m_EditConsole->document()->begin(); block.isValid(); block = block.next()) {
        if (block.userState() == QPalette::BrightText || block.userState() == QPalette::Link) {
            QTextCursor cursor(block);
            cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            QTextCharFormat format;
            format.setForeground(palette().color(QPalette::ColorRole(block.userState())));
            cursor.setCharFormat(format);
        }
    }
    for (int i = 0; i < m_TabEditors->count(); ++i) {
        if (auto editor = qobject_cast<SourceCodeEdit *>(m_TabEditors->widget(i))) {
            editor->applyAppearance();
        }
    }
    if (m_Split) {
        m_Split->applyAppearance();
    }
    refreshToolVersions();
}

void MainWindow::refreshToolVersions()
{
    // Keep the UI responsive while the tools start. A newer settings save
    // takes precedence over any checks still in flight.
    const int check = ++m_VersionCheck;
    m_UpdatedVersions.clear();
    auto thread = new QThread;
    auto worker = new VersionResolveWorker;
    worker->moveToThread(thread);
    connect(thread, &QThread::started, worker, &VersionResolveWorker::resolve);
    connect(worker, &VersionResolveWorker::versionResolved, this,
            [this, check](const QString &key, const QString &version) {
        if (check == m_VersionCheck) {
            m_UpdatedVersions.insert(key, version);
        }
    });
    connect(worker, &VersionResolveWorker::finished, this, [this, check] {
        if (check == m_VersionCheck) {
            setStatusBar(buildStatusBar(m_UpdatedVersions));
        }
    });
    connect(worker, &VersionResolveWorker::finished, thread, &QThread::quit);
    connect(thread, &QThread::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void MainWindow::handleActionSign()
{
    const QString path = selectedApk();
    if (path.isEmpty()) {
        return;
    }
#ifdef QT_DEBUG
    qDebug() << "User wishes to sign" << path;
#endif
    if ((new SigningConfigDialog(this))->exec() != QDialog::Accepted) {
        return;
    }
    auto result = ToolTask::run(this, tr("Signing APK"), [&](const ToolTask::Progress &) {
        return ApkSignWorker::signConfigured(path);
    });
    if (result == ToolTask::Succeeded) {
        refreshSignedFile(path);
    }
    m_StatusMessage->setText(result == ToolTask::Cancelled ? tr("Signing cancelled.")
        : result == ToolTask::Succeeded ? tr("Signing finished.") : tr("Signing failed. Check the keystore and alias."));
}

void MainWindow::handleActionUndo()
{
    auto edit = activeEditor();
    edit->editCursors(Qt::Key_Escape);
    edit->undo();
}

void MainWindow::handleClipboardDataChanged()
{
#ifdef QT_DEBUG
    qDebug() << "Something has changed on clipboard.";
#endif
    auto edit = activeEditor();
    if (edit) {
        m_ActionPaste->setEnabled(edit && edit->canPaste());
    }
}

void MainWindow::appendConsole(const QString &text, QPalette::ColorRole role)
{
    QTextCursor cursor(m_EditConsole->document());
    cursor.movePosition(QTextCursor::End);
    QTextCharFormat format;
    if (role != QPalette::Text) {
        format.setForeground(palette().color(role));
    }
    if (!cursor.atStart()) {
        cursor.insertBlock();
    }
    cursor.block().setUserState(role);
    cursor.insertText(text, format);
    m_EditConsole->setTextCursor(cursor);
}

void MainWindow::handleCommandFinished(const ProcessResult &result)
{
    if (result.code == ProcessResult::Cancelled) {
        appendConsole(tr("Operation cancelled."));
        return;
    }
    if (result.code != 0) {
        m_DockConsole->show();
    }
    for (const auto &line : result.error) {
        appendConsole(line, QPalette::BrightText);
    }
    for (const auto &line : result.output) {
        appendConsole(line);
    }
    appendConsole(tr("Process exited with code %1.\n").arg(result.code),
                  result.code == 0 ? QPalette::Link : QPalette::BrightText);
}

void MainWindow::handleCommandStarting(const QString &exe, const QStringList &args)
{
    QString line = exe.contains(' ') ? "$ \"" + exe + "\"" : "$ " + exe;
    foreach (auto arg, args) {
        QString argument(arg);
        if (arg.contains(' ')) {
            argument.prepend('"');
            argument.append('"');
        }
        line.append(' ' + argument);
    }
    appendConsole(line.trimmed(), QPalette::Link);
}

void MainWindow::handleCursorPositionChanged()
{
    auto edit = activeEditor();
    m_StatusCursor->setVisible(edit);
    if (edit) {
        const auto cursor = edit->textCursor();
        m_StatusCursor->setText(tr("Ln %1, Col %2").arg(cursor.blockNumber() + 1).arg(cursor.positionInBlock() + 1));
        m_StatusType->setText(QFileInfo(edit->filePath()).suffix().toUpper() + "    UTF-8");
    } else {
        m_StatusType->clear();
    }
}

void MainWindow::handleFilesSelectionChanged(const QItemSelection &selected, const QItemSelection &deselected)
{
    Q_UNUSED(deselected)
    if (selected.isEmpty() || !m_FilesProxyModel || !m_ModelOpenFiles) {
        return;
    }
    
    auto proxyIndex = selected.indexes().first();
    if (!proxyIndex.isValid()) {
        return;
    }
    
    // Verify the index belongs to the proxy model - this is critical to prevent the assertion
    const QAbstractItemModel *indexModel = proxyIndex.model();
#ifdef QT_DEBUG
    if (indexModel != m_FilesProxyModel) {
        qDebug() << "Warning: Selection index from wrong model. Expected:" << m_FilesProxyModel << "Got:" << indexModel;
        return;
    }
#else
    if (!indexModel || indexModel != m_FilesProxyModel) {
        return;
    }
#endif
    
    // Additional safety check: verify the proxy model is still valid
    if (!m_FilesProxyModel->sourceModel() || m_FilesProxyModel->sourceModel() != m_ModelOpenFiles) {
#ifdef QT_DEBUG
        qDebug() << "Warning: Proxy model source mismatch";
#endif
        return;
    }
    
    auto sourceIndex = m_FilesProxyModel->mapToSource(proxyIndex);
    if (sourceIndex.isValid() && sourceIndex.model() == m_ModelOpenFiles) {
        const QString path = m_ModelOpenFiles->data(sourceIndex, Qt::UserRole + 1).toString();
        if (!path.isEmpty()) {
            m_TabEditors->setCurrentIndex(findTabIndex(path));
        }
    }
}

void MainWindow::handleFilesSearchChanged(const QString &text)
{
    m_FilesProxyModel->setFilterFixedString(text);
}

void MainWindow::handleProjectsSearchChanged(const QString &text)
{
    for (int i = 0; i < m_ProjectsTree->topLevelItemCount(); ++i) {
        filterProjectTreeItems(m_ProjectsTree->topLevelItem(i), text);
    }
}

void MainWindow::filterProjectTreeItems(QTreeWidgetItem *item, const QString &filter)
{
    if (!item) {
        return;
    }
    
    const int expandedRole = Qt::UserRole + 3;
    if (item->childCount() && !filter.isEmpty() && !item->data(0, expandedRole).isValid()) {
        item->setData(0, expandedRole, item->isExpanded());
    }
    bool match = false;
    for (int i = 0; i < item->childCount(); ++i) {
        auto child = item->child(i);
        filterProjectTreeItems(child, filter);
        match |= !child->isHidden();
    }
    item->setHidden(!match && !item->text(0).contains(filter, Qt::CaseInsensitive));
    if (filter.isEmpty() && item->data(0, expandedRole).isValid()) {
        item->setExpanded(item->data(0, expandedRole).toBool());
        item->setData(0, expandedRole, QVariant());
    } else if (match && !filter.isEmpty()) {
        item->setExpanded(true);
    }
}

void MainWindow::refreshBuildOutput(const QString &folder, const QString &output)
{
    QTreeWidgetItem *focus = nullptr;
    for (int i = 0; i < m_ProjectsTree->topLevelItemCount(); ++i) {
        auto root = m_ProjectsTree->topLevelItem(i);
        if (folder != root->data(0, Qt::UserRole + 2).toString()) {
            continue;
        }
        reloadChildren(root);
        const auto path = QDir(folder).relativeFilePath(output);
        if (QDir::isAbsolutePath(path) || path.startsWith("../")) {
            break;
        }
        auto item = root;
        for (const auto &part : path.split('/')) {
            QTreeWidgetItem *next = nullptr;
            for (int j = 0; j < item->childCount(); ++j) {
                if (item->child(j)->text(0) == part) {
                    next = item->child(j);
                    break;
                }
            }
            if (!next) {
                break;
            }
            item = next;
        }
        if (item->data(0, Qt::UserRole + 1).toInt() == File
                && QFileInfo(item->data(0, Qt::UserRole + 2).toString()) == QFileInfo(output)) {
            focus = item;
        }
        break;
    }
    if (focus) {
        auto parent = focus->parent();
        while (parent) {
            if (!parent->isExpanded()) {
                m_ProjectsTree->expandItem(parent);
            }
            parent = parent->parent();
        }
        m_ProjectsTree->scrollToItem(focus);
        m_ProjectsTree->setCurrentItem(focus);
    }
}

void MainWindow::refreshSignedFile(const QString &apk)
{
    // The signer overwrites the input. Reload its directory and reselect
    // that exact APK, even if the selection changed while signing.
    for (QTreeWidgetItemIterator it(m_ProjectsTree); *it; ++it) {
        auto item = *it;
        if (item->parent() && item->data(0, Qt::UserRole + 2).toString() == apk) {
            auto parent = item->parent();
            reloadChildren(parent);
            for (int i = 0; i < parent->childCount(); ++i) {
                auto child = parent->child(i);
                if (child->data(0, Qt::UserRole + 2).toString() == apk) {
                    m_ProjectsTree->setCurrentItem(child);
                    m_ProjectsTree->scrollToItem(child);
                    break;
                }
            }
            return;
        }
    }
}

void MainWindow::handleTabChanged(const int index)
{
#ifdef QT_DEBUG
    qDebug() << "User changed current tab" << index;
#endif
    auto widget = m_SplitActive && m_Split ? m_Split : m_TabEditors->currentWidget();
    auto edit = activeEditor();
    for (auto action : std::as_const(m_TextActions)) {
        action->setEnabled(edit);
    }
    m_ClearSplit->setEnabled(m_Split);
    refreshOutline();
    auto hex = qobject_cast<HexEdit *>(widget);
    const QString path = editorPath(widget);
    QSignalBlocker blocker(m_ListOpenFiles->selectionModel());
    for (int i = 0; i < m_ModelOpenFiles->rowCount(); ++i) {
        const auto source = m_ModelOpenFiles->index(i, 0);
        if (source.data(Qt::UserRole + 1).toString() == path) {
            m_ListOpenFiles->setCurrentIndex(m_FilesProxyModel->mapFromSource(source));
            break;
        }
    }
    m_ActionClose->setEnabled(index >= 0);
    m_ActionCloseAll->setEnabled(index >= 0);
    m_ActionCopy->setEnabled(false);
    m_ActionCut->setEnabled(false);
    m_ActionPaste->setEnabled(false);
    m_ActionRedo->setEnabled(false);
    m_ActionUndo->setEnabled(false);
    m_ActionFind->setEnabled(edit);
    m_ActionReplace->setEnabled(edit);
    m_ActionSave->setEnabled(edit || hex);
    updateSaveAll();
    m_ActionGoto->setEnabled(edit);
    updateFileLocation(path);
    updateWindowTitle();
    const bool smali = edit && path.endsWith(".smali", Qt::CaseInsensitive);
    updateSmaliOverview();
    for (auto action : m_SmaliActions) {
        action->setEnabled(smali);
    }
    for (auto conn: m_EditorConnections) {
        disconnect(conn);
    }
    m_EditorConnections.clear();
    if (edit) {
        m_EditorConnections << connect(edit, &QPlainTextEdit::copyAvailable, m_ActionCopy, &QAction::setEnabled);
        m_EditorConnections << connect(edit, &QPlainTextEdit::copyAvailable, m_ActionCut, &QAction::setEnabled);
        m_EditorConnections << connect(edit, &QPlainTextEdit::redoAvailable, m_ActionRedo, &QAction::setEnabled);
        m_EditorConnections << connect(edit, &QPlainTextEdit::undoAvailable, m_ActionUndo, &QAction::setEnabled);
        m_EditorConnections << connect(edit, &QPlainTextEdit::cursorPositionChanged, this, &MainWindow::handleCursorPositionChanged);
        bool selected = !edit->textCursor().selection().isEmpty();
        m_ActionCut->setEnabled(selected);
        m_ActionCopy->setEnabled(selected);
        m_ActionPaste->setEnabled(edit->canPaste());
        m_ActionRedo->setEnabled(edit->document()->isRedoAvailable());
        m_ActionUndo->setEnabled(edit->document()->isUndoAvailable());
    }
    if (m_FindReplaceDialog) {
        m_FindReplaceDialog->setTextEdit(edit);
    }
    handleCursorPositionChanged();
}

void MainWindow::handleTabCloseRequested(const int index)
{
    if (confirmClose(index)) {
        removeTab(index);
    }
}

bool MainWindow::tabModified(QWidget *widget)
{
    if (auto edit = qobject_cast<SourceCodeEdit *>(widget)) {
        return edit->document()->isModified();
    }
    auto hex = qobject_cast<HexEdit *>(widget);
    return hex && hex->isModified();
}

bool MainWindow::confirmClose(int index)
{
    auto widget = m_TabEditors->widget(index);
    if (!widget) {
        return false;
    }
    if (!tabModified(widget)) {
        return true;
    }
    const auto answer = QMessageBox::warning(this, tr("Unsaved changes"),
        tr("Save changes to %1?").arg(m_TabEditors->tabToolTip(index)),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    return answer == QMessageBox::Discard || (answer == QMessageBox::Save && saveTab(index));
}

void MainWindow::updateSaveAll()
{
    bool writable = false;
    for (int i = 0; i < m_TabEditors->count(); ++i) {
        auto widget = m_TabEditors->widget(i);
        if (qobject_cast<SourceCodeEdit *>(widget) || qobject_cast<HexEdit *>(widget)) {
            writable = true;
            break;
        }
    }
    m_ActionSaveAll->setEnabled(writable);
}

void MainWindow::removeTab(int index)
{
    auto widget = m_TabEditors->widget(index);
    const QString path = m_TabEditors->tabToolTip(index);
    if (m_Split && m_Split->source() == widget) {
        closeSplit();
    }
    if (auto edit = qobject_cast<SourceCodeEdit *>(widget)) {
        disconnect(edit, nullptr, this, nullptr);
    }
    if (m_FileWatcher.files().contains(path)) {
        m_FileWatcher.removePath(path);
    }
    m_DiskState.remove(path);
    const auto directory = QFileInfo(path).absolutePath();
    if (m_FileWatcher.directories().contains(directory)
            && std::none_of(m_DiskState.keyBegin(), m_DiskState.keyEnd(), [&directory](const QString &file) {
                return QFileInfo(file).absolutePath() == directory;
            })) {
        m_FileWatcher.removePath(directory);
    }
    m_IgnoredState.remove(path);
    scheduleProblems();
    QSignalBlocker blocker(m_ListOpenFiles->selectionModel());
    for (int i = 0; i < m_ModelOpenFiles->rowCount(); ++i) {
        if (m_ModelOpenFiles->index(i, 0).data(Qt::UserRole + 1).toString() == path) {
            m_ModelOpenFiles->removeRow(i);
            break;
        }
    }
    if (auto edit = qobject_cast<SourceCodeEdit *>(widget)) {
        m_JumpHistory.removeIf([edit](const QTextCursor &cursor) {
            return cursor.document() == edit->document();
        });
        m_ActionBack->setEnabled(!m_JumpHistory.isEmpty());
    }
    if (path.endsWith(".smali", Qt::CaseInsensitive) && (tabModified(widget) || m_OverviewDirty)) {
        invalidateOverview();
    }
    m_TabEditors->removeTab(index);
    widget->deleteLater();
    updateSaveAll();
    if (m_TabEditors->count() == 0) {
        m_CentralStack->setCurrentIndex(0);
        // Clear search boxes when all tabs are closed
        if (m_SearchFiles) {
            m_SearchFiles->clear();
        }
        if (m_SearchProjects) {
            m_SearchProjects->clear();
        }
    }
}

void MainWindow::handleTreeContextMenu(const QPoint &point)
{
    QMenu menu(this);
    auto item = m_ProjectsTree->itemAt(point);
    if (item) {
        const int type = item->data(0, Qt::UserRole + 1).toInt();
        const QString path = item->data(0, Qt::UserRole + 2).toString();
#ifdef QT_DEBUG
        qDebug() << "Context menu requested for" << item->text(0) << "at" << point;
#endif
        projectFileActions(menu, path, type);
        if (type == File) {
            auto open = menu.addAction(Studio::icon("file_open"), tr("Open"));
            connect(open, &QAction::triggered, [=] {
                openFile(path);
            });
        }
#ifdef Q_OS_WIN
        auto openin = menu.addAction(Studio::icon("folder_open"), tr("Open in Explorer"));
        connect(openin, &QAction::triggered, [=] {
            QStringList args;
            if (type == File) {
                args << QLatin1String("/select,");
            }
            args << QDir::toNativeSeparators(path);
            QProcess::startDetached("explorer.exe", args);
        });
#elif defined(Q_OS_MACOS)
        auto openin = menu.addAction(Studio::icon("folder_open"), tr("Open in Finder"));
        connect(openin, &QAction::triggered, [=] {
            QStringList args;
            args << "-e" << QString("tell application \"Finder\" to reveal POSIX file \"%1\"").arg(path);
            QProcess::execute("/usr/bin/osascript", args);
            args.clear();
            args << "-e" << "tell application \"Finder\" to activate";
            QProcess::execute("/usr/bin/osascript", args);
        });
#else
        auto openin = menu.addAction(Studio::icon("folder_open"), tr("Open in Files"));
        connect(openin, &QAction::triggered, [=] {
            QProcess::startDetached("xdg-open", QStringList() << path);
        });
#endif
        menu.addSeparator();
        m_ProjectsTree->setCurrentItem(item);
        updateBuildActions();
        menu.addAction(m_ActionBuild);
        menu.addAction(m_ActionDeploy);
        menu.addAction(m_ActionLauncher);
        if (!selectedApk().isEmpty()) {
            menu.addSeparator();
            menu.addAction(m_ActionInstall);
            menu.addAction(m_ActionSign);
        }
        menu.addSeparator();
        if (type != File) {
            auto refresh = menu.addAction(Studio::icon("refresh"), tr("Refresh"));
            connect(refresh, &QAction::triggered, [=] {
                reloadChildren(item);
                invalidateOverview();
                updateBuildActions();
            });
        }
    } else {
        menu.addAction(m_ActionApk);
        menu.addAction(m_ActionFolder);
        menu.addSeparator();
    }
    auto collapse = menu.addAction(Studio::icon("unfold_less"), tr("Collapse All"));
    if (m_ProjectsTree->topLevelItemCount() == 0) {
        collapse->setEnabled(false);
    } else {
        connect(collapse, &QAction::triggered, m_ProjectsTree, &QTreeWidget::collapseAll);
    }
    menu.exec(m_ProjectsTree->mapToGlobal(point));
}

void MainWindow::handleTreeActivated(const QModelIndex &index)
{
    const int type = index.data(Qt::UserRole + 1).toInt();
    const QString path = index.data(Qt::UserRole + 2).toString();
#ifdef QT_DEBUG
    qDebug() << "User activated" << path;
#endif
    switch (type) {
    case Project:
    case Folder:
        break;
    case File:
        openFile(path);
        break;
    }
}

void MainWindow::handleTreeSelectionChanged(const QItemSelection &selected, const QItemSelection &deselected)
{
    Q_UNUSED(selected)
    Q_UNUSED(deselected)
    const bool apk = !selectedApk().isEmpty();
    m_ActionInstall->setEnabled(apk);
    m_ActionSign->setEnabled(apk);
}

void MainWindow::openFile(const QString &path)
{
#ifdef QT_DEBUG
    qDebug() << "Opening" << path;
#endif
    if (m_SplitActive) {
        m_SplitActive = false;
        handleTabChanged(m_TabEditors->currentIndex());
    }
    if (auto editor = findTabWidget(path)) {
        m_TabEditors->setCurrentWidget(editor);
        editor->setFocus();
        return;
    }
    const QFileInfo info(path);
    QWidget *widget = nullptr;
    const auto tryOpen = [&](auto *view) {
        if (view->open(path)) {
            widget = view;
        } else {
            delete view;
        }
    };
    static const QStringList images{"gif", "jpeg", "jpg", "png"};
    if (!info.isFile()) {
        QMessageBox::warning(this, tr("Open file"), tr("File not found: %1").arg(path));
        return;
    }
    if (images.contains(info.suffix().toLower())) {
        tryOpen(new ImageViewerWidget(this));
    } else if (SourceCodeEdit::isTextFile(path)) {
        auto editor = new SourceCodeEdit(this);
        tryOpen(editor);
        if (widget && path.endsWith(".smali", Qt::CaseInsensitive)) {
            if (!m_Overview.root.isEmpty() && m_Overview.root == projectForFile(path)) {
                m_Overview.openSources.insert(info.absoluteFilePath(), editor->toPlainText());
            }
            connect(editor, &SourceCodeEdit::referencesRequested, this, [this](const QString &symbol) {
                navigateSmali(Smali::Lookup::References, symbol);
            });
            connect(editor->document(), &QTextDocument::contentsChange, this, [this](int, int removed, int added) {
                if (removed || added) {
                    invalidateOverview(true);
                }
            });
            editor->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(editor, &QWidget::customContextMenuRequested, this, [this, editor](const QPoint &point) {
                const auto selected = editor->textCursor();
                const auto clicked = editor->cursorForPosition(point);
                if (!selected.hasSelection() || clicked.position() < selected.selectionStart()
                        || clicked.position() >= selected.selectionEnd()) {
                    editor->setTextCursor(clicked);
                }
                auto menu = editor->createStandardContextMenu();
                menu->addSeparator();
                menu->addAction(m_ActionBack);
                menu->addActions(m_SmaliActions);
                menu->exec(editor->viewport()->mapToGlobal(point));
                delete menu;
            });
        }
    } else {
        tryOpen(new HexEdit(this));
    }
    if (!widget) {
        QMessageBox::warning(this, tr("Open file"), tr("Could not open %1.").arg(path));
        return;
    }
    watchFile(path);
    scheduleProblems();
    if (auto edit = qobject_cast<SourceCodeEdit *>(widget)) {
        connect(edit, &SourceCodeEdit::structureChanged, this, [this, edit] {
            if (activeEditor() && activeEditor()->source() == edit) {
                refreshOutline();
            }
        });
        connect(edit, &QPlainTextEdit::textChanged, this, &MainWindow::scheduleProblems);
    }
    const QIcon icon = Studio::fileIcon(info);
    auto item = new QStandardItem(icon, info.fileName());
    item->setData(path, Qt::UserRole + 1);
    item->setToolTip(QDir::toNativeSeparators(path));
    
    QSignalBlocker blocker(m_ListOpenFiles->selectionModel());
    m_ModelOpenFiles->appendRow(item);
    const int i = m_TabEditors->addTab(widget, icon, info.fileName().replace("&", "&&"));
    m_TabEditors->setCurrentIndex(i);
    m_TabEditors->setTabToolTip(i, path);
    if (m_CentralStack->currentIndex() != 1) {
        m_CentralStack->setCurrentIndex(1);
    }
    widget->setFocus();
    const auto markChanged = [this, widget, item, name = info.fileName()](bool modified) {
        const int tab = m_TabEditors->indexOf(widget);
        if (tab >= 0) {
            QString title = modified ? name + " *" : name;
            item->setText(title);
            m_TabEditors->setTabText(tab, title.replace("&", "&&"));
        }
    };
    if (auto edit = qobject_cast<SourceCodeEdit *>(widget)) {
        connect(edit->document(), &QTextDocument::modificationChanged, this, markChanged);
    } else if (auto hex = widget->findChild<QHexView *>()) {
        connect(hex, &QHexView::modifiedChanged, this, markChanged);
    }
    m_ActionClose->setEnabled(true);
    m_ActionCloseAll->setEnabled(true);
}

void MainWindow::openFindReplaceDialog(QPlainTextEdit *edit, const bool replace)
{
    if (!edit) {
        return;
    }
    if (m_FindReplaceDialog && m_FindReplaceDialog->isReplaceMode() != replace) {
        m_FindReplaceDialog->close();
    }
    if (!m_FindReplaceDialog) {
        m_FindReplaceDialog = new FindReplaceDialog(replace, this);
        connect(m_FindReplaceDialog, &QDialog::finished, this, [this] {
            m_FindReplaceDialog->deleteLater();
            m_FindReplaceDialog = nullptr;
        });
    }
    m_FindReplaceDialog->setTextEdit(edit);
    m_FindReplaceDialog->show();
    m_FindReplaceDialog->raise();
    m_FindReplaceDialog->activateWindow();
}

void MainWindow::openProject(const QString &path, const bool last)
{
    const QString folder = QFileInfo(path).absoluteFilePath();
    // Clear search boxes when opening a new project
    if (m_SearchFiles) {
        m_SearchFiles->clear();
    }
    if (m_SearchProjects) {
        m_SearchProjects->clear();
    }
    
    QSettings settings;
    settings.setValue("open_project", folder);
    auto recent = settings.value("recent_projects").toStringList();
    recent.removeAll(folder);
    recent.prepend(folder);
    settings.setValue("recent_projects", recent.mid(0, 6));
    refreshRecent();
    if (!last) {
        m_DockProject->show();
        m_DockProject->raise();
    }
    QTreeWidgetItem *item = nullptr;
    for (int i = 0; i < m_ProjectsTree->topLevelItemCount(); ++i) {
        if (m_ProjectsTree->topLevelItem(i)->data(0, Qt::UserRole + 2).toString() == folder) {
            item = m_ProjectsTree->topLevelItem(i);
            break;
        }
    }
    if (!item) {
        item = new QTreeWidgetItem;
        item->setData(0, Qt::UserRole + 1, Project);
        item->setData(0, Qt::UserRole + 2, folder);
        item->setIcon(0, Studio::icon("deployed_code"));
        item->setText(0, QFileInfo(folder).fileName());
        item->setToolTip(0, QDir::toNativeSeparators(folder));
        m_ProjectsTree->insertTopLevelItem(0, item);
    }
    const auto launchers = Manifest::launchers(manifestText(folder));
    QStringList details{QDir::toNativeSeparators(folder)};
    for (const auto &launcher : launchers) {
        details << tr("Launcher: %1").arg(launcher.target);
    }
    item->setToolTip(0, details.join('\n'));
    reloadChildren(item);
    invalidateOverview();
    m_ActionFindInFiles->setEnabled(true);
    m_ProjectsTree->expandItem(item);
    m_ProjectsTree->setCurrentItem(item);
    if (!canBuildProject(folder)) {
        statusBar()->showMessage(tr("Folder opened for editing. Building requires apktool.yml in the project root."), 8000);
    } else {
        statusBar()->clearMessage();
    }
    QDir dir(folder);
    if (!last) {
        const QString manifest = dir.filePath("AndroidManifest.xml");
        if (QFile::exists(manifest)) {
            openFile(manifest);
        }
    }
    if (auto editor = m_TabEditors->currentWidget()) {
        updateFileLocation(editorPath(editor));
    }
    updateWindowTitle();
}

void MainWindow::reloadChildren(QTreeWidgetItem *item)
{
    qDeleteAll(item->takeChildren());
    QDir dir(item->data(0, Qt::UserRole + 2).toString());
    const QFileInfo directory(dir.absolutePath());
    if (item->parent() && (directory.isSymLink() || directory.isJunction())) {
        return;
    }
    if (dir.exists()) {
        QFileInfoList files = dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDir::DirsFirst);
        foreach (auto info, files) {
            if (info.fileName() == ".git") {
                continue;
            }
            QTreeWidgetItem *child = new QTreeWidgetItem(item);
            child->setData(0, Qt::UserRole + 1, info.isDir() ? Folder : File);
            child->setData(0, Qt::UserRole + 2, info.absoluteFilePath());
            child->setIcon(0, Studio::fileIcon(info));
            child->setText(0, info.fileName());
            const QString tooltip = QString("%1 - %2")
                    .arg(QDir::toNativeSeparators(info.filePath()))
                    .arg(QLocale::system().formattedDataSize(info.size(), 2, QLocale::DataSizeTraditionalFormat));
            child->setToolTip(0, tooltip);
            if (info.isDir()) {
                reloadChildren(child);
            }
        }
    }
}

bool MainWindow::saveTab(int i)
{
    auto widget = m_TabEditors->widget(i);
    auto edit = qobject_cast<SourceCodeEdit *>(widget);
    auto hex = qobject_cast<HexEdit *>(widget);
    const auto path = m_TabEditors->tabToolTip(i);
    if (!canOverwrite(path)) {
        return false;
    }
    if ((edit && !edit->save()) || (hex && !hex->save())) {
        QMessageBox::warning(this, tr("Save failed"),
            tr("Could not save %1. Your changes are still open.").arg(m_TabEditors->tabToolTip(i)));
        return false;
    }
    watchFile(path);
    return true;
}

void MainWindow::updateFileLocation(const QString &path)
{
    const auto project = path.isEmpty() ? QString() : projectForFile(path);
    m_ActionReveal->setEnabled(!project.isEmpty());
    QString trail = project.isEmpty() ? QFileInfo(path).fileName()
        : QFileInfo(project).fileName() + '/' + QDir(project).relativeFilePath(path);
    m_Breadcrumb->setText(trail.replace("/", "  \u203a  "));
    m_Breadcrumb->setToolTip(QDir::toNativeSeparators(path));
}

void MainWindow::updateWindowTitle()
{
    QStringList title;
    if (auto editor = m_TabEditors->currentWidget()) {
        title << QFileInfo(editorPath(editor)).fileName();
    }
    if (!activeProjectFolder().isEmpty()) {
        title << QFileInfo(activeProjectFolder()).fileName();
    }
    title << tr("APK Studio");
    setWindowTitle(title.join(" - "));
}

#ifdef Q_OS_LINUX
void MainWindow::checkAndInstallDesktopFile()
{
    QString applicationsDir = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    if (applicationsDir.isEmpty()) {
        // Fallback to ~/.local/share/applications
        applicationsDir = QStandardPaths::writableLocation(QStandardPaths::HomeLocation) + "/.local/share/applications";
    }
    
    QString desktopFilePath = applicationsDir + "/apkstudio.desktop";
    QFileInfo desktopFileInfo(desktopFilePath);
    
    // Check if .desktop file already exists
    if (desktopFileInfo.exists()) {
        return; // Already installed
    }
    
    // Ask user for confirmation
    QMessageBox msgBox(this);
    msgBox.setWindowTitle(tr("Install desktop entry"));
    msgBox.setText(tr("Would you like to install a desktop entry for APK Studio?\n\nThis will allow you to launch APK Studio from your application menu."));
    msgBox.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    msgBox.setDefaultButton(QMessageBox::Yes);
    msgBox.setIcon(QMessageBox::Question);
    
    if (msgBox.exec() != QMessageBox::Yes) {
        return; // User declined
    }
    
    // Get the executable path
    // Check if running from AppImage - if so, use the AppImage file path
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    QString executablePath;
    QString appImagePath = env.value("APPIMAGE");
    
    if (!appImagePath.isEmpty() && QFile::exists(appImagePath)) {
        // Running from AppImage - use the AppImage file itself
        executablePath = appImagePath;
    } else {
        // Not running from AppImage - use the regular executable path
        executablePath = QApplication::applicationFilePath();
        QFileInfo exeInfo(executablePath);
        if (!exeInfo.exists()) {
            // If the executable path doesn't exist (e.g., running from build directory),
            // try to use argv[0] or a generic command
            executablePath = "apkstudio";
        } else {
            executablePath = exeInfo.absoluteFilePath();
        }
    }
    
    // Extract icon from bundled resources and save it to a location the desktop file can use
    QString iconPath = "apkstudio"; // Fallback to generic name
    
    // Try to extract icon from bundled resources
    QPixmap iconPixmap(":/images/icon.png");
    if (!iconPixmap.isNull()) {
        // Save icon to ~/.local/share/icons/apkstudio.png
        QString iconsDir = QStandardPaths::writableLocation(QStandardPaths::HomeLocation) + "/.local/share/icons";
        QDir iconsDirObj;
        if (iconsDirObj.mkpath(iconsDir)) {
            QString iconFilePath = iconsDir + "/apkstudio.png";
            if (iconPixmap.save(iconFilePath, "PNG")) {
                iconPath = iconFilePath;
            } else {
                // Fallback: try ~/.local/share/apkstudio/icon.png
                QString appDataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
                if (appDataDir.isEmpty()) {
                    appDataDir = QStandardPaths::writableLocation(QStandardPaths::HomeLocation) + "/.apkstudio";
                }
                if (iconsDirObj.mkpath(appDataDir)) {
                    iconFilePath = appDataDir + "/icon.png";
                    if (iconPixmap.save(iconFilePath, "PNG")) {
                        iconPath = iconFilePath;
                    }
                }
            }
        }
    }
    
    // If icon extraction failed, try to find it relative to executable (for non-AppImage installations)
    QFileInfo exeInfo(executablePath);
    if (iconPath == "apkstudio" && exeInfo.exists() && appImagePath.isEmpty()) {
        QString exeDir = exeInfo.absolutePath();
        QFileInfo iconInfo(exeDir + "/../share/pixmaps/apkstudio.png");
        if (iconInfo.exists()) {
            iconPath = iconInfo.absoluteFilePath();
        } else {
            // Try relative to executable
            iconInfo.setFile(exeDir + "/../share/apkstudio/icon.png");
            if (iconInfo.exists()) {
                iconPath = iconInfo.absoluteFilePath();
            }
        }
    }
    
    // Create the applications directory if it doesn't exist
    QDir dir;
    if (!dir.mkpath(applicationsDir)) {
        QMessageBox::warning(this, tr("Error"), 
                            tr("Failed to create applications directory:\n%1").arg(applicationsDir));
        return;
    }
    
    // Create the .desktop file content
    QFile desktopFile(desktopFilePath);
    if (!desktopFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, tr("Error"), 
                            tr("Failed to create desktop file:\n%1").arg(desktopFilePath));
        return;
    }
    
    QTextStream out(&desktopFile);
    out << "[Desktop Entry]\n";
    out << "Type=Application\n";
    out << "Name=APK Studio\n";
    out << "Name[en]=APK Studio\n";
    out << "Comment=Android APK reverse engineering tool\n";
    out << "Comment[en]=Android APK reverse engineering tool\n";
    // Escape the executable path if it contains spaces
    QString escapedExecPath = executablePath;
    if (executablePath.contains(" ")) {
        escapedExecPath = "\"" + executablePath + "\"";
    }
    out << "Exec=" << escapedExecPath << " %F\n";
    out << "Icon=" << iconPath << "\n";
    out << "Terminal=false\n";
    out << "Categories=Development;Utility;\n";
    out << "StartupNotify=true\n";
    out << "StartupWMClass=apkstudio\n";
    desktopFile.close();
    
    // Set appropriate permissions (readable by user, group, and others)
    desktopFile.setPermissions(QFile::ReadUser | QFile::WriteUser | 
                               QFile::ReadGroup | QFile::ReadOther);
    
    // Update desktop database to make it appear in Ubuntu launcher (async using worker)
    QThread *thread = new QThread(this);
    DesktopDatabaseUpdateWorker *worker = new DesktopDatabaseUpdateWorker(applicationsDir);
    worker->moveToThread(thread);
    
    connect(thread, &QThread::started, worker, &DesktopDatabaseUpdateWorker::updateDatabase);
    connect(worker, &DesktopDatabaseUpdateWorker::finished, thread, &QThread::quit);
    connect(worker, &DesktopDatabaseUpdateWorker::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    // Note: We don't show error messages for database update failures as they're not critical
    thread->start();
}
#endif

QWidget* MainWindow::findTabWidget(const QString& path)
{
    int index = findTabIndex(path);
    if (index >= 0) {
        return m_TabEditors->widget(index);
    }
    return nullptr;
}

MainWindow::~MainWindow()
{
    // Native window teardown can emit dock visibility signals after the
    // future watchers have been destroyed.
    disconnect(m_DockProblems, nullptr, this, nullptr);
    disconnect(qApp, nullptr, this, nullptr);
    m_ProblemJob.cancel();
    m_OverviewJob.cancel();
    if (m_Split) {
        delete m_Split->parentWidget();
        m_Split = nullptr;
    }
}
