#include "devicemanager.h"
#include "deviceconsole.h"
#include "deviceexplorer.h"
#include "processutils.h"
#include "studio.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QToolButton>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
void stopProcess(QProcess &process)
{
    if (process.state() != QProcess::NotRunning) {
        const QSignalBlocker block(process);
        process.kill();
        process.waitForFinished(1000);
    }
}

QString fastbootPath(const QString &adb)
{
    const QFileInfo tool(QFileInfo(adb).dir(),
#ifdef Q_OS_WIN
                         "fastboot.exe"
#else
                         "fastboot"
#endif
    );
    return tool.isFile() && tool.isExecutable() ? tool.absoluteFilePath() : QString();
}

QLabel *plainLabel()
{
    auto label = new QLabel;
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return label;
}
}

DeviceManager::DeviceManager(QWidget *parent) : QWidget(parent)
{
    setObjectName("DockBody");
    m_Refresh = new QAction(Studio::icon("refresh"), tr("Refresh devices"), this);
    m_Refresh->setShortcut(Qt::Key_F5);
    m_Refresh->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    addAction(m_Refresh);
    connect(m_Refresh, &QAction::triggered, this, &DeviceManager::refresh);
    m_Settings = new QAction(Studio::icon("settings"), tr("Configure ADB"), this);

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 0, 10, 10);
    layout->setSpacing(8);
    m_List = new QTreeWidget;
    m_List->setObjectName("Devices");
    m_List->setAccessibleName(tr("Connected devices"));
    m_List->setHeaderLabels({tr("Serial"), tr("Status")});
    m_List->setRootIsDecorated(false);
    m_List->setUniformRowHeights(true);
    m_List->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_List->header()->setStretchLastSection(false);
    m_List->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_List->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_List->setTextElideMode(Qt::ElideMiddle);
    m_List->setMinimumHeight(86);
    layout->addWidget(m_List, 1);
    m_Empty = new QWidget;
    auto empty = new QVBoxLayout(m_Empty);
    empty->addStretch();
    auto symbol = new QLabel;
    symbol->setPixmap(Studio::icon("android").pixmap(QSize(30, 30), devicePixelRatioF(), QIcon::Normal, QIcon::On));
    empty->addWidget(symbol, 0, Qt::AlignCenter);
    m_EmptyTitle = plainLabel();
    m_EmptyTitle->setProperty("heading", true);
    m_EmptyHint = plainLabel();
    m_EmptyHint->setProperty("secondary", true);
    for (auto label : {m_EmptyTitle, m_EmptyHint}) {
        label->setAlignment(Qt::AlignCenter);
        empty->addWidget(label);
    }
    auto refreshButton = Studio::button(m_Refresh, m_Empty, true);
    m_Empty->setFocusProxy(refreshButton);
    empty->addWidget(refreshButton, 0, Qt::AlignCenter);
    empty->addWidget(Studio::button(m_Settings, m_Empty, true), 0, Qt::AlignCenter);
    empty->addStretch();
    layout->addWidget(m_Empty, 1);
    setMinimumWidth(276);
    setFocusProxy(m_List);
    m_Copy = new QAction(Studio::icon("content_copy"), tr("Copy serial"), m_List);
    m_Copy->setShortcut(QKeySequence::Copy);
    m_Copy->setShortcutContext(Qt::WidgetShortcut);
    m_List->addAction(m_Copy);
    m_List->setContextMenuPolicy(Qt::ActionsContextMenu);
    connect(m_Copy, &QAction::triggered, this, [this] {
        if (!selected().serial.isEmpty()) QApplication::clipboard()->setText(selected().serial);
    });
    m_Details = plainLabel();
    m_Details->setProperty("heading", true);
    m_Details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_Details);
    m_Hint = plainLabel();
    m_Hint->setProperty("secondary", true);
    layout->addWidget(m_Hint);
    auto actions = new QGridLayout;
    actions->setSpacing(6);
    layout->addLayout(actions);
    const auto button = [actions](int row, int column, const QString &icon, const QString &text) {
        auto action = new QPushButton(Studio::icon(icon), text);
        action->setIconSize({16, 16});
        actions->addWidget(action, row, column);
        actions->setColumnStretch(column, 1);
        return action;
    };
    m_Browse = new QPushButton(Studio::icon("folder_open"), tr("Browse files…"));
    m_Browse->setObjectName("BrowseDevice");
    actions->addWidget(m_Browse, 0, 0);
    m_Apps = button(0, 1, "list_alt", tr("Installed apps…"));
    m_Apps->setObjectName("InstalledApps");
    connect(m_Apps, &QPushButton::clicked, this, [this] {
        const auto device = selected();
        if (device.online()) emit applicationsRequested(device.serial);
    });
    m_Install = button(1, 0, "package_2", tr("Install APK…"));
    m_Shell = button(1, 1, "terminal", tr("Open shell"));
    m_Shell->setToolTip(tr("Start an interactive device shell in a new terminal window"));
    m_Push = button(2, 0, "upload", tr("Push files…"));
    m_Pull = button(2, 1, "download", tr("Pull files…"));
    m_Target = button(3, 0, "my_location", tr("Use for builds"));
    m_Target->setToolTip(tr("Remember this device for build and install"));
    m_Reboot = button(3, 1, "restart", tr("Reboot"));
    m_Logs = button(4, 0, "list_alt", tr("Logcat"));
    m_Info = button(4, 1, "info", tr("Device info…"));
    m_Capture = button(5, 0, "image", tr("Screenshot…"));
    m_Record = button(5, 1, "play_arrow", tr("Record screen…"));
    connect(m_Logs,&QPushButton::clicked,this,[this] { emit logsRequested(selected().serial); });
    connect(m_Info,&QPushButton::clicked,this,[this] { DeviceConsole::details(this,selected().serial,false); });
    connect(m_Capture,&QPushButton::clicked,this,[this] { DeviceConsole::details(this,selected().serial,true); });
    connect(m_Record,&QPushButton::clicked,this,[this] { DeviceConsole::record(this,selected().serial); });
    auto menu = new QMenu(m_Reboot);
    m_Reboot->setMenu(menu);
    const auto mode = [this, menu](const QString &name, const QString &label) {
        const auto action = menu->addAction(label + "…", this, [this, name, label] { reboot(name, label); });
        action->setData(name);
    };
    mode({}, tr("System"));
    mode("recovery", tr("Recovery"));
    mode("bootloader", tr("Bootloader"));
    mode("fastboot", tr("Fastboot"));
    mode("sideload", tr("Sideload"));
    connect(m_Install, &QPushButton::clicked, this, &DeviceManager::install);
    connect(m_Shell, &QPushButton::clicked, this, &DeviceManager::openShell);
    connect(m_Browse, &QPushButton::clicked, this, &DeviceManager::browseFiles);
    connect(m_Push, &QPushButton::clicked, this, [this] { push(); });
    connect(m_Pull, &QPushButton::clicked, this, [this] { pull(); });
    connect(m_Target, &QPushButton::clicked, this, [this] {
        const auto device = selected();
        if (!device.online()) return;
        QSettings().setValue("last_device", device.serial);
        emit targetChanged();
    });
    connect(m_List, &QTreeWidget::currentItemChanged, this, [this] {
        m_Selected = selected().serial;
        loadDetails();
    });

    m_Retry.setSingleShot(true);
    connect(&m_Retry, &QTimer::timeout, this, &DeviceManager::refresh);
    const auto lost = [this] {
        m_Error = tr("ADB disconnected. Retrying…");
        m_Devices.clear();
        rebuildList();
        m_Retry.start(4000);
    };
    connect(&m_Tracker, &QProcess::errorOccurred, this, lost);
    connect(&m_Tracker, &QProcess::finished, this, lost);
    connect(&m_Tracker, &QProcess::readyReadStandardOutput, this, [this] {
        m_Buffer += m_Tracker.readAllStandardOutput();
        bool changed = false;
        while (DeviceListWorker::readSnapshot(m_Buffer, m_Devices)) changed = true;
        if (changed) {
            m_Retry.stop();
            m_Error.clear();
            rebuildList();
        }
        if (m_Buffer.size() > 65539) refresh();
    });
    connect(&m_Scan, &QTimer::timeout, this, &DeviceManager::scanFastboot);
    connect(&m_Fastboot, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        QList<DeviceInfo> next;
        if (status == QProcess::NormalExit && code == 0) {
            for (const auto &line : QString::fromUtf8(m_Fastboot.readAllStandardOutput()).split('\n')) {
                auto device = DeviceListWorker::parseDeviceLine(line, true);
                if (!device.serial.isEmpty()) next.append(device);
            }
        }
        if (next.isEmpty() && m_Bootloaders.isEmpty()) return;
        m_Bootloaders = next;
        rebuildList();
    });
    m_Timeout.setSingleShot(true);
    connect(&m_Timeout, &QTimer::timeout, &m_Properties, &QProcess::kill);
    connect(&m_Properties, &QProcess::finished, this, [this](int code) {
        m_Timeout.stop();
        const auto device = selected();
        if (code || !device.online()) return;
        QString model = device.model, version, api;
        for (const auto &line : QString::fromUtf8(m_Properties.readAllStandardOutput()).split('\n')) {
            const auto value = line.section("]: [", 1).trimmed().chopped(1);
            if (line.startsWith("[ro.product.model]")) model = value;
            if (line.startsWith("[ro.build.version.release]")) version = value;
            if (line.startsWith("[ro.build.version.sdk]")) api = value;
        }
        QStringList details;
        if (!model.isEmpty()) m_Details->setText(model);
        if (!version.isEmpty()) details << tr("Android %1").arg(version);
        if (!api.isEmpty()) details << tr("API %1").arg(api);
        m_Version = details.join("  ·  ");
        updateActions();
    });
    updateActions();
}

