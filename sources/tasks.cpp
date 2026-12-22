#include "mainwindow.h"
#include "apkrecompileworker.h"
#include "adbinstallworker.h"
#include "builddialog.h"
#include "packages.h"
#include <QFileDialog>
#include "deviceselectiondialog.h"
#include "sourcecodeedit.h"
#include "studio.h"
#include <QApplication>
#include <QClipboard>
#include <QTabWidget>
#include <QDesktopServices>
#include <QDir>
#include <QHeaderView>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QThread>
#include <QTime>
#include <QXmlStreamReader>

void MainWindow::setupBuildTools(QToolBar *top)
{
    m_ProjectTarget = Studio::selector(top);
    m_ProjectTarget->setAccessibleName(tr("Build project"));
    m_ProjectTarget->setIcon(Studio::icon("deployed_code"));
    m_ProjectTarget->setPopupMode(QToolButton::InstantPopup);
    auto targets = new QMenu(m_ProjectTarget);
    m_ProjectTarget->setMenu(targets);
    connect(targets, &QMenu::aboutToShow, this, [this, targets] {
        targets->clear();
        for (int i = 0; i < m_ProjectsTree->topLevelItemCount(); ++i) {
            auto root = m_ProjectsTree->topLevelItem(i);
            const auto path = root->data(0, Qt::UserRole + 2).toString();
            auto choose = targets->addAction(QDir::toNativeSeparators(path), this, [this, root] {
                m_SearchProjects->clear();
                m_ProjectsTree->setCurrentItem(root);
            });
            choose->setCheckable(true);
            choose->setChecked(activeProjectFolder() == path);
        }
        targets->addSeparator();
        targets->addAction(m_ActionFolder);
    });
    top->addWidget(m_ProjectTarget);
    m_DeviceTarget = Studio::selector(top);
    m_DeviceTarget->setAccessibleName(tr("Select device"));
    m_DeviceTarget->setIcon(Studio::icon("android"));
    m_DeviceTarget->setObjectName("DeviceTarget");
    m_DeviceTarget->setPopupMode(QToolButton::InstantPopup);
    auto devices = new QMenu(m_DeviceTarget);
    m_DeviceTarget->setMenu(devices);
    auto manage = new QAction(Studio::icon("android"), tr("Device manager"), m_DeviceTarget);
    connect(manage, &QAction::triggered, this, [this] {
        m_DockDevices->show();
        m_DockDevices->raise();
        m_DockDevices->widget()->setFocus(Qt::ShortcutFocusReason);
    });
    auto probe = new QFutureWatcher<DeviceListWorker::Result>(devices);
    connect(devices, &QMenu::aboutToShow, devices, [devices, probe, manage] {
        devices->clear();
        devices->addAction(manage);
        devices->addSeparator();
        devices->addAction(tr("Looking for devices…"))->setEnabled(false);
        probe->setFuture(DeviceListWorker::query(false));
    });
    connect(devices, &QMenu::aboutToHide, probe, &QFutureWatcherBase::cancel);
    connect(probe, &QFutureWatcherBase::finished, this, [this, probe, devices, manage] {
        if (probe->isCanceled() || !devices->isVisible()) return;
        devices->clear();
        devices->addAction(manage);
        devices->addSeparator();
        const auto result = probe->result();
        const auto selected = QSettings().value("last_device").toString();
        if (result.devices.isEmpty()) {
            devices->addAction(result.error.isEmpty() ? tr("No connected devices") : result.error)->setEnabled(false);
        }
        for (const auto &device : result.devices) {
            auto label = device.model.isEmpty() ? device.serial : device.model + "   ·   " + device.serial;
            if (!device.online()) label += "   (" + device.stateLabel() + ")";
            auto choose = devices->addAction(label.replace("&", "&&"), this, [this, serial = device.serial] {
                QSettings().setValue("last_device", serial);
                updateBuildActions();
            });
            choose->setCheckable(true);
            choose->setChecked(device.serial == selected);
            choose->setEnabled(device.online());
        }
        devices->addSeparator();
        if (!selected.isEmpty()) {
            devices->addAction(tr("Clear device selection"), this, [this] {
                QSettings().remove("last_device");
                updateBuildActions();
            });
        }
        devices->addAction(tr("Refresh devices"), this, [this] {
            QTimer::singleShot(0, m_DeviceTarget, &QToolButton::showMenu);
        });
        devices->addAction(m_ActionSettings);
        devices->adjustSize();
    });
    top->addWidget(m_DeviceTarget);
    auto build = Studio::selector(top);
    build->setObjectName("BuildButton");
    build->setDefaultAction(m_ActionBuild);
    build->setAccessibleName(tr("Build and deployment options"));
    build->setPopupMode(QToolButton::MenuButtonPopup);
    auto options = m_BuildOptions = new QMenu(build);
    options->setTitle(tr("Build"));
    options->addAction(m_ActionBuild);
    options->addAction(tr("Build and sign…"), this, [this] { buildProject(BuildMode::Sign); });
    options->addAction(m_ActionDeploy);
    options->addAction(m_ActionRun);
    options->addAction(tr("Clean and rebuild…"), this, [this] { buildProject(BuildMode::Clean); });
    options->addSeparator();
    options->addAction(tr("Build settings…"), this, [this] { buildProject(BuildMode::Configure); });
    options->addSeparator();
    options->addAction(m_ActionSign);
    options->addAction(m_ActionInstall);
    build->setMenu(options);
    top->addWidget(build);
}

