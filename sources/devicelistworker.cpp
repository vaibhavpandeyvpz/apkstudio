#include <QDebug>
#include <QRegularExpression>
#include "devicelistworker.h"
#include "processutils.h"

#include <QPromise>
#include <QThreadPool>

QFuture<DeviceListWorker::Result> DeviceListWorker::query(bool details)
{
    QPromise<Result> task;
    task.start();
    auto future = task.future();
    const auto adb = ProcessUtils::adbExe();
    QThreadPool::globalInstance()->start([adb, details, task = std::move(task)]() mutable {
        Result result;
        if (adb.isEmpty()) {
            result.error = tr("Configure ADB in Settings → Binaries.");
        } else {
            const auto process = ProcessUtils::runCommand(adb, {"devices", "-l"}, 15);
            if (process.code != 0) {
                result.error = tr("Could not list devices. Check ADB in Settings.");
            } else {
                bool header = false;
                for (const auto &line : process.output) {
                    if (task.isCanceled()) break;
                    if (!header) {
                        header = line.trimmed().startsWith("List of devices");
                        continue;
                    }
                    auto device = parseDeviceLine(line.trimmed());
                    if (device.serial.isEmpty()) continue;
                    if (details && device.online()) {
                        if (device.model.isEmpty()) device.model = getDeviceProperty(device.serial, "ro.product.model");
                        if (!task.isCanceled()) device.androidSdkVersion = getDeviceProperty(device.serial, "ro.build.version.sdk");
                        if (!task.isCanceled()) device.androidVersion = getDeviceProperty(device.serial, "ro.build.version.release");
                    }
                    result.devices.append(device);
                }
                if (!header) result.error = tr("ADB returned an unreadable device list. Check the platform tools.");
            }
        }
        if (!task.isCanceled()) task.addResult(std::move(result));
        task.finish();
    });
    return future;
}

DeviceInfo DeviceListWorker::parseDeviceLine(const QString &line, bool fastboot)
{
    DeviceInfo device;
    static const QRegularExpression pattern(R"(^(\S+)\s+(no permissions|\S+)(?:\s+(.*))?$)");
    const auto match = pattern.match(line.trimmed());
    if (!match.hasMatch() || match.captured(1) == "*" || match.captured(1) == "List") return {};
    device.serial = match.captured(1);
    device.status = match.captured(2);
    if (fastboot) {
        if (device.status != "fastboot" && device.status != "no permissions") return {};
        device.fastboot = true;
        if (device.status == "fastboot") device.status = "bootloader";
    }
    const auto properties = match.captured(3).split(' ', Qt::SkipEmptyParts);
    for (const auto &property : properties) {
        if (property.startsWith("model:")) device.model = property.mid(6).replace('_', ' ');
        if (property.startsWith("transport_id:")) device.transport = property.mid(13);
    }
    return device;
}

// track-devices -l streams snapshots with a four-character ASCII hex byte count.
// A readyRead notification can contain a partial frame or several frames.
bool DeviceListWorker::readSnapshot(QByteArray &buffer, QList<DeviceInfo> &devices)
{
    // Windows clients can write CRLF after computing the length with LF.
    buffer.replace("\r", "");
    if (buffer.size() < 4) return false;
    bool ok = false;
    const int length = buffer.left(4).toInt(&ok, 16);
    if (!ok || length < 0 || buffer.size() < length + 4) return false;
    const auto lines = QString::fromUtf8(buffer.constData() + 4, length).split('\n', Qt::SkipEmptyParts);
    buffer.remove(0, 4 + length);
    devices.clear();
    for (const auto &line : lines) {
        auto device = parseDeviceLine(line);
        if (!device.serial.isEmpty()) devices.append(device);
    }
    return true;
}

QString DeviceListWorker::getDeviceProperty(const QString &serial, const QString &property)
{
    const QString adb = ProcessUtils::adbExe();
    if (adb.isEmpty()) {
        return QString();
    }

    QStringList args;
    args << "-s" << serial << "shell" << "getprop" << property;
    ProcessResult result = ProcessUtils::runCommand(adb, args, 5);
    
    if (result.code == 0 && !result.output.isEmpty()) {
        return result.output.first().trimmed();
    }
    
    return QString();
}

QString DeviceInfo::stateLabel() const
{
    if (status == "device") {
        return DeviceListWorker::tr("Connected");
    } else if (status == "fastboot") {
        return DeviceListWorker::tr("Fastboot");
    } else if (status == "offline") {
        return DeviceListWorker::tr("Offline");
    } else if (status == "unauthorized") {
        return DeviceListWorker::tr("Unauthorized");
    } else if (status == "bootloader") {
        return DeviceListWorker::tr("Bootloader");
    } else if (status == "recovery") {
        return DeviceListWorker::tr("Recovery");
    } else if (status == "sideload") {
        return DeviceListWorker::tr("Sideload");
    } else if (status == "authorizing") {
        return DeviceListWorker::tr("Authorizing");
    } else if (status == "no permissions") {
        return DeviceListWorker::tr("No permissions");
    } else if (status == "host") {
        return DeviceListWorker::tr("Host");
    } else {
        // Return capitalized version of unknown status
        if (status.isEmpty()) {
            return DeviceListWorker::tr("Unknown");
        }
        return status.at(0).toUpper() + status.mid(1);
    }
}
