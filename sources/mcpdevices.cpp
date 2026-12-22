#include "studiomcp.h"
#include "mcpschema.h"
#include "mainwindow.h"
#include "deviceexplorer.h"
#include "deviceconsole.h"
#include "packages.h"
#include "processutils.h"
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>

using namespace Mcp;

namespace
{
QStringList adb(const QString &serial, const QStringList &args)
{
    const auto result = ProcessUtils::runCommand(ProcessUtils::adbExe(), QStringList { "-s", serial } + args);
    if (result.code != 0) throw QString("ADB operation failed. Check the device and console_read.");
    return result.output;
}

QString remotePath(const Obj &a)
{
    const auto path = a["remote"].toString();
    if (!path.startsWith('/') || path.contains('\r') || path.contains('\n')
        || path.contains(QChar::ReplacementCharacter))
        throw QString("Expected an absolute Android path.");
    return path;
}
Obj application(const Packages::Installed &app)
{
    return { { "package", app.package }, { "system", app.system }, { "disabled", app.disabled },
        { "path", app.path }, { "user", app.user }, { "versionName", app.versionName },
        { "versionCode", app.version }, { "installed", app.installed }, { "updated", app.updated } };
}
}

void StudioMcp::deviceTools()
{
    const auto serial = str("Exact ADB device serial.");
    const auto package = str("Installed package name.");
    const auto remote = str("Absolute Android file path.");
    server.add("devices_list", "List connected ADB devices and their status. Poll task_status.", { }, { }, true,
        [this](const Obj &) {
            return submit(tr("List devices"), { }, [](const ToolTask::Progress &) -> Obj {
                const auto result = DeviceListWorker::query(true).result();
                if (!result.error.isEmpty()) throw result.error;
                Array devices;
                for (const auto &d : result.devices)
                    devices.append(Obj { { "serial", d.serial }, { "model", d.model }, { "state", d.status },
                        { "sdk", d.androidSdkVersion }, { "android", d.androidVersion },
                        { "transport", d.transport } });
                return { { "devices", devices } };
            });
        });
    server.add("device_view",
        "Show the native device manager, apps, logs, device details or capture dialogs. All except devices require "
        "a serial.",
        { { "serial", serial }, { "view", choice({ "devices", "apps", "logs", "info", "screenshot", "record" }) } },
        { "view" }, false, [this](const Obj &a) {
            const auto target = a["serial"].toString(), view = a["view"].toString();
            if (view != "devices" && target.isEmpty()) throw tr("Specify a device serial.");
            if (w->m_Task) throw tr("Wait for the current task.");
            QTimer::singleShot(0, this, [this, epoch = generation, view, target] {
                if (generation != epoch || w->m_Task) return;
                if (view == "info" || view == "screenshot")
                    DeviceConsole::details(w, target, view == "screenshot");
                else if (view == "record")
                    DeviceConsole::record(w, target);
                else if (view == "logs")
                    w->showLogs(target);
                else if (view == "apps")
                    w->installedApps(target);
                else {
                    w->m_DockDevices->show();
                    w->m_DockDevices->raise();
                }
            });
            return Obj { { "queued", true } };
        });
    server.add("device_apps", "List installed packages or load details for one package. Poll task_status.",
        paged({ { "serial", serial }, { "query", str("Package fragment.") }, { "package", package },
            { "kind", choice({ "all", "user", "system" }) } }),
        { "serial" }, true, [this](const Obj &a) {
            return submit(tr("Read installed apps"), { }, [a](const ToolTask::Progress &) -> Obj {
                const auto serial = a["serial"].toString(), kind = a["kind"].toString("all");
                QList<Packages::Installed> apps;
                QString error;
                if (!Packages::inventory(serial, apps, error)) throw error;
                Page page(a);
                for (const auto &app : apps) {
                    if (a.contains("package")) {
                        if (a["package"] != app.package) continue;
                        auto row = application(app);
                        row.insert("details", Packages::appDetails(serial, app, error).details);
                        if (!error.isEmpty()) row.insert("warning", error);
                        return row;
                    }
                    if (kind != "all" && app.system != (kind == "system")) continue;
                    if (app.package.contains(a["query"].toString(), Qt::CaseInsensitive)
                        && !page.add(application(app)))
                        break;
                }
                if (a.contains("package")) throw QString("Package not found.");
                return page.result();
            });
        });
    server.add("device_app_action",
        "Launch, stop, enable, disable or uninstall a user app. Confirm changes with the package name. Poll "
        "task_status.",
        { { "serial", serial }, { "package", package },
            { "action", choice({ "launch", "stop", "enable", "disable", "uninstall" }) },
            { "confirm", str("Repeat package name for stop, enable, disable or uninstall.") } },
        { "serial", "package", "action" }, false, [this](const Obj &a) {
            if (a["action"] != "launch" && a["confirm"] != a["package"]) throw tr("Package confirmation mismatch.");
            return submit(tr("Manage installed app"), { }, [a](const ToolTask::Progress &) -> Obj {
                const auto serial = a["serial"].toString(), action = a["action"].toString();
                QList<Packages::Installed> apps;
                QString error;
                if (!Packages::inventory(serial, apps, error)) throw error;
                for (const auto &app : apps) {
                    if (app.package != a["package"]) continue;
                    if (app.system && (action == "disable" || action == "uninstall"))
                        throw QString("Use the device manager to review system apps.");
                    if (!Packages::deviceAction(serial, app, action, error)) throw error;
                    return { { "action", action }, { "package", app.package } };
                }
                throw QString("Package not found.");
            });
        });
    server.add("device_pull_package",
        "Pull the installed base APK and splits to a new directory. Poll task_status.",
        { { "serial", serial }, { "package", package }, { "output", str("New absolute folder path.") } },
        { "serial", "package", "output" }, false, [this](const Obj &a) {
            const auto dest = local(a["output"].toString(), true, true);
            return submit(tr("Pull package"), { }, [=](const ToolTask::Progress &progress) -> Obj {
                QString error;
                if (!Packages::pull(a["serial"].toString(), a["package"].toString(), dest, progress, error))
                    throw error;
                return { { "output", dest } };
            });
        });
    server.add("device_files", "List an Android folder through ADB. Poll task_status.",
        paged({ { "serial", serial }, { "remote", remote } }), { "serial", "remote" }, true, [this](const Obj &a) {
            const auto path = remotePath(a);
            return submit(tr("Browse device files"), { }, [=](const ToolTask::Progress &) {
                const auto command = "cd " + DeviceFs::quote(path)
                    + " && find . -mindepth 1 -maxdepth 1 ! -name '*\n*' ! -name '*\r*' -exec stat -c '%A %s %Y %U "
                      "%G %n' {} +";
                const auto rows = adb(a["serial"].toString(), { "shell", "-T", command });
                Page page(a);
                for (const auto &f : DeviceFs::parse(rows.join('\n').toUtf8())) {
                    if (!page.add(Obj { { "name", f.name }, { "size", f.size }, { "permissions", f.permissions },
                            { "modified", f.modified }, { "owner", f.owner }, { "group", f.group } }))
                        break;
                }
                return page.result();
            });
        });
    server.add("device_transfer", "Push a file to a device or pull a file to a new local path. Poll task_status.",
        { { "serial", serial }, { "remote", remote }, { "path", str("Absolute local file path.") },
            { "direction", choice({ "push", "pull" }) },
            { "confirm", str("Repeat remote path before pushing. Existing device files may be overwritten.") } },
        { "serial", "remote", "path", "direction" }, false, [this](const Obj &a) {
            const auto serial = a["serial"].toString(), remote = remotePath(a);
            const bool pull = a["direction"] == "pull";
            if (!pull && a["confirm"] != remote) throw tr("Remote path confirmation mismatch.");
            const auto path = local(a["path"].toString(), false, pull);
            return submit(tr("Transfer device file"), { }, [=](const ToolTask::Progress &) -> Obj {
                if (pull) {
                    QTemporaryDir temp(QFileInfo(path).dir().filePath(".pull-XXXXXX"));
                    if (!temp.isValid()) throw temp.errorString();
                    const auto file = temp.filePath("data");
                    adb(serial, { "pull", remote, file });
                    if (!QFileInfo(file).isFile() || QFileInfo(file).isSymLink() || !QFile::rename(file, path))
                        throw QString("Could not publish the pulled file.");
                } else
                    adb(serial, { "push", path, remote });
                return { { "path", path }, { "remote", remote } };
            });
        });
    server.add("device_logs", "Read a bounded snapshot of Logcat. Poll task_status.",
        { { "serial", serial }, { "lines", number("Latest lines, default 100.", 1, 500) } }, { "serial" }, true,
        [this](const Obj &a) {
            return submit(tr("Read Logcat"), { }, [a](const ToolTask::Progress &) -> Obj {
                auto lines = adb(a["serial"].toString(),
                    { "logcat", "-d", "-v", "threadtime", "-t", QString::number(a["lines"].toInt(100)) });
                return { { "lines", Array::fromStringList(lines) } };
            });
        });
    server.add("device_reboot", "Request an ADB reboot. Confirm with the exact device serial. Poll task_status.",
        { { "serial", serial }, { "confirm", serial },
            { "mode", choice({ "normal", "bootloader", "recovery", "fastboot" }) } },
        { "serial", "confirm", "mode" }, false, [this](const Obj &a) {
            if (a["confirm"] != a["serial"]) throw tr("Device confirmation mismatch.");
            return submit(tr("Reboot device"), { }, [a](const ToolTask::Progress &) -> Obj {
                QStringList args { "reboot" };
                if (a["mode"] != "normal") args << a["mode"].toString();
                adb(a["serial"].toString(), args);
                return { { "requested", true } };
            });
        });
}