void MainWindow::setupTasks()
{
    auto body = new QWidget;
    auto layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_TaskBar = new QWidget;
    m_TaskBar->setObjectName("TaskBar");
    auto header = new QBoxLayout(QBoxLayout::LeftToRight, m_TaskBar);
    header->setContentsMargins(12, 6, 10, 6);
    auto progress = new QHBoxLayout;
    header->addLayout(progress, 1);
    progress->setSpacing(10);
    m_TaskResult = new QLabel;
    progress->addWidget(m_TaskResult);
    m_TaskTime = new QLabel;
    m_TaskTime->setProperty("secondary", true);
    m_TaskTime->setAccessibleName(tr("Elapsed time"));
    connect(&m_TaskTick, &QTimer::timeout, this, &MainWindow::updateTaskStatus);
    m_TaskLabel = new QLabel;
    m_TaskLabel->setTextFormat(Qt::PlainText);
    m_TaskLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    progress->addWidget(m_TaskLabel, 1);
    m_TaskProgress = new QProgressBar;
    m_TaskProgress->setAccessibleName(tr("Task progress"));
    m_TaskProgress->setTextVisible(false);
    m_TaskProgress->setFixedHeight(3);
    progress->addWidget(m_TaskTime);
    m_Stop = new QPushButton(tr("Cancel"));
    progress->addWidget(m_Stop);
    connect(m_Stop, &QPushButton::clicked, this, [this] {
        if (!m_Task) return;
        m_Task->requestInterruption();
        m_Stop->setEnabled(false);
        m_TaskCancel->setEnabled(false);
        m_TaskStage = tr("Cancelling…");
        updateTaskStatus();
    });
    m_OutputActions = new QWidget;
    auto actions = new QHBoxLayout(m_OutputActions);
    actions->setContentsMargins(0, 0, 0, 0);
    auto add = [this, actions](const QString &label, auto fn) {
        auto button = new QPushButton(label);
        connect(button, &QPushButton::clicked, this, fn);
        actions->addWidget(button);
        return button;
    };
    m_OutputSign = add(tr("Sign…"), [this] { signApk(m_OutputPath); });
    m_OutputInstall = add(tr("Install…"), [this] { installApk(m_OutputPath); });
    add(tr("Reveal in folder"), [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_OutputPath).absolutePath())); });
    add(tr("Copy path"), [this] { QApplication::clipboard()->setText(QDir::toNativeSeparators(m_OutputPath)); });
    header->addWidget(m_OutputActions, 0, Qt::AlignRight);
    m_TaskBar->installEventFilter(this);
    layout->addWidget(m_TaskBar);
    layout->addWidget(m_TaskProgress);
    m_TaskProgress->hide();
    m_TaskBar->hide();
    m_BuildErrors = new QTreeWidget;
    m_BuildErrors->setAccessibleName(tr("Build errors"));
    m_BuildErrors->setRootIsDecorated(false);
    m_BuildErrors->setHeaderHidden(true);
    m_BuildErrors->setMaximumHeight(104);
    m_BuildErrors->hide();
    auto openError = [this](QTreeWidgetItem *item) {
        if (auto current = activeEditor()) remember(current->textCursor());
        const auto path = item->data(0, Qt::UserRole).toString();
        openFile(path);
        if (auto editor = qobject_cast<SourceCodeEdit *>(findTabWidget(path))) {
            const int line = item->data(0, Qt::UserRole + 1).toInt();
            if (line > 0) editor->gotoLine(line);
            editor->setFocus();
        }
    };
    connect(m_BuildErrors, &QTreeWidget::itemClicked, this, openError);
    connect(m_BuildErrors, &QTreeWidget::itemActivated, this, openError);
    layout->addWidget(m_BuildErrors);
    layout->addWidget(m_EditConsole, 1);
    m_DockConsole->setWidget(body);

    m_Notifications = new QMenu(this);
    m_Notifications->addAction(tr("No notifications"))->setEnabled(false);
    attachNotifications();
}

