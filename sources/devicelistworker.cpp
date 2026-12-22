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
            const auto process = ProcessUtils::runCommand(adb, {"devices", "-l"});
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
                    if (details && device.status == "device") {
                        if (device.model.isEmpty()) device.model = getDeviceProperty(device.serial, "ro.product.model");
                        if (!task.isCanceled()) device.androidSdkVersion = getDeviceProperty(device.serial, "ro.build.version.sdk");
                        if (!task.isCanceled()) device.androidVersion = getDeviceProperty(device.serial, "ro.build.version.release");
                    }
                    result.devices.append(device);
                }
            }
        }
        if (!task.isCanceled()) task.addResult(std::move(result));
        task.finish();
    });
    return future;
}

DeviceInfo DeviceListWorker::parseDeviceLine(const QString &line)
{
    DeviceInfo device;
    
    // Format: SERIAL    STATUS [PROPERTY:VALUE]...
    // Example: emulator-5554    device product:sdk_gphone64_arm64 model:sdk_gphone64_arm64 device:emu64xa
    QRegularExpression regex(R"(^(\S+)\s+(\S+)(?:\s+(.+))?$)");
    QRegularExpressionMatch match = regex.match(line);
    
    if (match.hasMatch()) {
        device.serial = match.captured(1);
        device.status = match.captured(2);
        
        // Parse properties from the rest of the line
        QString properties = match.captured(3);
        if (!properties.isEmpty()) {
            QRegularExpression propRegex(R"((\w+):([^\s]+))");
            QRegularExpressionMatchIterator propIter = propRegex.globalMatch(properties);
            while (propIter.hasNext()) {
                QRegularExpressionMatch propMatch = propIter.next();
                QString key = propMatch.captured(1);
                QString value = propMatch.captured(2);
                if (key == "model") {
                    device.model = value;
                }
            }
        }
    }
    
    return device;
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

