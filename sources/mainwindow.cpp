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
#include "settingsdialog.h"
#include "signingconfigdialog.h"
#include "sourcecodeedit.h"
#include "smalinavigationdialog.h"

#define COLOR_CODE 0x2ad2c9
#define COLOR_COMMAND 0xd0d2d3
#define COLOR_OUTPUT 0xffffff
#define COLOR_ERROR 0xfb0a2a

#define CODE_RESTART 60600

#define URL_CONTRIBUTE "https://github.com/vaibhavpandeyvpz/apkstudio"
#define URL_DOCUMENTATION "https://vaibhavpandey.com/apkstudio/"
#define URL_ISSUES URL_CONTRIBUTE "/issues"
#define URL_THANKS "https://forum.xda-developers.com/showthread.php?t=2493107"

#define WINDOW_WIDTH 800
#define WINDOW_HEIGHT 600

MainWindow::MainWindow(const QMap<QString, QString> &versions, QWidget *parent)
    : QMainWindow(parent), m_FindReplaceDialog(nullptr), m_FindInFilesDialog(nullptr), m_UpdatedVersions(versions)
{
    addDockWidget(Qt::LeftDockWidgetArea, m_DockProject = buildProjectsDock());
    addDockWidget(Qt::LeftDockWidgetArea, m_DockFiles = buildFilesDock());
    addDockWidget(Qt::BottomDockWidgetArea, m_DockConsole = buildConsoleDock());
    addToolBar(Qt::LeftToolBarArea, m_MainToolBar = buildMainToolBar());
    // Install event filter to sync menu action when toolbar is hidden/shown via context menu
    m_MainToolBar->installEventFilter(this);
    setCentralWidget(buildCentralWidget());
    m_ToolUpdates = new ToolUpdates(this);
    auto updateTimer = new QTimer(this);
    const auto check = [this] { m_ToolUpdates->check(m_UpdatedVersions, false); };
    connect(updateTimer, &QTimer::timeout, this, check);
    updateTimer->start(60 * 60 * 1000);
    QTimer::singleShot(3000, this, check);
    setMenuBar(buildMenuBar());
    setMinimumSize(WINDOW_WIDTH, WINDOW_HEIGHT);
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
    if (state.isValid()) {
        restoreState(state.toByteArray());
    }
    m_ActionViewProject->setChecked(m_DockProject->isVisible());
    m_ActionViewFiles->setChecked(m_DockFiles->isVisible());
    m_ActionViewConsole->setChecked(m_DockConsole->isVisible());
    m_ActionViewToolBar->setChecked(m_MainToolBar->isVisible());
    
    // Ensure main window gets focus instead of search boxes
    setFocus();
    
#ifdef Q_OS_LINUX
    // Check and install desktop file on Linux (after window is shown)
    QTimer::singleShot(500, this, &MainWindow::checkAndInstallDesktopFile);
#endif
    
    QTimer::singleShot(500, this, [this, versions] {
        QSettings settings;
        const QStringList files = settings.value("open_files").toStringList();
        foreach (const QString &file, files) {
            if (QFile::exists(file)) {
                openFile(file);
            }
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

QWidget *MainWindow::buildCentralWidget()
{
    m_CentralStack = new QStackedWidget(this);
    auto empty = new QLabel(m_CentralStack);
    empty->setAlignment(Qt::AlignCenter);
    empty->setMargin(32);
    empty->setStyleSheet("QLabel { color: rgba(0, 0, 0, 50%) }");
    empty->setText(tr("<h1>%1</h1><p>%2</p>")
                .arg("No files open.")
                .arg("You need to decompile an APK first or open an already decompiled folder. Once done, click on any file in the tree on the left to view/edit it."));
    empty->setWordWrap(true);
    m_CentralStack->addWidget(empty);
    m_CentralStack->addWidget(m_TabEditors = new QTabWidget(this));
    connect(m_TabEditors, &QTabWidget::currentChanged, this, &MainWindow::handleTabChanged);
    connect(m_TabEditors, &QTabWidget::tabCloseRequested, this, &MainWindow::handleTabCloseRequested);
    m_TabEditors->setTabsClosable(true);
    m_CentralStack->setCurrentIndex(0);
    return m_CentralStack;
}

QDockWidget *MainWindow::buildConsoleDock()
{
    auto dock = new QDockWidget(tr("Console"), this);
    QFont font;
#ifdef Q_OS_WIN
    font.setFamily("Courier New");
#elif defined(Q_OS_MACOS)
    font.setFamily("Monaco");
#else
    font.setFamily("Ubuntu Mono");
#endif
    font.setFixedPitch(true);
    font.setPointSize(10);
    font.setStyleHint(QFont::Monospace);
    QFontMetrics metrics(font);
    QPalette palette;
    palette.setColor(QPalette::Active, QPalette::Base, QColor("#000000"));
    palette.setColor(QPalette::Inactive, QPalette::Base, QColor("#111111"));
    m_EditConsole = new QTextEdit(this);
    m_EditConsole->setFont(font);
    m_EditConsole->setFrameStyle(QFrame::NoFrame);
    m_EditConsole->setPalette(palette);
    m_EditConsole->setReadOnly(true);
    m_EditConsole->setTabStopDistance(4 * metrics.horizontalAdvance('8'));
    m_EditConsole->setWordWrapMode(QTextOption::NoWrap);
    connect(ProcessOutput::instance(), &ProcessOutput::commandFinished, this, &MainWindow::handleCommandFinished);
    connect(ProcessOutput::instance(), &ProcessOutput::commandStarting, this, &MainWindow::handleCommandStarting);
    setContentsMargins(2, 2, 2, 2);
    dock->setObjectName("ConsoleDock");
    dock->setWidget(m_EditConsole);
    return dock;
}

QDockWidget *MainWindow::buildFilesDock()
{
    auto dock = new QDockWidget(tr("Files"), this);
    auto widget = new QWidget(this);
    auto layout = new QVBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    
    m_SearchFiles = new QLineEdit(this);
    m_SearchFiles->setPlaceholderText(tr("Search in open files..."));
    m_SearchFiles->setClearButtonEnabled(true);
    connect(m_SearchFiles, &QLineEdit::textChanged, this, &MainWindow::handleFilesSearchChanged);
    layout->addWidget(m_SearchFiles);
    
    m_ListOpenFiles = new QListView(this);
    m_ListOpenFiles->setContextMenuPolicy(Qt::CustomContextMenu);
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
    
    widget->setLayout(layout);
    dock->setObjectName("FilesDock");
    dock->setWidget(widget);
    return dock;
}

QToolBar *MainWindow::buildMainToolBar()
{
    auto toolbar = new QToolBar(tr("Sidebar"), this);
    toolbar->addAction(QIcon(":/icons/icons8/icons8-android-os-48.png"), tr("Open APK"), this, &MainWindow::handleActionApk);
    toolbar->addAction(QIcon(":/icons/icons8/icons8-folder-48.png"), tr("Open folder"), this, &MainWindow::handleActionFolder);
    toolbar->addSeparator();
    toolbar->addAction(QIcon(":/icons/icons8/icons8-gear-48.png"), tr("Settings"), this, &MainWindow::handleActionSettings);
    auto empty = new QWidget(this);
    empty->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    toolbar->addWidget(empty);
    m_ActionBuild2 = toolbar->addAction(QIcon(":/icons/icons8/icons8-hammer-48.png"), tr("Project build"), this, &MainWindow::handleActionBuild);
    m_ActionBuild2->setEnabled(false);
    m_ActionInstall2 = toolbar->addAction(QIcon(":/icons/icons8/icons8-software-installer-48.png"), tr("Project install"), this, &MainWindow::handleActionInstall);
    m_ActionInstall2->setEnabled(false);
    toolbar->setIconSize(QSize(48, 48));
    toolbar->setMovable(false);
    toolbar->setObjectName("Toolbar");
    return toolbar;
}

QMenuBar *MainWindow::buildMenuBar()
{
    auto menubar = new QMenuBar(this);
    auto file = menubar->addMenu(tr("File"));
    auto open = file->addMenu(tr("Open"));
    open->addAction(tr("APK"), QKeySequence::New, this, &MainWindow::handleActionApk);
    open->addAction(tr("Folder"), QKeySequence::Open, this, &MainWindow::handleActionFolder);
    open->addAction(tr("Apktool project..."), this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Open Apktool project"),
            QSettings().value("open_project").toString(), tr("Apktool project (apktool.yml)"));
        if (!path.isEmpty()) {
            openProject(QFileInfo(path).absolutePath());
        }
    });
    open->addSeparator();
    open->addAction(tr("File"), this, &MainWindow::handleActionFile);
    file->addSeparator();
    m_ActionClose = file->addAction(tr("Close"), QKeySequence::Close, this, &MainWindow::handleActionClose);
    m_ActionClose->setEnabled(false);
    m_ActionCloseAll = file->addAction(tr("Close all"), this, &MainWindow::handleActionCloseAll);
    m_ActionCloseAll->setEnabled(false);
    file->addSeparator();
    m_ActionSave = file->addAction(tr("Save"), QKeySequence::Save, this, &MainWindow::handleActionSave);
    m_ActionSave->setEnabled(false);
    m_ActionSaveAll = file->addAction(tr("Save all"), this, &MainWindow::handleActionSaveAll);
    m_ActionSaveAll->setEnabled(false);
    file->addSeparator();
    file->addAction(tr("Quit"), QKeySequence::Quit, this, &MainWindow::handleActionQuit);
    auto edit = menubar->addMenu(tr("Edit"));
    m_ActionUndo = edit->addAction(tr("Undo"), QKeySequence::Undo, this, &MainWindow::handleActionUndo);
    m_ActionUndo->setEnabled(false);
    m_ActionRedo = edit->addAction(tr("Redo"), QKeySequence::Redo, this, &MainWindow::handleActionRedo);
    m_ActionRedo->setEnabled(false);
    edit->addSeparator();
    m_ActionCut = edit->addAction(tr("Cut"), QKeySequence::Cut, this, &MainWindow::handleActionCut);
    m_ActionCut->setEnabled(false);
    m_ActionCopy = edit->addAction(tr("Copy"), QKeySequence::Copy, this, &MainWindow::handleActionCopy);
    m_ActionCopy->setEnabled(false);
    m_ActionPaste = edit->addAction(tr("Paste"), QKeySequence::Paste, this, &MainWindow::handleActionPaste);
    m_ActionPaste->setEnabled(false);
    edit->addSeparator();
    m_ActionFind = edit->addAction(tr("Find"), QKeySequence::Find, this, &MainWindow::handleActionFind);
    m_ActionFind->setEnabled(false);
    m_ActionFindInFiles = edit->addAction(tr("Find in Files"), this, &MainWindow::handleActionFindInFiles);
    m_ActionReplace = edit->addAction(tr("Replace"), QKeySequence::Replace, this, &MainWindow::handleActionReplace);
    m_ActionReplace->setEnabled(false);
    m_ActionGoto = edit->addAction(tr("Go to"), this, &MainWindow::handleActionGoto);
    m_ActionGoto->setEnabled(false);
    m_ActionBack = edit->addAction(tr("Go back"), Qt::ALT | Qt::Key_Left, this, &MainWindow::goBack);
    m_ActionBack->setEnabled(false);
    const auto addNavigation = [&](const QString &label, QKeySequence key, Smali::Lookup lookup) {
        auto action = edit->addAction(label, key, this, [this, lookup] { navigateSmali(lookup); });
        action->setEnabled(false);
        m_SmaliActions << action;
    };
    auto complete = edit->addAction(tr("Complete Smali"), QKeySequence(Qt::CTRL | Qt::Key_Space), this, [this] {
        if (auto editor = qobject_cast<SourceCodeEdit *>(m_TabEditors->currentWidget())) {
            editor->setFocus();
            editor->completeSmali();
        }
    });
    complete->setEnabled(false);
    m_SmaliActions << complete;
    addNavigation(tr("Smali diagnostics..."), Qt::CTRL | Qt::SHIFT | Qt::Key_M, Smali::Lookup::Diagnostics);
    addNavigation(tr("Call hierarchy..."), Qt::CTRL | Qt::ALT | Qt::Key_H, Smali::Lookup::Calls);
    addNavigation(tr("Go to symbol..."), Qt::CTRL | Qt::SHIFT | Qt::Key_O, Smali::Lookup::Symbols);
    addNavigation(tr("Go to definition"), Qt::Key_F12, Smali::Lookup::Definition);
    addNavigation(tr("Find references"), Qt::SHIFT | Qt::Key_F12, Smali::Lookup::References);
    edit->addSeparator();
    edit->addAction(tr("Settings"), QKeySequence::Preferences, this, &MainWindow::handleActionSettings);
    auto view = menubar->addMenu(tr("View"));
    m_ActionViewProject = view->addAction(tr("Project"));
    m_ActionViewProject->setCheckable(true);
    connect(m_ActionViewProject, &QAction::toggled, m_DockProject, &QDockWidget::setVisible);
    connect(m_DockProject, &QDockWidget::visibilityChanged, [this](bool isVisible) {
        if (!(windowState() & Qt::WindowMinimized)) {
            m_ActionViewProject->setChecked(isVisible);
        }
    });
    m_ActionViewFiles = view->addAction(tr("Files"));
    m_ActionViewFiles->setCheckable(true);
    connect(m_ActionViewFiles, &QAction::toggled, m_DockFiles, &QDockWidget::setVisible);
    connect(m_DockFiles, &QDockWidget::visibilityChanged, [this](bool isVisible) {
        if (!(windowState() & Qt::WindowMinimized)) {
            m_ActionViewFiles->setChecked(isVisible);
        }
    });
    m_ActionViewConsole = view->addAction(tr("Console"));
    m_ActionViewConsole->setCheckable(true);
    connect(m_ActionViewConsole, &QAction::toggled, m_DockConsole, &QDockWidget::setVisible);
    connect(m_DockConsole, &QDockWidget::visibilityChanged, [this](bool isVisible) {
        if (!(windowState() & Qt::WindowMinimized)) {
            m_ActionViewConsole->setChecked(isVisible);
        }
    });
    view->addSeparator();
    m_ActionViewToolBar = view->addAction(tr("Sidebar"));
    m_ActionViewToolBar->setCheckable(true);
    connect(m_ActionViewToolBar, &QAction::toggled, m_MainToolBar, &QToolBar::setVisible);
    connect(m_MainToolBar, &QToolBar::visibilityChanged, [this](bool isVisible) {
        if (!(windowState() & Qt::WindowMinimized)) {
            m_ActionViewToolBar->setChecked(isVisible);
        }
    });
    auto project = menubar->addMenu(tr("Project"));
    m_ActionBuild1 = project->addAction(tr("Build"), this, &MainWindow::handleActionBuild);
    m_ActionBuild1->setEnabled(false);
    project->addSeparator();
    m_ActionSign = project->addAction(tr("Sign / export"), this, &MainWindow::handleActionSign);
    m_ActionSign->setEnabled(false);
    m_ActionInstall1 = project->addAction(tr("Install"), this, &MainWindow::handleActionInstall);
    m_ActionInstall1->setEnabled(false);
    project->addSeparator();
    project->addAction(tr("Install framework"), this, &MainWindow::handleActionInstallFramework);
    project->addAction(tr("Framework cache..."), this, [this] {
        FrameworkDialog(apktoolMajor(), this).exec();
    });
    auto help = menubar->addMenu(tr("Help"));
    help->addAction(tr("About"), this, &MainWindow::handleActionAbout);
    help->addAction(tr("Documentation"), this, &MainWindow::handleActionDocumentation);
    help->addAction(tr("Check for tool updates..."), this, [this] {
        statusBar()->showMessage(tr("Checking for tool updates..."), 4000);
        m_ToolUpdates->check(m_UpdatedVersions, true);
    });
    help->addSeparator();
    auto feedback = help->addMenu(tr("Feedback"));
    feedback->addAction(tr("Say Thanks"), this, &MainWindow::handleActionSayThanks);
    feedback->addAction(tr("Report Issues"), this, &MainWindow::handleActionReportIssues);
    help->addAction(tr("Contribute"), this, &MainWindow::handleActionContribute);
    return menubar;
}

QDockWidget *MainWindow::buildProjectsDock()
{
    auto dock = new QDockWidget(tr("Projects"), this);
    auto widget = new QWidget(this);
    auto layout = new QVBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    
    m_SearchProjects = new QLineEdit(this);
    m_SearchProjects->setPlaceholderText(tr("Search in project..."));
    m_SearchProjects->setClearButtonEnabled(true);
    connect(m_SearchProjects, &QLineEdit::textChanged, this, &MainWindow::handleProjectsSearchChanged);
    layout->addWidget(m_SearchProjects);
    
    m_ProjectsTree = new QTreeWidget(this);
    m_ProjectsTree->header()->hide();
    m_ProjectsTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_ProjectsTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_ProjectsTree->setMinimumWidth(240);
    m_ProjectsTree->setSelectionBehavior(QAbstractItemView::SelectItems);
    m_ProjectsTree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_ProjectsTree->setSortingEnabled(false);
    connect(m_ProjectsTree, &QTreeWidget::currentItemChanged, this, &MainWindow::updateBuildActions);
    connect(m_ProjectsTree, &QTreeWidget::customContextMenuRequested, this, &MainWindow::handleTreeContextMenu);
    connect(m_ProjectsTree, &QTreeWidget::doubleClicked, this, &MainWindow::handleTreeDoubleClicked);
    connect(m_ProjectsTree->selectionModel(), &QItemSelectionModel::selectionChanged, this, &MainWindow::handleTreeSelectionChanged);
    layout->addWidget(m_ProjectsTree);
    
    widget->setLayout(layout);
    dock->setObjectName("ProjectsDock");
    dock->setWidget(widget);
    return dock;
}

QStatusBar *MainWindow::buildStatusBar(const QMap<QString, QString> &versions)
{
    auto buildSeparator = [=] {
        auto frame = new QFrame(this);
        frame->setFrameStyle(QFrame::VLine);
        frame->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Expanding);
        return frame;
    };
    auto statusbar = new QStatusBar(this);
    statusbar->addPermanentWidget(new QLabel(tr("Java").append(": ").append(versions["java"]), this));
    statusbar->addPermanentWidget(buildSeparator());
    statusbar->addPermanentWidget(new QLabel(tr("Apktool").append(": ").append(versions["apktool"]), this));
    statusbar->addPermanentWidget(buildSeparator());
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
        m_EditConsole->setTextColor(QColor(COLOR_ERROR));
        m_EditConsole->append(hint);
    }
    auto jadxLabel = new QLabel(tr("JADX: %1").arg(jadx), this);
    jadxLabel->setToolTip(hint);
    statusbar->addPermanentWidget(jadxLabel);
    statusbar->addPermanentWidget(buildSeparator());
    statusbar->addPermanentWidget(new QLabel(tr("ADB").append(": ").append(versions["adb"]), this));
    statusbar->addPermanentWidget(buildSeparator());
    statusbar->addPermanentWidget(new QLabel(tr("Uber APK Signer").append(": ").append(versions["uas"]), this));
    statusbar->addPermanentWidget(new QWidget(this), 1);
    statusbar->addPermanentWidget(m_StatusCursor = new QLabel("0:0", this));
    statusbar->addPermanentWidget(buildSeparator());
    statusbar->addPermanentWidget(m_StatusMessage = new QLabel(tr("Ready!"), this));
    statusbar->setContentsMargins(4, 4, 4, 4);
    statusbar->setStyleSheet("QStatusBar::item { border: none; }");
    return statusbar;
}