void MainWindow::attachNotifications()
{
    // The status bar is recreated when tool versions change. The running
    // job and its clock belong to the window, independent of either view.
    m_TaskStatus = new QWidget;
    m_TaskStatus->setObjectName("TaskStatus");
    auto row = new QHBoxLayout(m_TaskStatus);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    m_TaskLink = new QToolButton;
    m_TaskLink->setObjectName("TaskLink");
    m_TaskLink->setFocusPolicy(Qt::StrongFocus);
    m_TaskLink->setCursor(Qt::PointingHandCursor);
    connect(m_TaskLink, &QToolButton::clicked, this, [this] {
        m_DockConsole->show();
        m_DockConsole->raise();
        m_EditConsole->moveCursor(QTextCursor::End);
        m_EditConsole->setFocus();
    });
    row->addWidget(m_TaskLink);
    m_TaskCancel = new QToolButton;
    m_TaskCancel->setObjectName("TaskCancel");
    m_TaskCancel->setIcon(Studio::icon("stop"));
    m_TaskCancel->setIconSize({16,16});
    m_TaskCancel->setFocusPolicy(Qt::StrongFocus);
    m_TaskCancel->setToolTip(tr("Cancel running task"));
    m_TaskCancel->setAccessibleName(m_TaskCancel->toolTip());
    connect(m_TaskCancel, &QToolButton::clicked, m_Stop, &QPushButton::click);
    row->addWidget(m_TaskCancel);
    statusBar()->addPermanentWidget(m_TaskStatus);
    m_TaskStatus->setVisible(m_Task != nullptr);
    if (m_Task) {
        m_TaskCancel->setEnabled(m_Stop->isEnabled());
        updateTaskStatus();
    }
    auto history = new QToolButton;
    history->setAccessibleName(tr("Notifications"));
    history->setIcon(Studio::icon("info"));
    history->setToolTip(tr("Notification history"));
    history->setPopupMode(QToolButton::InstantPopup);
    history->setMenu(m_Notifications);
    statusBar()->addPermanentWidget(history);
    m_StatusItems[tr("Notifications")] = history;
}

void MainWindow::notifyUser(const QString &message, const QString &path)
{
    m_StatusMessage->setText(message);
    m_StatusMessage->setToolTip(message.toHtmlEscaped());
    if (m_Notifications->actions().size() == 1 && !m_Notifications->actions().first()->isEnabled()) {
        m_Notifications->clear();
    }
    auto item = new QAction(QTime::currentTime().toString("HH:mm  ") + message.simplified().left(110).replace("&", "&&"), m_Notifications);
    connect(item, &QAction::triggered, this, [this, path, message] {
        if (!path.isEmpty() && QFileInfo(path).isFile()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
        } else {
            m_DockConsole->show();
            m_DockConsole->raise();
            statusBar()->showMessage(message, 8000);
        }
    });
    m_Notifications->insertAction(m_Notifications->actions().value(0), item);
    if (m_Notifications->actions().size() > 40) delete m_Notifications->actions().last();
}