DeviceManager::~DeviceManager()
{
    stopMonitoring();
}

void DeviceManager::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refresh();
}

void DeviceManager::hideEvent(QHideEvent *event)
{
    if (!m_Explorer || !m_Explorer->isVisible()) stopMonitoring();
    QWidget::hideEvent(event);
}

void DeviceManager::stopMonitoring()
{
    m_Retry.stop();
    m_Scan.stop();
    m_Timeout.stop();
    stopProcess(m_Properties);
    stopProcess(m_Tracker);
    stopProcess(m_Fastboot);
}

void DeviceManager::refresh()
{
    if (!isVisible() && (!m_Explorer || !m_Explorer->isVisible())) return;
    stopMonitoring();
    m_Buffer.clear();
    m_Devices.clear();
    m_Bootloaders.clear();
    m_Adb = ProcessUtils::adbExe();
    m_Error = m_Adb.isEmpty() ? tr("Choose ADB in Settings → Binaries.") : tr("Looking for devices…");
    rebuildList();
    if (m_Adb.isEmpty()) return;
    m_Tracker.start(m_Adb, {"track-devices", "-l"});
    m_Retry.start(10000);
    m_FastbootPath = fastbootPath(m_Adb);
    if (!m_FastbootPath.isEmpty()) {
        scanFastboot();
        m_Scan.start(5000);
    }
}

