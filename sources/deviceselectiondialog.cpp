#include "studio.h"
#include <QAbstractItemView>
#include <QDebug>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QTimer>
#include <QSettings>
#include <QPushButton>
#include <QThread>
#include <QVBoxLayout>
#include "deviceselectiondialog.h"
#include "devicelistworker.h"

DeviceSelectionDialog::DeviceSelectionDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Select device"));
    setMinimumSize(480, 240);
    resize(620, 300);

    auto layout = Studio::dialogLayout(this);
    
    m_DeviceTree = new QTreeWidget(this);
    m_DeviceTree->setAccessibleName(tr("Connected devices"));
    m_DeviceTree->setAlternatingRowColors(true);
    m_DeviceTree->setHeaderLabels(QStringList() << tr("ID") << tr("Model") << tr("SDK version") << tr("Platform version") << tr("Status"));
    m_DeviceTree->setRootIsDecorated(false);
    m_DeviceTree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_DeviceTree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_DeviceTree->header()->setStretchLastSection(false);
    m_DeviceTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_DeviceTree->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_DeviceTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_DeviceTree->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_DeviceTree->header()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    layout->addWidget(m_DeviceTree);
    layout->addWidget(m_Status = new QLabel);
    m_Status->setTextFormat(Qt::PlainText);
    m_Status->setProperty("secondary", true);
    m_Status->setWordWrap(true);
    connect(this, &QDialog::finished, &m_Query, &QFutureWatcherBase::cancel);
    connect(&m_Query, &QFutureWatcherBase::finished, this, [this] {
        m_RefreshButton->setEnabled(true);
        if (m_Query.isCanceled()) return;
        const auto result = m_Query.result();
        m_Devices = result.devices;
        populateDeviceList(m_Devices);
        m_Status->setText(!result.error.isEmpty() ? result.error : m_Devices.isEmpty()
            ? tr("Connect a device with USB debugging enabled, then select Refresh.")
            : tr("Choose a connected and authorized device."));
    });

    // Create buttons in order: Refresh, Install, Cancel
    m_RefreshButton = new QPushButton(Studio::icon("refresh"), tr("Refresh"), this);
    m_RefreshButton->setAutoDefault(false);
    m_InstallButton = new QPushButton(tr("Install"), this);
    connect(this, &QDialog::accepted, this, [this] { QSettings().setValue("last_device", selectedDeviceSerial()); });
    auto cancelButton = new QPushButton(tr("Cancel"), this);
    
    m_InstallButton->setDefault(true);
    m_InstallButton->setEnabled(false);
    
    connect(m_RefreshButton, &QPushButton::clicked, this, &DeviceSelectionDialog::refreshDevices);
    connect(m_InstallButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    
    connect(m_DeviceTree, &QTreeWidget::itemSelectionChanged, this, &DeviceSelectionDialog::updateInstallButtonState);
    
    // Layout buttons in order: Refresh, Install, Cancel
    auto buttonLayout = new QHBoxLayout();
    buttonLayout->addWidget(m_RefreshButton);
    buttonLayout->addStretch();
    buttonLayout->addWidget(m_InstallButton);
    buttonLayout->addWidget(cancelButton);
    
    layout->addLayout(buttonLayout);

    QTimer::singleShot(0, this, &DeviceSelectionDialog::refreshDevices);
}

QString DeviceSelectionDialog::selectedDeviceSerial() const
{
    auto selected = m_DeviceTree->selectedItems();
    if (selected.isEmpty()) {
        return QString();
    }
    return selected.first()->data(0, Qt::UserRole).toString();
}

void DeviceSelectionDialog::refreshDevices()
{
    m_DeviceTree->clear();
    m_Devices.clear();
    m_RefreshButton->setEnabled(false);
    m_InstallButton->setEnabled(false);
    m_Status->setText(tr("Looking for connected devices…"));
    m_Query.cancel();
    m_Query.setFuture(DeviceListWorker::query(true));
}

void DeviceSelectionDialog::populateDeviceList(const QList<DeviceInfo> &devices)
{
    for (const DeviceInfo &device : devices) {
        auto item = new QTreeWidgetItem(m_DeviceTree);
        item->setData(0, Qt::UserRole, device.serial);
        item->setText(0, device.serial);
        item->setText(1, device.model.isEmpty() ? tr("Unknown") : device.model);
        item->setText(2, device.androidSdkVersion.isEmpty() ? tr("Unknown") : device.androidSdkVersion);
        item->setText(3, device.androidVersion.isEmpty() ? tr("Unknown") : device.androidVersion);
        item->setText(4, translateStatus(device.status));
    }
    
    if (m_DeviceTree->topLevelItemCount() > 0) {
        auto target = m_DeviceTree->topLevelItem(0);
        const auto preferred = QSettings().value("last_device").toString();
        for (int i = 0; i < m_DeviceTree->topLevelItemCount(); ++i) {
            auto item = m_DeviceTree->topLevelItem(i);
            if (m_Devices.at(i).status != "device") continue;
            target = item;
            if (item->text(0) == preferred || preferred.isEmpty()) break;
        }
        m_DeviceTree->setCurrentItem(target);
    }
    
    updateInstallButtonState();
}

void DeviceSelectionDialog::updateInstallButtonState()
{
    auto selected = m_DeviceTree->selectedItems();
    if (selected.isEmpty()) {
        m_InstallButton->setEnabled(false);
        return;
    }
    QString serial = selected.first()->data(0, Qt::UserRole).toString();
    // Find the device and check if it's in "device" status
    bool canInstall = false;
    for (const DeviceInfo &device : m_Devices) {
        if (device.serial == serial && device.status == "device") {
            canInstall = true;
            break;
        }
    }
    m_InstallButton->setEnabled(canInstall);
}

QString DeviceSelectionDialog::translateStatus(const QString &status) const
{
    if (status == "device") {
        return tr("Connected");
    } else if (status == "offline") {
        return tr("Offline");
    } else if (status == "unauthorized") {
        return tr("Unauthorized");
    } else if (status == "bootloader") {
        return tr("Bootloader");
    } else if (status == "recovery") {
        return tr("Recovery");
    } else if (status == "sideload") {
        return tr("Sideload");
    } else if (status == "authorizing") {
        return tr("Authorizing");
    } else if (status == "no permissions") {
        return tr("No Permissions");
    } else if (status == "host") {
        return tr("Host");
    } else {
        // Return capitalized version of unknown status
        if (status.isEmpty()) {
            return tr("Unknown");
        }
        return status.at(0).toUpper() + status.mid(1);
    }
}