void MainWindow::startTask(const QString &title, const QString &folder, ToolTask::Job job,
                           std::function<QString(ToolTask::Result)> finish)
{
    if (m_Task) {
        statusBar()->showMessage(tr("A task is already running. See Console to cancel it."), 5000);
        return;
    }
    m_TaskFolder = folder;
    m_TaskTitle = title;
    m_TaskStage.clear();
    m_TaskClock.start();
    m_TaskTick.start(1000);
    m_TaskResult->setPixmap(Studio::icon("terminal").pixmap(QSize(18, 18), devicePixelRatioF()));
    m_TaskResult->setAccessibleName(tr("Running"));
    m_TaskCancel->setEnabled(true);
    m_TaskStatus->show();
    m_Stop->show();
    m_Stop->setEnabled(true);
    m_TaskProgress->show();
    // Build tools report stages, not a measured fraction of total work.
    const bool still = QSettings().value("reduce_motion", false).toBool();
    m_TaskProgress->setRange(0, still ? 1 : 0);
    if (still) m_TaskProgress->setValue(1);
    m_OutputActions->hide();
    m_OutputSign->hide();
    m_OutputInstall->show();
    m_OutputPath.clear();
    m_BuildErrors->clear();
    m_BuildErrors->hide();
    m_TaskBadge->show();
    m_TaskBadge->setAccessibleName(title);
    m_TaskBar->show();
    m_DockConsole->show();
    m_DockConsole->raise();
    m_EditConsole->moveCursor(QTextCursor::End);
    m_StatusMessage->setText(folder.isEmpty() ? title : QDir(folder).dirName());
    m_StatusMessage->setToolTip(folder.toHtmlEscaped());
    auto result = std::make_shared<ToolTask::Result>(ToolTask::Failed);
    m_Task = QThread::create([this, job, result] {
        auto thread = QThread::currentThread();
        auto report = [this, thread](int, const QString &message) {
            QMetaObject::invokeMethod(this, [this, thread, message] {
                if (thread != m_Task || !m_Stop->isEnabled()) return;
                m_TaskStage = QString(message).replace("...", "…");
                updateTaskStatus();
            }, Qt::QueuedConnection);
        };
        const bool ok = job(report);
        *result = thread->isInterruptionRequested() ? ToolTask::Cancelled : ok ? ToolTask::Succeeded : ToolTask::Failed;
    });
    updateTaskStatus();
    updateBuildActions();
    connect(m_Task, &QThread::finished, this, [this, finish, result] {
        m_Task->wait();
        m_TaskTick.stop();
        updateTaskStatus();
        m_TaskStatus->hide();
        const bool failed = *result == ToolTask::Failed;
        const auto icon = failed ? "error" : *result == ToolTask::Cancelled ? "close" : "check";
        m_TaskResult->setPixmap(Studio::icon(icon).pixmap(QSize(18, 18), devicePixelRatioF(),
            QIcon::Normal, *result == ToolTask::Succeeded ? QIcon::On : QIcon::Off));
        m_TaskResult->setAccessibleName(failed ? tr("Failed") : *result == ToolTask::Cancelled ? tr("Cancelled") : tr("Completed"));
        m_Task->deleteLater();
        m_Task = nullptr;
        m_TaskBadge->hide();
        statusBar()->clearMessage();
        m_TaskFolder.clear();
        m_Stop->hide();
        m_TaskProgress->hide();
        const auto message = finish(*result);
        m_TaskLabel->setText(message);
        m_TaskLabel->setToolTip(message.toHtmlEscaped());
        m_OutputActions->setVisible(!m_OutputPath.isEmpty());
        notifyUser(message, m_OutputPath);
        updateBuildActions();
    });
    m_Task->start();
}

void MainWindow::collectErrors(const QStringList &lines)
{
    if (m_TaskFolder.isEmpty()) return;
    static const QRegularExpression pattern(R"((?:^|:\s+|\s)((?:[A-Za-z]:)?[^:\r\n]*?\.(?:smali|xml|yml|json))(?::|\[)(\d+))",
                                             QRegularExpression::CaseInsensitiveOption);
    const QDir root(m_TaskFolder);
    for (const auto &message : lines) {
        const auto match = pattern.match(message);
        if (!match.hasMatch()) continue;
        auto value = QDir::fromNativeSeparators(match.captured(1).trimmed());
        const auto info = QFileInfo(root.absoluteFilePath(value));
        const auto relative = QDir(root.canonicalPath()).relativeFilePath(info.canonicalFilePath());
        if (!info.isFile() || relative.startsWith("../") || QDir::isAbsolutePath(relative)) continue;
        static const QRegularExpression prefix(R"(^[\s:,\d\]]*)");
        const auto detail = message.mid(match.capturedEnd()).remove(prefix);
        int line = match.captured(2).toInt();
        // Some resource compiler errors have a zero line number. Recover
        // the location for small, malformed XML files when possible.
        if (!line && info.suffix().compare("xml", Qt::CaseInsensitive) == 0 && info.size() <= 2 * 1024 * 1024) {
            QFile input(info.absoluteFilePath());
            if (input.open(QIODevice::ReadOnly)) {
                QXmlStreamReader xml(&input);
                while (!xml.atEnd() && xml.readNext() != QXmlStreamReader::DTD) {}
                if (xml.hasError()) line = int(xml.lineNumber());
            }
        }
        const auto location = line > 0 ? tr("%1  ·  Line %2").arg(info.fileName()).arg(line) : info.fileName();
        auto item = new QTreeWidgetItem(m_BuildErrors, {location + "    " + detail});
        item->setData(0, Qt::UserRole, info.absoluteFilePath());
        item->setData(0, Qt::UserRole + 1, line);
        item->setIcon(0, Studio::icon("error"));
        item->setToolTip(0, line > 0 ? tr("Open %1 at line %2").arg(relative).arg(line) : tr("Open %1").arg(relative));
    }
    const int rows = m_BuildErrors->topLevelItemCount();
    if (rows) {
        m_BuildErrors->setFixedHeight(qMin(rows, 4) * m_BuildErrors->sizeHintForRow(0) + 2 * m_BuildErrors->frameWidth());
        m_BuildErrors->show();
    }
}