void DeviceManager::scanFastboot()
{
    if (m_Fastboot.state() != QProcess::NotRunning) {
        m_Fastboot.kill();
        return;
    }
    m_Fastboot.start(m_FastbootPath, {"devices"});
}

void DeviceManager::rebuildList()
{
    const QSignalBlocker block(m_List);
    m_List->clear();
    const auto preferred = QSettings().value("last_device").toString();
    QTreeWidgetItem *target = nullptr;
    QSet<QString> serials;
    for (const auto &device : m_Devices + m_Bootloaders) {
        // The old USB transport can linger briefly during a reboot.
        if (serials.contains(device.serial)) continue;
        serials.insert(device.serial);
        auto item = new QTreeWidgetItem(m_List, {device.serial, device.stateLabel()});
        item->setIcon(0, Studio::icon(device.online() ? "android" : device.canReboot() ? "memory" : "warning"));
        item->setToolTip(0, device.model.isEmpty() ? device.serial : device.model + "\n" + device.serial);
        item->setToolTip(1, device.fastboot ? tr("Fastboot") : tr("ADB · %1").arg(device.status));
        if (device.serial == m_Selected || (m_Selected.isEmpty() && device.serial == preferred)) target = item;
    }
    if (!target && m_Selected.isEmpty() && m_List->topLevelItemCount()) target = m_List->topLevelItem(0);
    m_List->setCurrentItem(target);
    if (target) m_Selected = target->text(0);
    loadDetails();
}

