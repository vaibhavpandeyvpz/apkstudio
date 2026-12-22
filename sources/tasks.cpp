#include "mainwindow.h"
#include "apkrecompileworker.h"
#include "adbinstallworker.h"
#include "builddialog.h"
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
    auto probe = new QFutureWatcher<DeviceListWorker::Result>(devices);
    connect(devices, &QMenu::aboutToShow, devices, [devices, probe] {
        devices->clear();
        devices->addAction(tr("Looking for devices…"))->setEnabled(false);
        probe->setFuture(DeviceListWorker::query(false));
    });
    connect(devices, &QMenu::aboutToHide, probe, &QFutureWatcherBase::cancel);
    connect(probe, &QFutureWatcherBase::finished, this, [this, probe, devices] {
        if (probe->isCanceled() || !devices->isVisible()) return;
        devices->clear();
        const auto result = probe->result();
        const auto selected = QSettings().value("last_device").toString();
        if (result.devices.isEmpty()) {
            devices->addAction(result.error.isEmpty() ? tr("No connected devices") : result.error)->setEnabled(false);
        }
        for (const auto &device : result.devices) {
            auto label = device.model.isEmpty() ? device.serial : device.model + "   ·   " + device.serial;
            if (device.status != "device") label += "   (" + device.status + ")";
            auto choose = devices->addAction(label.replace("&", "&&"), this, [this, serial = device.serial] {
                QSettings().setValue("last_device", serial);
                updateBuildActions();
            });
            choose->setCheckable(true);
            choose->setChecked(device.serial == selected);
            choose->setEnabled(device.status == "device");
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
    auto progress = new QHBoxLayout(m_TaskBar);
    progress->setContentsMargins(10, 4, 8, 4);
    m_TaskLabel = new QLabel;
    m_TaskLabel->setTextFormat(Qt::PlainText);
    m_TaskLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    progress->addWidget(m_TaskLabel, 1);
    m_TaskProgress = new QProgressBar;
    m_TaskProgress->setAccessibleName(tr("Task progress"));
    m_TaskProgress->setFixedWidth(170);
    progress->addWidget(m_TaskProgress);
    m_Stop = new QPushButton(tr("Cancel"));
    progress->addWidget(m_Stop);
    connect(m_Stop, &QPushButton::clicked, this, [this] {
        if (!m_Task) return;
        m_Task->requestInterruption();
        m_TaskLabel->setText(tr("Cancelling…"));
        m_Stop->setEnabled(false);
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
    progress->addWidget(m_OutputActions);
    layout->addWidget(m_TaskBar);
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
            editor->gotoLine(item->data(0, Qt::UserRole + 1).toInt());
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
    auto history = new QToolButton;
    history->setAccessibleName(tr("Notifications"));
    history->setIcon(Studio::icon("info"));
    history->setToolTip(tr("Notification history"));
    history->setPopupMode(QToolButton::InstantPopup);
    history->setMenu(m_Notifications);
    statusBar()->addPermanentWidget(history);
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
    m_TaskLabel->setText(title);
    m_Stop->show();
    m_Stop->setEnabled(true);
    m_TaskProgress->show();
    m_TaskProgress->setRange(0, 0);
    m_OutputActions->hide();
    m_OutputSign->hide();
    m_OutputInstall->show();
    m_OutputPath.clear();
    m_BuildErrors->clear();
    m_BuildErrors->hide();
    m_TaskBadge->show();
    m_TaskBar->show();
    m_DockConsole->show();
    m_DockConsole->raise();
    m_StatusMessage->setText(title);
    auto result = std::make_shared<ToolTask::Result>(ToolTask::Failed);
    m_Task = QThread::create([this, job, result] {
        auto thread = QThread::currentThread();
        auto report = [this, thread](int value, const QString &message) {
            QMetaObject::invokeMethod(this, [this, thread, value, message] {
                if (thread != m_Task || !m_Stop->isEnabled()) return;
                m_TaskLabel->setText(message);
                m_TaskProgress->setRange(0, 100);
                m_TaskProgress->setValue(value);
            }, Qt::QueuedConnection);
        };
        const bool ok = job(report);
        *result = thread->isInterruptionRequested() ? ToolTask::Cancelled : ok ? ToolTask::Succeeded : ToolTask::Failed;
    });
    updateBuildActions();
    connect(m_Task, &QThread::finished, this, [this, finish, result] {
        m_Task->wait();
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
        auto item = new QTreeWidgetItem(m_BuildErrors, {
            tr("%1  ·  Line %2    %3").arg(info.fileName(), match.captured(2), detail)
        });
        item->setData(0, Qt::UserRole, info.absoluteFilePath());
        item->setData(0, Qt::UserRole + 1, match.captured(2).toInt());
        item->setIcon(0, Studio::icon("error"));
        item->setToolTip(0, tr("Open %1 at line %2").arg(relative, match.captured(2)));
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
    const bool deploy = mode == BuildMode::Deploy;
    const bool sign = mode == BuildMode::Sign;
    BuildDialog options(folder, apktoolMajor(), this, mode);
    if (options.exec() != QDialog::Accepted || mode == BuildMode::Configure) return;
    const auto arguments = options.arguments();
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
    struct BuildResult { QString output, error; };
    auto data = std::make_shared<BuildResult>();
    startTask(deploy ? tr("Build, sign and install") : sign ? tr("Build and sign") : tr("Building APK…"), folder,
        [=](const ToolTask::Progress &report) {
            if (deploy) return ApkRecompileWorker::deploy(folder, arguments, serial, report, data->output, data->error);
            if (sign) return ApkRecompileWorker::buildSigned(folder, arguments, report, data->output, data->error);
            return ApkRecompileWorker::build(folder, arguments, data->output, data->error);
        }, [this, folder, data, deploy, sign, serial](ToolTask::Result result) {
            if (!data->output.isEmpty() && QFileInfo(data->output).isFile()) {
                m_OutputPath = data->output;
                m_OutputSign->setVisible(!deploy && !sign);
                m_OutputInstall->setVisible(deploy || sign);
                refreshBuildOutput(folder, m_OutputPath);
            }
            if (result == ToolTask::Cancelled) return tr("Build cancelled.");
            if (result == ToolTask::Failed) return data->error.isEmpty() ? tr("Build failed. See Console.") : data->error;
            return deploy ? tr("Installed on %1.").arg(serial) : tr("Built %1").arg(QFileInfo(m_OutputPath).fileName());
        });
}

void MainWindow::installApk(const QString &path)
{
    if (m_Task || !QFileInfo(path).isFile()) return;
    DeviceSelectionDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted) return;
    const auto device = dialog.selectedDeviceSerial();
    if (device.isEmpty()) return;
    startTask(tr("Installing APK…"), {}, [path, device](const ToolTask::Progress &) {
        return AdbInstallWorker(path, device).install();
    }, [device](ToolTask::Result result) {
        return result == ToolTask::Cancelled ? tr("Installation cancelled.")
            : result == ToolTask::Succeeded ? tr("Installed on %1").arg(device) : tr("Installation failed. See Console.");
    });
}
