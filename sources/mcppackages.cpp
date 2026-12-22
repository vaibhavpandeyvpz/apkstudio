#include "studiomcp.h"
#include "mcpschema.h"
#include "mainwindow.h"
#include "apkdecompileworker.h"
#include "apkrecompileworker.h"
#include "apksignworker.h"
#include "apkanalysis.h"
#include "applicationproject.h"
#include "manifest.h"
#include "packages.h"
#include <QTemporaryDir>
#include <QThread>
#include <QtCore/private/qzipreader_p.h>

using namespace Mcp;

namespace
{
QString apk(const Obj &a)
{
    const auto path = local(a["path"].toString());
    if (!path.endsWith(".apk", Qt::CaseInsensitive)) throw QString("Expected an APK file.");
    return path;
}

QStringList parts(const Obj &a)
{
    QStringList paths;
    for (const auto &value : a["paths"].toArray())
        paths.append(local(value.toString()));
    return paths;
}
}

void StudioMcp::packageTools()
{
    const auto path = str("Absolute input file path.");
    const auto output = str("Absolute new output path with an existing parent.");
    const auto paths = strings("Absolute APK paths or a single split archive.");
    server.add("package_open", "Open the native package inspector in APK Studio.", { { "paths", paths } },
        { "paths" }, false, [this](const Obj &a) {
            if (w->m_Task) throw tr("Wait for the current task.");
            const auto files = parts(a);
            QTimer::singleShot(0, this, [this, files, epoch = generation] {
                if (generation == epoch && !w->m_Task) w->inspectPackages(files);
            });
            return Obj { { "queued", true } };
        });

    for (const auto &op : QStringList { "inspect", "merge", "install", "extract" }) {
        Obj fields { { "paths", paths } };
        QStringList required { "paths" };
        if (op == "merge" || op == "extract") {
            fields.insert("output", output);
            required << "output";
        }
        if (op == "install") {
            fields.insert("serial", str("ADB device serial."));
            required << "serial";
        }
        const auto desc = op == "inspect"
            ? tr("Read package metadata, signatures, ABIs, contents and split validation.")
            : op == "merge"   ? tr("Merge and sign compatible APK splits into a new APK.")
            : op == "install" ? tr("Install an APK or verified split set on the selected device.")
                              : tr("Extract a split archive to a new folder.");
        server.add("package_" + op, desc + tr(" Poll task_status."), fields, required, op == "inspect",
            [this, op, desc](const Obj &a) {
                const auto files = parts(a);
                const auto dest = a.contains("output") ? local(a["output"].toString(), false, true) : QString();
                return submit(desc, { }, [=](const ToolTask::Progress &report) -> Obj {
                    QTemporaryDir stage(dest.isEmpty() ? QDir::tempPath() + "/studio-XXXXXX"
                                                       : QFileInfo(dest).dir().filePath(".parts-XXXXXX"));
                    QString error;
                    QStringList list = files;
                    if (files.size() == 1 && !files.first().endsWith(".apk", Qt::CaseInsensitive)) {
                        if (!stage.isValid()) throw stage.errorString();
                        list.clear();
                        if (!Packages::unpack(files.first(), stage.path(), list, error)) throw error;
                    } else if (op == "extract")
                        throw QString("Select one package archive.");
                    if (op == "extract") {
                        if (!QDir().rename(stage.path(), dest)) throw QString("Cannot save extracted packages.");
                        stage.setAutoRemove(false);
                        return { { "output", dest }, { "parts", list.size() } };
                    }
                    QList<Packages::Part> loaded;
                    if (!Packages::load(list, loaded, report, error)) throw error;
                    if (op == "merge") {
                        if (!Packages::merge(loaded, dest, report, error)) throw error;
                        return { { "output", dest } };
                    }
                    if (op == "install") {
                        if (!Packages::install(a["serial"].toString(), loaded, error)) throw error;
                        return { { "installed", true }, { "serial", a["serial"] } };
                    }
                    Array apks;
                    for (const auto &part : loaded) {
                        auto info = part.details;
                        info.insert("file", part.name);
                        apks.append(info);
                    }
                    return { { "apks", apks }, { "validation", Packages::validate(loaded, true) } };
                });
            });
    }

    server.add("apk_contents",
        "List APK entries, decoded XML, resources, DEX strings and methods, or method instructions. Poll "
        "task_status.",
        paged({ { "path", path },
            { "view",
                choice({ "files", "xml", "resources", "strings", "classes", "fields", "methods", "instructions",
                    "java" }) },
            { "entry", str("XML path or DEX entry, default AndroidManifest.xml or classes.dex.") },
            { "method", number("Definition index from methods.") },
            { "query", str("Case-insensitive text filter.") } }),
        { "path", "view" }, true, [this](const Obj &a) {
            const auto file = apk(a);
            return submit(tr("Explore APK"), { }, [=](const ToolTask::Progress &) -> Obj {
                const auto view = a["view"].toString(), query = a["query"].toString();
                const auto matches = [&](const QString &text) { return text.contains(query, Qt::CaseInsensitive); };
                Page page(a);
                if (view == "files") {
                    QZipReader reader(file);
                    const auto entries = reader.fileInfoList();
                    if (reader.status() != QZipReader::NoError || entries.isEmpty())
                        throw QString("Cannot read archive.");
                    for (const auto &e : entries)
                        if (matches(e.filePath) && !page.add(Obj { { "entry", e.filePath }, { "bytes", e.size } }))
                            break;
                } else if (view == "xml") {
                    QString error;
                    const auto text = ApkAnalysis::xmlFile(file, a["entry"].toString("AndroidManifest.xml"), error);
                    if (!error.isEmpty()) throw error;
                    for (const auto &line : text.split('\n'))
                        if (matches(line) && !page.add(line)) break;
                } else if (view == "resources") {
                    auto data = ApkAnalysis::resources(file);
                    if (!data->error.isEmpty()) throw data->error;
                    if (!data->tableError.isEmpty()) throw data->tableError;
                    for (const auto &row : data->rows) {
                        if (!matches(row.name) && !matches(row.value)) continue;
                        if (!page.add(Obj { { "id", ApkAnalysis::hexId(row.id) }, { "type", row.type },
                                { "name", row.name }, { "config", row.config },
                                { "value", row.value.left(2000) } }))
                            break;
                    }
                } else {
                    const auto entry = a["entry"].toString("classes.dex");
                    auto data = ApkAnalysis::dex(file, entry);
                    if (!data->error.isEmpty()) throw data->error;
                    if (view == "instructions" || view == "java") {
                        const int index = a["method"].toInt(-1);
                        if (index < 0 || index >= data->definitions.size())
                            throw QString("Choose an index from methods.");
                        if (view == "java") {
                            QString error;
                            const auto text
                                = ApkAnalysis::javaPreview(file, entry, data->definitions.at(index), error);
                            if (!error.isEmpty()) throw error;
                            return { { "source", text } };
                        }
                        const auto code = ApkAnalysis::code(*data, index);
                        if (!code.error.isEmpty()) throw code.error;
                        for (const auto &row : code.instructions)
                            if (matches(row.text)
                                && !page.add(Obj { { "offset", row.offset }, { "text", row.text } }))
                                break;
                    } else if (view == "methods") {
                        int index = -1;
                        for (const auto &method : data->definitions) {
                            ++index;
                            if (!matches(method.owner) && !matches(method.signature)) continue;
                            if (!page.add(Obj { { "index", index }, { "owner", method.owner },
                                    { "signature", method.signature } }))
                                break;
                        }
                    } else {
                        const auto &items = view == "strings" ? data->strings
                            : view == "classes"               ? data->classes
                                                              : data->fields;
                        for (int i = 0; i < items.size(); ++i) {
                            if (!matches(items.at(i))) continue;
                            Obj row { { "index", i }, { "value", items.at(i).left(4000) } };
                            if (view == "strings") row.insert("uses", data->uses.value(i).size());
                            if (!page.add(row)) break;
                        }
                    }
                }
                return page.result();
            });
        });

    server.add("apk_decode", "Decompile an APK into a new project directory. Poll task_status, then project_open.",
        { { "path", path }, { "output", output }, { "smali", flag("Decode Smali, default true.") },
            { "resources", flag("Decode resources, default true.") },
            { "java", flag("Also generate Java sources.") },
            { "snapshot", flag("Create an initial Git snapshot.") } },
        { "path", "output" }, false, [this](const Obj &a) {
            const auto source = apk(a), dest = local(a["output"].toString(), false, true);
            return submit(tr("Decode APK"), dest, [=](const ToolTask::Progress &report) -> Obj {
                DecompileOptions options;
                options.smali = a["smali"].toBool(true);
                options.resources = a["resources"].toBool(true);
                options.java = a["java"].toBool();
                options.snapshot = a["snapshot"].toBool();
                ApkDecompileWorker worker(source, dest, options);
                QStringList warnings;
                connect(&worker, &ApkDecompileWorker::decompileProgress, &worker, report);
                connect(&worker, &ApkDecompileWorker::decompileFinished, &worker,
                    [&](const QString &, const QString &, const QStringList &messages) { warnings = messages; });
                if (!worker.decompile()) throw QString("Decode failed. Check console_read and tool settings.");
                return { { "output", dest }, { "warnings", Array::fromStringList(warnings) } };
            });
        });
    server.add("project_build",
        "Build the active saved project, optionally sign and install with configured tools. Poll task_status.",
        { { "mode", choice({ "build", "sign", "install" }) }, { "serial", str("Required for install.") } }, { },
        false, [this](const Obj &a) {
            const auto root = project(), mode = a["mode"].toString("build"), serial = a["serial"].toString();
            if (!QFileInfo(root + "/apktool.yml").isFile()) throw tr("Open a decoded APK project first.");
            if (mode == "install" && serial.isEmpty()) throw tr("Specify a device serial.");
            return submit(
                tr("Build APK"), root,
                [=](const ToolTask::Progress &report) -> Obj {
                    QString output, error;
                    const bool ok = mode == "install"
                        ? ApkRecompileWorker::deploy(root, { }, serial, report, output, error)
                        : mode == "sign" ? ApkRecompileWorker::buildSigned(root, { }, report, output, error)
                                         : ApkRecompileWorker::build(root, { }, output, error);
                    if (!ok) throw error;
                    return { { "output", output }, { "mode", mode }, { "refresh", true } };
                },
                true);
        });
    server.add("apk_sign",
        "Sign an existing APK in place using the current signing configuration. Poll task_status.",
        { { "path", path }, { "confirm", str("Repeat the absolute path to approve replacement.") } },
        { "path", "confirm" }, false, [this](const Obj &a) {
            if (a["confirm"] != a["path"]) throw tr("Confirmation mismatch.");
            const auto file = apk(a);
            if (auto tab = w->findTabWidget(file); tab && MainWindow::tabModified(tab))
                throw tr("Unsaved changes.");
            return submit(tr("Sign APK"), { }, [file](const ToolTask::Progress &) -> Obj {
                QString error;
                if (!ApkSignWorker::signExisting(file, error)) throw error;
                return { { "output", file } };
            });
        });
    server.add("dex_convert",
        "Disassemble a DEX file to a new workspace or rebuild a DEX workspace to a new file. Poll task_status.",
        { { "mode", choice({ "open", "build" }) }, { "path", str("Absolute DEX file or workspace.") },
            { "output", output } },
        { "mode", "path", "output" }, false, [this](const Obj &a) {
            const bool build = a["mode"] == "build";
            const auto source = local(a["path"].toString(), build),
                       dest = local(a["output"].toString(), false, true);
            return submit(
                tr("Convert DEX"), build ? source : dest,
                [=](const ToolTask::Progress &) -> Obj {
                    QString error;
                    if (!(build ? Packages::buildDex(source, dest, error)
                                : Packages::decodeDex(source, dest, error)))
                        throw error;
                    return { { "output", dest } };
                },
                build);
        });
    server.add("application_properties",
        "Read, preview or apply application identity, icon and version changes with the IDE backup workflow. Poll "
        "task_status.",
        { { "mode", choice({ "read", "preview", "apply", "restore" }) }, { "label", str("New display name.") },
            { "package", str("New package name.") }, { "icon", str("Absolute image path.") },
            { "versionCode", str("Version code.") }, { "versionName", str("Version name.") },
            { "minSdkVersion", str("Minimum SDK.") }, { "targetSdkVersion", str("Target SDK.") },
            { "confirm", str("Current package ID, required for apply and restore.") } },
        { }, false, [this](const Obj &a) {
            const auto root = project(), mode = a["mode"].toString("read");
            return submit(
                tr("Application properties"), root,
                [=](const ToolTask::Progress &) -> Obj {
                    Application::Project p;
                    QString error;
                    if (!Application::load(root, p, error)) throw error;
                    Obj result { { "package", p.id }, { "label", p.label() }, { "icon", p.icon },
                        { "backup", Application::hasBackup(root) } };
                    Obj settings;
                    for (auto it = p.settings.cbegin(); it != p.settings.cend(); ++it)
                        settings[it.key()] = it.value();
                    result["settings"] = settings;
                    if (mode == "read") return result;
                    Application::Plan plan;
                    if (mode == "restore") {
                        if (!Application::restorePlan(root, plan, error)) throw error;
                    } else {
                        Application::Edits edits;
                        if (a.contains("label")) edits.label = a["label"].toString();
                        edits.package = a["package"].toString(p.id);
                        if (a.contains("icon")) {
                            edits.icon.source = Application::readImage(local(a["icon"].toString()), error);
                            if (edits.icon.source.isNull()) throw error;
                        }
                        for (const auto key : { "versionCode", "versionName", "minSdkVersion", "targetSdkVersion" })
                            if (a.contains(key)) edits.settings[key] = a[key].toString();
                        if (!Application::plan(p, edits, plan, error)) throw error;
                    }
                    result["files"] = Array::fromStringList(plan.changes.keys());
                    result["warnings"] = Array::fromStringList(plan.warnings);
                    if (mode != "preview") {
                        if (a["confirm"] != p.id) throw QString("Confirm with the current package ID.");
                        if (QThread::currentThread()->isInterruptionRequested()) throw QString("Cancelled");
                        if (!Application::apply({ plan }, error)) throw error;
                        result["refresh"] = true;
                    }
                    return result;
                },
                mode != "read");
        });
}