DeviceInfo DeviceManager::selected() const
{
    const auto item = m_List->currentItem();
    if (item) {
        for (const auto &device : m_Devices + m_Bootloaders) {
            if (device.serial == item->text(0)) return device;
        }
    }
    return {};
}

void DeviceManager::loadDetails()
{
    m_Timeout.stop();
    stopProcess(m_Properties);
    m_Version.clear();
    updateActions();
    const auto device = selected();
    if (device.serial.isEmpty()) {
        m_Details->setText(tr("Select a device"));
    } else {
        m_Details->setText(device.model.isEmpty() ? device.serial : device.model);
    }
    if (device.online()) {
        m_Properties.start(m_Adb, {"-s", device.serial, "shell", "getprop"});
        m_Timeout.start(5000);
    }
}

void DeviceManager::setBusy(bool busy)
{
    if (m_Busy == busy && !isVisible() && (!m_Explorer || !m_Explorer->isVisible())) return;
    m_Busy = busy;
    updateActions();
}

void DeviceManager::updateActions()
{
    const auto device = selected();
    const bool empty = m_List->topLevelItemCount() == 0;
    m_Empty->setVisible(empty);
    m_List->setVisible(!empty);
    m_Details->setVisible(!empty);
    for (auto button : {m_Apps, m_Browse, m_Install, m_Push, m_Pull, m_Shell, m_Reboot, m_Target}) button->setVisible(!empty);
    setFocusProxy(empty ? m_Empty : m_List);
    const bool target = device.online() && device.serial == QSettings().value("last_device").toString();
    for (auto b : {m_Logs,m_Info,m_Capture,m_Record}) {
        b->setVisible(!empty);
        b->setEnabled(device.online());
    }
    m_Browse->setEnabled(device.canTransfer());
    m_Apps->setEnabled(device.online() && !m_Busy);
    if (m_Explorer && m_Explorer->isVisible()) m_Explorer->sync();
    m_Install->setEnabled(!m_Busy && device.online());
    m_Shell->setEnabled(device.canTransfer());
    m_Push->setEnabled(!m_Busy && device.canTransfer());
    m_Pull->setEnabled(!m_Busy && device.canTransfer());
    m_Reboot->setEnabled(!m_Busy && device.canReboot());
    for (auto action : m_Reboot->menu()->actions()) {
        const auto mode = action->data().toString();
        action->setVisible(!device.fastboot || mode.isEmpty() || mode == "bootloader");
    }
    m_Copy->setEnabled(!device.serial.isEmpty());
    m_Settings->setEnabled(!m_Busy);
    m_Target->setEnabled(!m_Busy && device.online() && !target);
    m_Target->setText(target ? tr("Build target") : tr("Use for builds"));
    m_Target->setIcon(Studio::icon(target ? "check" : "my_location"));
    QString hint = m_Version;
    if (device.serial.isEmpty()) {
        hint = !m_Error.isEmpty() ? m_Error : m_List->topLevelItemCount()
            ? tr("The previous device disconnected. Choose a device above.")
            : tr("Start an emulator or connect a device with USB debugging enabled.");
    } else if (device.status == "unauthorized" || device.status == "authorizing") {
        hint = tr("Unlock the device and approve the USB debugging request.");
    } else if (device.status == "offline") {
        hint = tr("Waiting for the device. Reconnect it if it stays offline.");
    } else if (device.status == "no permissions") {
        hint = tr("Check your USB permissions, then reconnect the device.");
    } else if (device.fastboot) {
        hint = tr("Fastboot connection. Reboot to System to use ADB.");
    } else if (device.status == "recovery") {
        hint = tr("Shell and file access depend on the recovery environment.");
    } else if (!device.online()) {
        hint = tr("Return to System to use all device actions.");
    } else if (m_Busy) {
        hint = tr("Task in progress. See Console for details.");
    }
    if (empty) {
        m_EmptyTitle->setText(m_Error.isEmpty() ? tr("No devices connected") : tr("Device discovery"));
        m_EmptyHint->setText(hint);
    }
    m_Hint->setText(hint);
    m_Hint->setVisible(!empty && !hint.isEmpty());
}