bool MainWindow::eventFilter(QObject *obj, QEvent *event)
{
    // Sync toolbar menu action when toolbar is shown/hidden via context menu
    if (obj == m_MainToolBar && m_ActionViewToolBar) {
        if (event->type() == QEvent::Show || event->type() == QEvent::Hide) {
            m_ActionViewToolBar->setChecked(m_MainToolBar->isVisible());
        }
    }
    return QMainWindow::eventFilter(obj, event);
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
    settings.setValue("dock_state", saveState());
    QStringList files;
    const int total = m_ModelOpenFiles->rowCount();
    for (int i = 0; i < total; ++i) {
        files << m_ModelOpenFiles->index(i, 0).data(Qt::UserRole + 1).toString();
    }
    settings.setValue("open_files", QVariant::fromValue(files));
    settings.sync();
}

int MainWindow::findTabIndex(const QString &path)
{
    int total = m_TabEditors->count();
    for (int i = 0; i < total; i++) {
        QString path2;
        auto widget = m_TabEditors->widget(i);
        auto edit = dynamic_cast<SourceCodeEdit *>(widget);
        auto hex = dynamic_cast<HexEdit *>(widget);
        auto viewer = dynamic_cast<ImageViewerWidget *>(widget);
        if (edit) {
            path2 = edit->filePath();
        } else if (hex) {
            path2 = hex->filePath();
        } else if (viewer) {
            path2 = viewer->filePath();
        }
        if (QString::compare(path, path2) == 0) {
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
    
    auto dialog = new ApkDecompileDialog(QDir::toNativeSeparators(apkPath), this);
        if (dialog->exec() == QDialog::Accepted) {
            auto thread = new QThread();
            auto worker = new ApkDecompileWorker(dialog->apk(), dialog->folder(), dialog->options());
            worker->moveToThread(thread);
            connect(worker, &ApkDecompileWorker::decompileFailed, this, &MainWindow::handleDecompileFailed);
            connect(worker, &ApkDecompileWorker::decompileFinished, this, &MainWindow::handleDecompileFinished);
            connect(worker, &ApkDecompileWorker::decompileProgress, this, &MainWindow::handleDecompileProgress);
            connect(thread, &QThread::started, worker, &ApkDecompileWorker::decompile);
            connect(worker, &ApkDecompileWorker::finished, thread, &QThread::quit);
            connect(worker, &ApkDecompileWorker::finished, worker, &QObject::deleteLater);
            connect(thread, &QThread::finished, thread, &QObject::deleteLater);
            thread->start();
            m_ProgressDialog = new QProgressDialog(this);
            m_ProgressDialog->setCancelButton(nullptr);
            m_ProgressDialog->setLabelText(tr("Running apktool..."));
            m_ProgressDialog->setRange(0, 100);
            m_ProgressDialog->setWindowFlags(m_ProgressDialog->windowFlags() & ~Qt::WindowCloseButtonHint);
            m_ProgressDialog->setWindowTitle(tr("Decompiling"));
            m_ProgressDialog->exec();
        }
        dialog->deleteLater();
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
    const bool enabled = canBuildProject(activeProjectFolder());
    m_ActionBuild1->setEnabled(enabled);
    m_ActionBuild2->setEnabled(enabled);
}

int MainWindow::apktoolMajor() const
{
    return ToolUpdates::version(m_UpdatedVersions.value("apktool")).majorVersion();
}

void MainWindow::handleActionBuild()
{
    const QString folder = activeProjectFolder();
    if (!canBuildProject(folder)) {
        updateBuildActions();
        QMessageBox::information(this, tr("Build"), tr("Select a project folder containing apktool.yml."));
        return;
    }
    BuildDialog options(folder, apktoolMajor(), this);
    if (options.exec() != QDialog::Accepted) {
        return;
    }
    auto thread = new QThread();
    auto worker = new ApkRecompileWorker(folder, options.arguments());
    worker->moveToThread(thread);
    connect(worker, &ApkRecompileWorker::recompileFailed, this, &MainWindow::handleRecompileFailed);
    connect(worker, &ApkRecompileWorker::recompileFinished, this, &MainWindow::handleRecompileFinished);
    connect(thread, &QThread::started, worker, &ApkRecompileWorker::recompile);
    connect(worker, &ApkRecompileWorker::finished, thread, &QThread::quit);
    connect(worker, &ApkRecompileWorker::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
    m_ProgressDialog = new QProgressDialog(this);
    m_ProgressDialog->setCancelButton(nullptr);
    m_ProgressDialog->setLabelText(tr("Running apktool..."));
    m_ProgressDialog->setRange(0, 100);
    m_ProgressDialog->setValue(50);
    m_ProgressDialog->setWindowFlags(m_ProgressDialog->windowFlags() & ~Qt::WindowCloseButtonHint);
    m_ProgressDialog->setWindowTitle(tr("Recompiling"));
    m_ProgressDialog->exec();
}

void MainWindow::handleActionClose()
{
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
    auto edit = dynamic_cast<SourceCodeEdit *>(m_TabEditors->currentWidget());
    edit->copy();
}

void MainWindow::handleActionCut()
{
    auto edit = dynamic_cast<SourceCodeEdit *>(m_TabEditors->currentWidget());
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
    auto edit = dynamic_cast<SourceCodeEdit *>(m_TabEditors->currentWidget());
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

void MainWindow::navigateSmali(Smali::Lookup lookup)
{
    auto edit = qobject_cast<SourceCodeEdit *>(m_TabEditors->currentWidget());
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
        const QString symbol = lookupAt(edit->toPlainText(), cursor.blockNumber() + 1, cursor.positionInBlock());
        if (symbol.isEmpty()) {
            statusBar()->showMessage(lookup == Smali::Lookup::Calls ? tr("Place the cursor inside a method or on an invocation.")
                : tr("Place the cursor on a Smali class, method or field name."), 6000);
            return;
        }
        QHash<QString, QString> buffers;
        for (int i = 0; i < m_TabEditors->count(); ++i) {
            auto tab = qobject_cast<SourceCodeEdit *>(m_TabEditors->widget(i));
            if (tab && tab->filePath().endsWith(".smali", Qt::CaseInsensitive)) {
                buffers.insert(QFileInfo(tab->filePath()).absoluteFilePath(), tab->toPlainText());
            }
        }
        if (lookup == Smali::Lookup::Calls) {
            CallHierarchyDialog calls(root, buffers, symbol, this);
            if (calls.exec() == QDialog::Accepted && !openMatch(calls.selectedMatch())) {
                statusBar()->showMessage(tr("The file changed. Run the search again."), 6000);
            }
            return;
        }
        dialog.search(root, buffers, symbol);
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
    auto previous = qobject_cast<SourceCodeEdit *>(m_TabEditors->currentWidget());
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
    auto edit = dynamic_cast<SourceCodeEdit *>(m_TabEditors->currentWidget());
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
    
    auto thread = new QThread();
    auto worker = new AdbInstallWorker(path, deviceSerial);
    worker->moveToThread(thread);
    connect(worker, &AdbInstallWorker::installFailed, this, &MainWindow::handleInstallFailed);
    connect(worker, &AdbInstallWorker::installFinished, this, &MainWindow::handleInstallFinished);
    connect(thread, &QThread::started, worker, &AdbInstallWorker::install);
    connect(worker, &AdbInstallWorker::finished, thread, &QThread::quit);
    connect(worker, &AdbInstallWorker::finished, worker, &QObject::deleteLater);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
    m_ProgressDialog = new QProgressDialog(this);
    m_ProgressDialog->setCancelButton(nullptr);
    m_ProgressDialog->setLabelText(tr("Running adb install..."));
    m_ProgressDialog->setRange(0, 100);
    m_ProgressDialog->setValue(50);
    m_ProgressDialog->setWindowFlags(m_ProgressDialog->windowFlags() & ~Qt::WindowCloseButtonHint);
    m_ProgressDialog->setWindowTitle(tr("Installing..."));
    m_ProgressDialog->exec();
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
    
    ProcessResult result = ProcessUtils::runCommand(java, args);
    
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
    auto edit = dynamic_cast<SourceCodeEdit *>(m_TabEditors->currentWidget());
    if (edit->canPaste()) {
        edit->paste();
    }
}

void MainWindow::handleActionQuit()
{
    close();
}

void MainWindow::handleActionRedo()
{
    auto edit = dynamic_cast<SourceCodeEdit *>(m_TabEditors->currentWidget());
    edit->redo();
}

void MainWindow::handleActionReplace()
{
    auto edit = dynamic_cast<SourceCodeEdit *>(m_TabEditors->currentWidget());
    openFindReplaceDialog(edit, true);
}

void MainWindow::handleActionReportIssues()
{
    QDesktopServices::openUrl(QUrl(URL_ISSUES));
}

void MainWindow::handleActionSave()
{
    auto i = m_TabEditors->currentIndex();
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
    const bool dark = QSettings().value("dark_theme").toBool();
    if ((new SettingsDialog(page, this))->exec() != QDialog::Accepted) {
        return;
    }
    if (dark != QSettings().value("dark_theme").toBool()) {
        QMessageBox box(QMessageBox::Information, tr("Theme"),
            tr("Restart APK Studio to apply the new theme."), QMessageBox::Ok, this);
        auto restart = box.addButton(tr("Restart"), QMessageBox::AcceptRole);
        box.setDefaultButton(QMessageBox::Ok);
        box.exec();
        if (box.clickedButton() == restart && close()) {
            QApplication::exit(CODE_RESTART);
            return;
        }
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
    auto dialog = new SigningConfigDialog(this);
    if (dialog->exec() == QDialog::Accepted) {
        QSettings settings;
        auto thread = new QThread();
        auto worker = new ApkSignWorker(
                    path,
                    settings.value("signing_keystore").toString(),
                    settings.value("signing_keystore_password").toString(),
                    settings.value("signing_alias").toString(),
                    settings.value("signing_alias_password").toString(),
                    settings.value("signing_zipalign", true).toBool());
        worker->moveToThread(thread);
        connect(worker, &ApkSignWorker::signFailed, this, &MainWindow::handleSignFailed);
        connect(worker, &ApkSignWorker::signFinished, this, &MainWindow::handleSignFinished);
        connect(thread, &QThread::started, worker, &ApkSignWorker::sign);
        connect(worker, &ApkSignWorker::finished, thread, &QThread::quit);
        connect(worker, &ApkSignWorker::finished, worker, &QObject::deleteLater);
        connect(thread, &QThread::finished, thread, &QObject::deleteLater);
        thread->start();
        m_ProgressDialog = new QProgressDialog(this);
        m_ProgressDialog->setCancelButton(nullptr);
        m_ProgressDialog->setLabelText(tr("Running uber-apk-signer..."));
        m_ProgressDialog->setRange(0, 100);
        m_ProgressDialog->setValue(50);
        m_ProgressDialog->setWindowFlags(m_ProgressDialog->windowFlags() & ~Qt::WindowCloseButtonHint);
        m_ProgressDialog->setWindowTitle(tr("Signing"));
        m_ProgressDialog->exec();
    }
}

void MainWindow::handleActionUndo()
{
    auto edit = dynamic_cast<SourceCodeEdit *>(m_TabEditors->currentWidget());
    edit->undo();
}

void MainWindow::handleClipboardDataChanged()
{
#ifdef QT_DEBUG
    qDebug() << "Something has changed on clipboard.";
#endif
    auto edit = dynamic_cast<SourceCodeEdit *>(m_TabEditors->currentWidget());
    if (edit) {
        m_ActionPaste->setEnabled(edit && edit->canPaste());
    }
}

void MainWindow::handleCommandFinished(const ProcessResult &result)
{
    if (!result.error.isEmpty()) {
        m_EditConsole->setTextColor(QColor(COLOR_ERROR));
        foreach (auto line, result.error) {
            m_EditConsole->append(line);
        }
    }
    if (!result.output.isEmpty()) {
        m_EditConsole->setTextColor(QColor(COLOR_OUTPUT));
        foreach (auto line, result.output) {
            m_EditConsole->append(line);
        }
    }
    m_EditConsole->setTextColor(QColor(COLOR_CODE));
    m_EditConsole->append(QString("Process exited with code %1.").arg(result.code));
    m_EditConsole->append(QString());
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
    m_EditConsole->setTextColor(QColor(COLOR_COMMAND));
    m_EditConsole->append(line.trimmed());
}

void MainWindow::handleCursorPositionChanged()
{
    auto edit = dynamic_cast<SourceCodeEdit *>(m_TabEditors->currentWidget());
    if (edit) {
        QTextCursor cursor = edit->textCursor();
        const QString position = QString("%1:%2").arg(cursor.blockNumber() + 1).arg(cursor.positionInBlock() + 1);
        m_StatusCursor->setText(position);
    } else {
        m_StatusCursor->setText("0:0");
    }
}

void MainWindow::handleDecompileFailed(const QString &apk)
{
    Q_UNUSED(apk)
    m_ProgressDialog->close();
    m_ProgressDialog->deleteLater();
    m_StatusMessage->setText(tr("Decompilation failed."));
}

void MainWindow::handleDecompileFinished(const QString &apk, const QString &folder, const QStringList &warnings)
{
    Q_UNUSED(apk)
    m_ProgressDialog->close();
    m_ProgressDialog->deleteLater();
    m_StatusMessage->setText(tr("Decompilation finished."));
    openProject(folder);
    if (!warnings.isEmpty()) {
        QMessageBox::warning(this, tr("Project opened with warnings"), warnings.join("\n\n"));
    }
}

void MainWindow::handleDecompileProgress(const int percent, const QString &message)
{
    m_ProgressDialog->setLabelText(message);
    m_ProgressDialog->setValue(percent);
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
    
    bool visible = false;
    QString itemText = item->text(0);
    
    // Check if this item matches the filter
    if (filter.isEmpty() || itemText.contains(filter, Qt::CaseInsensitive)) {
        visible = true;
    }
    
    // Check children recursively
    for (int i = 0; i < item->childCount(); ++i) {
        QTreeWidgetItem *child = item->child(i);
        filterProjectTreeItems(child, filter);
        // If any child is visible, this item should be visible too
        if (!child->isHidden()) {
            visible = true;
        }
    }
    
    item->setHidden(!visible);
    
    // Expand parent if this item is visible
    if (visible && item->parent()) {
        item->parent()->setExpanded(true);
    }
}

void MainWindow::handleInstallFailed(const QString &apk)
{
    Q_UNUSED(apk)
    m_ProgressDialog->close();
    m_ProgressDialog->deleteLater();
    m_StatusMessage->setText(tr("Installation failed."));
}

void MainWindow::handleInstallFinished(const QString &apk)
{
    Q_UNUSED(apk)
    m_ProgressDialog->close();
    m_ProgressDialog->deleteLater();
    m_StatusMessage->setText(tr("Installation finished."));
}

void MainWindow::handleRecompileFailed(const QString &folder)
{
    Q_UNUSED(folder)
    m_ProgressDialog->close();
    m_ProgressDialog->deleteLater();
    m_StatusMessage->setText(tr("Recompilation failed."));
}

void MainWindow::handleRecompileFinished(const QString &folder)
{
    m_ProgressDialog->close();
    m_ProgressDialog->deleteLater();
    m_StatusMessage->setText(tr("Recompilation finished."));
    QTreeWidgetItem *focus = nullptr;
    for (int i = 0; i < m_ProjectsTree->topLevelItemCount(); ++i) {
        auto root = m_ProjectsTree->topLevelItem(i);
        if (folder != root->data(0, Qt::UserRole + 2).toString()) {
            continue;
        }
        reloadChildren(root);
        // Only select build output, never an APK bundled in the project's assets.
        for (int j = 0; j < root->childCount(); ++j) {
            auto dist = root->child(j);
            if (dist->text(0) != "dist") {
                continue;
            }
            for (int k = 0; k < dist->childCount(); ++k) {
                auto child = dist->child(k);
                if (child->data(0, Qt::UserRole + 1).toInt() == File
                        && child->text(0).endsWith(".apk", Qt::CaseInsensitive)) {
                    focus = child;
                    break;
                }
            }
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

void MainWindow::handleSignFailed(const QString &apk)
{
    Q_UNUSED(apk)
    m_ProgressDialog->close();
    m_ProgressDialog->deleteLater();
    m_StatusMessage->setText(tr("Signing failed."));
}

void MainWindow::handleSignFinished(const QString &apk)
{
    m_ProgressDialog->close();
    m_ProgressDialog->deleteLater();
    m_StatusMessage->setText(tr("Signing finished."));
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
    QString path;
    auto widget = m_TabEditors->currentWidget();
    auto edit = dynamic_cast<SourceCodeEdit *>(widget);
    auto hex = dynamic_cast<HexEdit *>(widget);
    auto viewer = dynamic_cast<ImageViewerWidget *>(widget);
    if (edit) {
        path = edit->filePath();
    } else if (hex) {
        path = hex->filePath();
    } else if (viewer) {
        path = viewer->filePath();
    }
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
    const bool smali = edit && path.endsWith(".smali", Qt::CaseInsensitive);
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
        if (type == File) {
            auto open = menu.addAction(tr("Open"));
            connect(open, &QAction::triggered, [=] {
                openFile(path);
            });
        }
#ifdef Q_OS_WIN
        auto openin = menu.addAction(tr("Open in Explorer"));
        connect(openin, &QAction::triggered, [=] {
            QStringList args;
            if (type == File) {
                args << QLatin1String("/select,");
            }
            args << QDir::toNativeSeparators(path);
            QProcess::startDetached("explorer.exe", args);
        });
#elif defined(Q_OS_MACOS)
        auto openin = menu.addAction(tr("Open in Finder"));
        connect(openin, &QAction::triggered, [=] {
            QStringList args;
            args << "-e" << QString("tell application \"Finder\" to reveal POSIX file \"%1\"").arg(path);
            QProcess::execute("/usr/bin/osascript", args);
            args.clear();
            args << "-e" << "tell application \"Finder\" to activate";
            QProcess::execute("/usr/bin/osascript", args);
        });
#else
        auto openin = menu.addAction(tr("Open in Files"));
        connect(openin, &QAction::triggered, [=] {
            QProcess::startDetached("xdg-open", QStringList() << path);
        });
#endif
        menu.addSeparator();
        m_ProjectsTree->setCurrentItem(item);
        updateBuildActions();
        menu.addAction(m_ActionBuild1);
        if (!selectedApk().isEmpty()) {
            menu.addSeparator();
            auto install = menu.addAction(tr("Install"));
            connect(install, &QAction::triggered, this, &MainWindow::handleActionInstall);
            auto sign = menu.addAction(tr("Sign / Export"));
            connect(sign, &QAction::triggered, this, &MainWindow::handleActionSign);
        }
        menu.addSeparator();
        if (type != File) {
            auto refresh = menu.addAction(tr("Refresh"));
            connect(refresh, &QAction::triggered, [=] {
                reloadChildren(item);
                updateBuildActions();
            });
        }
    } else {
        auto apk = menu.addAction(tr("Open APK"));
        connect(apk, &QAction::triggered, this, &MainWindow::handleActionApk);
        auto folder = menu.addAction(tr("Open Folder"));
        connect(folder, &QAction::triggered, this, &MainWindow::handleActionFolder);
        menu.addSeparator();
    }
    auto collapse = menu.addAction(tr("Collapse All"));
    if (m_ProjectsTree->topLevelItemCount() == 0) {
        collapse->setEnabled(false);
    } else {
        connect(collapse, &QAction::triggered, m_ProjectsTree, &QTreeWidget::collapseAll);
    }
    menu.exec(m_ProjectsTree->mapToGlobal(point));
}

void MainWindow::handleTreeDoubleClicked(const QModelIndex &index)
{
    const int type = index.data(Qt::UserRole + 1).toInt();
    const QString path = index.data(Qt::UserRole + 2).toString();
#ifdef QT_DEBUG
    qDebug() << "User double clicked" << path;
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
    m_ActionInstall1->setEnabled(apk);
    m_ActionInstall2->setEnabled(apk);
    m_ActionSign->setEnabled(apk);
}

void MainWindow::openFile(const QString &path)
{
#ifdef QT_DEBUG
    qDebug() << "Opening" << path;
#endif
    const int total = m_ModelOpenFiles->rowCount();
    for (int i = 0; i < total; ++i) {
        const QModelIndex &index = m_ModelOpenFiles->index(i, 0);
        if (QString::compare(index.data(Qt::UserRole + 1).toString(), path) == 0) {
            m_TabEditors->setCurrentIndex(findTabIndex(path));
            return;
        }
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
        if (path.endsWith(".smali", Qt::CaseInsensitive)) {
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
        tryOpen(editor);
    } else {
        tryOpen(new HexEdit(this));
    }
    if (!widget) {
        QMessageBox::warning(this, tr("Open file"), tr("Could not open %1.").arg(path));
        return;
    }
    const QIcon icon = m_FileIconProvider.icon(info);
    auto item = new QStandardItem(icon, info.fileName());
    item->setData(path, Qt::UserRole + 1);
    
    QSignalBlocker blocker(m_ListOpenFiles->selectionModel());
    m_ModelOpenFiles->appendRow(item);
    const int i = m_TabEditors->addTab(widget, icon, info.fileName());
    m_TabEditors->setCurrentIndex(i);
    m_TabEditors->setTabToolTip(i, path);
    if (m_CentralStack->currentIndex() != 1) {
        m_CentralStack->setCurrentIndex(1);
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

void MainWindow::openProject(const QString &folder, const bool last)
{
    // Clear search boxes when opening a new project
    if (m_SearchFiles) {
        m_SearchFiles->clear();
    }
    if (m_SearchProjects) {
        m_SearchProjects->clear();
    }
    
    QSettings settings;
    settings.setValue("open_project", folder);
    settings.sync();
    QFileInfo info(folder);
    QTreeWidgetItem *item = new QTreeWidgetItem;
    item->setData(0, Qt::UserRole + 1, Project);
    item->setData(0, Qt::UserRole + 2, folder);
    item->setIcon(0, m_FileIconProvider.icon(info));
    item->setText(0, info.fileName());
    reloadChildren(item);
    m_ProjectsTree->insertTopLevelItem(0, item);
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
            child->setIcon(0, m_FileIconProvider.icon(info));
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
    if ((edit && !edit->save()) || (hex && !hex->save())) {
        QMessageBox::warning(this, tr("Save failed"),
            tr("Could not save %1. Your changes are still open.").arg(m_TabEditors->tabToolTip(i)));
        return false;
    }
    return true;
}

void MainWindow::updateWindowTitle()
{
    QString title = tr("APK Studio by VPZ");
    
    // Get the first (most recent) project from the tree
    if (m_ProjectsTree->topLevelItemCount() > 0) {
        QTreeWidgetItem *firstProject = m_ProjectsTree->topLevelItem(0);
        if (firstProject) {
            QString projectFolder = firstProject->data(0, Qt::UserRole + 2).toString();
            if (!projectFolder.isEmpty()) {
                QFileInfo info(projectFolder);
                title += tr(" - %1").arg(info.fileName());
            }
        }
    }
    
    setWindowTitle(title);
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
}
