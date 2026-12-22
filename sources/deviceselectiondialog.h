#ifndef DEVICESELECTIONDIALOG_H
#define DEVICESELECTIONDIALOG_H

#include <QDialog>
#include <QList>
#include <QFutureWatcher>
#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QTreeWidget>
#include "devicelistworker.h"

class DeviceSelectionDialog : public QDialog
{
    Q_OBJECT
public:
    explicit DeviceSelectionDialog(QWidget *parent = nullptr);
    QString selectedDeviceSerial() const;
    void refreshDevices();
private:
    QFutureWatcher<DeviceListWorker::Result> m_Query;
    QLabel *m_Status;
    QTreeWidget *m_DeviceTree;
    QPushButton *m_InstallButton;
    QPushButton *m_RefreshButton;
    QList<DeviceInfo> m_Devices;
    void populateDeviceList(const QList<DeviceInfo> &devices);
    void updateInstallButtonState();
    QString translateStatus(const QString &status) const;
};

#endif // DEVICESELECTIONDIALOG_H

