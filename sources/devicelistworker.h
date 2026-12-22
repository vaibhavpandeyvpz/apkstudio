#ifndef DEVICELISTWORKER_H
#define DEVICELISTWORKER_H

#include <QList>
#include <QFuture>
#include <QObject>
#include <QString>

struct DeviceInfo {
    QString serial;
    QString status;
    QString model;
    QString androidSdkVersion;
    QString androidVersion;
    QString transport;
    bool fastboot = false;
    bool online() const { return !fastboot && status == "device"; }
    bool canTransfer() const { return online() || (!fastboot && status == "recovery"); }
    bool canReboot() const { return canTransfer() || status == "bootloader"; }
    QString stateLabel() const;
};

class DeviceListWorker : public QObject
{
    Q_OBJECT
public:
    struct Result {
        QList<DeviceInfo> devices;
        QString error;
    };
    static QFuture<Result> query(bool details);
    static DeviceInfo parseDeviceLine(const QString &line, bool fastboot = false);
    static bool readSnapshot(QByteArray &buffer, QList<DeviceInfo> &devices);
private:
    static QString getDeviceProperty(const QString &serial, const QString &property);
};

#endif // DEVICELISTWORKER_H