void MainWindow::buildProject(BuildMode mode)
{
    const auto folder = activeProjectFolder();
    if (m_Task || !QFileInfo(QDir(folder).filePath("apktool.yml")).isFile() || folder.isEmpty()) return;
    const bool run = mode == BuildMode::Run;
    const bool deploy = mode == BuildMode::Deploy || run;
    const bool sign = mode == BuildMode::Sign;
    const bool dex = QFileInfo::exists(QDir(folder).filePath(".apkstudio-dex"));
    QStringList arguments;
    QString dexOutput;
    if (dex) {
        if (deploy || sign || mode == BuildMode::Configure) return;
        dexOutput = QFileDialog::getSaveFileName(this, tr("Save new DEX"), folder + "-rebuilt.dex", tr("DEX files (*.dex)"));
        if (dexOutput.isEmpty()) return;
    } else {
        BuildDialog options(folder, apktoolMajor(), this, mode);
        if (options.exec() != QDialog::Accepted || mode == BuildMode::Configure) return;
        arguments = options.arguments();
    }
    QString serial;
    if ((deploy || sign) && (ProcessUtils::uberApkSignerJar().isEmpty() || (deploy && ProcessUtils::adbExe().isEmpty()))) {
        QMessageBox::warning(this, tr("Build"), tr("Check the signer and device tools in Settings → Binaries."));
        return;
    }
    if (deploy) {
        DeviceSelectionDialog device(this);
        if (device.exec() != QDialog::Accepted || device.selectedDeviceSerial().isEmpty()) return;
        serial = device.selectedDeviceSerial();
    }
    QList<int> modified;
    for (int i = 0; i < m_TabEditors->count(); ++i) {
        if (tabModified(m_TabEditors->widget(i)) && projectForFile(m_TabEditors->tabToolTip(i)) == folder) modified << i;
    }
    if (!modified.isEmpty()) {
        if (QMessageBox::question(this, tr("Save project changes"),
                tr("Save %1 modified files before building %2?").arg(modified.size()).arg(QDir(folder).dirName()),
                QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Save) != QMessageBox::Save) return;
        for (const auto i : modified) if (!saveTab(i)) return;
    }
    struct BuildResult { QString output, error, package; };
    auto data = std::make_shared<BuildResult>();
    if (dex) {
        startTask(tr("Building DEX…"), folder, [=](const ToolTask::Progress &) {
            return Packages::buildDex(folder, dexOutput, data->error);
        }, [this, data, dexOutput](ToolTask::Result result) {
            if (result == ToolTask::Cancelled) return tr("DEX build cancelled.");
            if (result != ToolTask::Succeeded) return data->error;
            m_OutputPath = dexOutput;
            m_OutputInstall->hide();
            return tr("Built %1").arg(QFileInfo(dexOutput).fileName());
        });
        return;
    }
    startTask(run ? tr("Build and run") : deploy ? tr("Build, sign and install") : sign ? tr("Build and sign") : tr("Building APK…"), folder,
        [=](const ToolTask::Progress &report) {
            if (deploy) {
                if (!ApkRecompileWorker::deploy(folder,arguments,serial,report,data->output,data->error)) return false;
                if (!run) return true;
                report(95,tr("Launching installed app…"));
                Packages::Part part;
                if (!Packages::inspect(data->output,part,data->error,false)) return false;
                data->package = part.package;
                return Packages::launch(serial,part.package,data->error);
            }
            if (sign) return ApkRecompileWorker::buildSigned(folder, arguments, report, data->output, data->error);
            return ApkRecompileWorker::build(folder, arguments, data->output, data->error);
        }, [this, folder, data, deploy, sign, serial, run](ToolTask::Result result) {
            if (!data->output.isEmpty() && QFileInfo(data->output).isFile()) {
                m_OutputPath = data->output;
                m_OutputSign->setVisible(!deploy && !sign);
                m_OutputInstall->setVisible(deploy || sign);
                refreshBuildOutput(folder, m_OutputPath);
            }
            if (result == ToolTask::Cancelled) return tr("Build cancelled.");
            if (result == ToolTask::Failed) return data->error.isEmpty() ? tr("Build failed. See Console.") : data->error;
            if (run) {
                showLogs(serial,data->package);
                return tr("Launched %1 on %2.").arg(data->package,serial);
            }
            return deploy ? tr("Installed on %1.").arg(serial) : tr("Built %1").arg(QFileInfo(m_OutputPath).fileName());
        });
}