bool DeviceManager::stillAvailable(const DeviceInfo &device)
{
    const auto now = selected();
    if (!m_Busy && device.serial == now.serial && device.status == now.status
            && device.transport == now.transport && device.fastboot == now.fastboot) return true;
    QMessageBox::warning(this, tr("Device unavailable"), tr("The device or task changed. Check the selection and try again."));
    return false;
}

void DeviceManager::browseFiles()
{
    if (!selected().canTransfer()) return;
    if (!m_Explorer) {
        m_Explorer = new DeviceExplorer(this);
        connect(m_Explorer, &QDialog::finished, this, [this] {
            if (!isVisible()) stopMonitoring();
        });
    }
    m_Explorer->show();
    m_Explorer->sync();
    m_Explorer->raise();
    m_Explorer->activateWindow();
}

void DeviceManager::install()
{
    const auto device = selected();
    if (!device.online()) return;
    const auto apk = QFileDialog::getOpenFileName(this, tr("Install APK on %1").arg(device.serial),
        QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), tr("Android packages (*.apk)"));
    if (!apk.isEmpty() && stillAvailable(device)) emit installRequested(apk, device.serial);
}

void DeviceManager::openShell()
{
    const auto device = selected();
    if (!device.canTransfer()) return;
    const QStringList args{"-s", device.serial, "shell"};
    bool started = false;
#ifdef Q_OS_WIN
    // Let Windows allocate a fresh interactive console. No command interpreter
    // parses the executable path or the USB serial.
    QProcess shell;
    shell.setProgram(m_Adb);
    shell.setArguments(args);
    shell.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *options) {
        options->flags &= ~(DETACHED_PROCESS | CREATE_NO_WINDOW);
        options->flags |= CREATE_NEW_CONSOLE;
        options->startupInfo->dwFlags &= ~(STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW);
    });
    started = shell.startDetached();
#elif defined(Q_OS_MACOS)
    const QString script = "on run argv\n"
        "set cmd to quoted form of (item 1 of argv) & \" -s \" & quoted form of (item 2 of argv) & \" shell\"\n"
        "tell application \"Terminal\"\nactivate\ndo script cmd\nend tell\nend run";
    started = QProcess::startDetached("/usr/bin/osascript", {"-e", script, m_Adb, device.serial});
#else
    for (const auto &name : QStringList{"x-terminal-emulator", "gnome-terminal", "konsole", "xterm"}) {
        const auto terminal = QStandardPaths::findExecutable(name);
        if (terminal.isEmpty()) continue;
        QStringList command{name == "gnome-terminal" ? "--" : "-e", m_Adb};
        if (QProcess::startDetached(terminal, command + args)) {
            started = true;
            break;
        }
    }
#endif
    if (!started) QMessageBox::warning(this, tr("Open shell"), tr("Could not open an external terminal. Check ADB and your terminal installation."));
}

void DeviceManager::reboot(const QString &mode, const QString &label)
{
    const auto device = selected();
    if (!device.canReboot()) return;
    QMessageBox prompt(QMessageBox::Question, tr("Reboot device"),
        tr("Reboot %1 into %2?").arg(device.serial, label), QMessageBox::Cancel, this);
    prompt.setTextFormat(Qt::PlainText);
    prompt.setInformativeText(tr("This interrupts active sessions. The device may disconnect until it returns to System."));
    const auto confirm = prompt.addButton(tr("Reboot"), QMessageBox::AcceptRole);
    prompt.setDefaultButton(QMessageBox::Cancel);
    prompt.exec();
    if (prompt.clickedButton() != confirm || !stillAvailable(device)) return;
    const auto program = device.fastboot ? m_FastbootPath : m_Adb;
    QStringList args{"-s", device.serial, "reboot"};
    if (!mode.isEmpty()) args << mode;
    emit taskRequested(tr("Reboot to %1").arg(label), device.serial, [program, args](const ToolTask::Progress &) {
        return ProcessUtils::runCommand(program, args, 30).code == 0;
    });
}
