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
private:
    static DeviceInfo parseDeviceLine(const QString &line);
    static QString getDeviceProperty(const QString &serial, const QString &property);
};

#endif // DEVICELISTWORKER_H