void MainWindow::installApk(const QString &path)
{
    if (m_Task || !QFileInfo(path).isFile()) return;
    DeviceSelectionDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted) return;
    installOnDevice(path, dialog.selectedDeviceSerial());
}

void MainWindow::installOnDevice(const QString &path, const QString &device)
{
    if (device.isEmpty() || !QFileInfo(path).isFile()) return;
    auto error = std::make_shared<QString>();
    startTask(tr("Installing APK on %1…").arg(device), {}, [path, device, error](const ToolTask::Progress &) {
        return AdbInstallWorker(path, device).install(error.get());
    }, [device, error](ToolTask::Result result) {
        return result == ToolTask::Cancelled ? tr("Installation cancelled.")
            : result == ToolTask::Succeeded ? tr("Installed on %1").arg(device) : *error;
    });
}

void MainWindow::updateTaskStatus()
{
    if (!m_Task) return;
    const auto seconds = m_TaskClock.elapsed() / 1000;
    const auto duration = QString("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0'));
    m_TaskTime->setText(duration);
    const auto stage = m_TaskStage.isEmpty() ? m_TaskTitle : m_TaskStage;
    const auto title = stage == m_TaskTitle ? stage : QString(m_TaskTitle).remove(QChar(0x2026)) + "   ·   " + stage;
    m_TaskLabel->setText(title);
    m_TaskLabel->setToolTip(title.toHtmlEscaped());
    const auto text = m_TaskLink->fontMetrics().elidedText(stage, Qt::ElideRight, qBound(130, width() / 5, 215));
    const auto caption = text + "   " + duration;
    m_TaskLink->setMinimumWidth(m_TaskLink->fontMetrics().horizontalAdvance(caption) + 32);
    m_TaskLink->setText(QString(caption).replace("&", "&&"));
    m_TaskLink->setToolTip(tr("%1\nShow task in Console").arg(title.toHtmlEscaped()));
    m_TaskLink->setAccessibleName(tr("Show task in Console · %1").arg(title));
}

void MainWindow::taskOutput(QThread *worker, const QStringList &lines)
{
    appendConsole(lines.join('\n'));
    if (!m_Task || worker != m_Task || !m_Stop->isEnabled()) return;
    // Only display known tool phases. Keep arbitrary output in the log.
    const QList<QPair<QString, QString>> stages{
        {"Smaling ", tr("Compiling Smali…")},
        {"Building resources", tr("Compiling resources…")},
        {"Building apk", tr("Packaging APK…")},
        {"Copying ", tr("Copying files…")},
        {"Importing ", tr("Packaging APK…")},
        {"Baksmaling ", tr("Decoding Smali…")},
        {"Loading resource table", tr("Reading resources…")},
        {"Decoding ", tr("Decoding resources…")},
        {"Decoding AndroidManifest", tr("Decoding manifest…")},
        {"Generating values", tr("Writing resources…")}
    };
    for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
        if (!it->startsWith("I: ")) continue;
        const auto line = QStringView(*it).mid(3);
        for (auto phase = stages.crbegin(); phase != stages.crend(); ++phase) {
            if (line.startsWith(phase->first, Qt::CaseInsensitive)) {
                m_TaskStage = phase->second;
                updateTaskStatus();
                return;
            }
        }
    }
}
