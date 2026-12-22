#include "packages.h"
#include "adbinstallworker.h"
#include "apkanalysis.h"
#include "apkdecompileworker.h"
#include "apkrecompileworker.h"
#include "processutils.h"

#include <QDir>
#include <QJsonArray>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSslCertificate>
#include <QTemporaryDir>
#include <QVersionNumber>
#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>

namespace Packages {
namespace {
bool cancelled() { return QThread::currentThread()->isInterruptionRequested(); }

bool fail(QString &error, const QString &message)
{
    error = message;
    return false;
}

// Keep package inventories and manifest dumps out of the build console.
bool capture(const QString &program, const QStringList &args, QString &out, QString &error)
{
    if (program.isEmpty()) return fail(error, "Required tool unavailable. Check Settings → Binaries.");
    QProcess p;
    p.start(program, args, QIODevice::ReadOnly);
    if (!p.waitForStarted(5000)) return fail(error, p.errorString());
    QDeadlineTimer deadline(30000);
    while (p.state() != QProcess::NotRunning && !cancelled() && !deadline.hasExpired()) p.waitForFinished(80);
    if (p.state() != QProcess::NotRunning) {
        p.kill();
        p.waitForFinished(3000);
        return fail(error, cancelled() ? "Cancelled." : "Tool timed out.");
    }
    out = QString::fromUtf8(p.readAllStandardOutput()).replace("\r\n", "\n").trimmed();
    if (p.exitStatus() == QProcess::NormalExit && !p.exitCode()) return true;
    const auto detail = QString::fromUtf8(p.readAllStandardError()).trimmed();
    return fail(error, (detail.isEmpty() ? out : detail).right(600));
}

QString sdkTool(const QString &name)
{
    const auto adb = QFileInfo(ProcessUtils::adbExe());
    QStringList roots{qEnvironmentVariable("ANDROID_HOME"), qEnvironmentVariable("ANDROID_SDK_ROOT")};
    if (adb.dir().dirName() == "platform-tools") roots.prepend(adb.dir().absoluteFilePath(".."));
    for (const auto &root : roots) {
        if (!QDir::isAbsolutePath(root)) continue;
        QDir tools(root + "/build-tools");
        auto versions = tools.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        std::sort(versions.begin(), versions.end(), [](const QString &a, const QString &b) {
            return QVersionNumber::fromString(a) > QVersionNumber::fromString(b);
        });
        for (const auto &version : versions) {
            const auto path = tools.filePath(version + "/" + name);
            if (QFileInfo(path).isFile()) return QDir::cleanPath(path);
        }
    }
    if (name.contains('/')) {
        const auto signer = QStandardPaths::findExecutable("apksigner");
        if (!signer.isEmpty()) return QFileInfo(signer).dir().filePath(name);
        return {};
    }
    return QStandardPaths::findExecutable(name);
}

QString field(const QString &data, const QString &pattern)
{
    return QRegularExpression(pattern, QRegularExpression::MultilineOption).match(data).captured(1);
}

bool safeEntry(const QString &path)
{
    if (path.isEmpty() || path.startsWith('/') || path.contains('\\') || path.contains(':')) return false;
    for (const auto &part : path.split('/')) {
        if (part == ".." || part == "." || part.contains(QChar::Null)) return false;
    }
    return true;
}
}

static QString aaptPath()
{
#ifdef Q_OS_WIN
    return sdkTool("aapt.exe");
#else
    return sdkTool("aapt");
#endif
}

bool validId(const QString &name)
{
    static const QRegularExpression id(R"(\A[A-Za-z][A-Za-z0-9_]*(?:\.[A-Za-z][A-Za-z0-9_]*)*\z)");
    return id.match(name).hasMatch();
}

QString kind(const QString &split)
{
    if (split.isEmpty()) return "Base";
    const auto suffix = split.section('.', -1);
    if (suffix.endsWith("dpi")) return "Density";
    if (suffix.startsWith("arm") || suffix.startsWith("x86") || suffix == "riscv64") return "Architecture";
    if (split.contains("config.") && QRegularExpression("^[a-z]{2,3}([_-].+)?$").match(suffix).hasMatch()) return "Language";
    return split.contains("config.") ? "Configuration" : "Feature";
}

QJsonArray parseSigningReport(const QString &report, Part &part)
{
    // Build Tools 37 labels the signer by signature scheme (e.g. "V3.0 Signer:").
    static const QString signerPrefix = R"(^(?:Signer #1|V\d+(?:\.\d+)? Signer:) )";
    static const QRegularExpression signerLine(signerPrefix);
    part.certificate = field(report, signerPrefix + "certificate SHA-256 digest: ([0-9a-fA-F]{64})$").toLower();
    part.signer = field(report, signerPrefix + "certificate DN: (.+)$");
    QJsonArray checks;
    for (const auto &line : report.split('\n')) {
        if (line.startsWith("Verified using ") || line.startsWith("Verified for ")
            || line.startsWith("Number of signers:") || line.startsWith("Signer #") || signerLine.match(line).hasMatch())
            checks.append(line);
    }
    int index = 0;
    for (const auto &cert : QSslCertificate::fromData(report.toUtf8())) {
        const auto prefix = QString("Certificate #%1 ").arg(++index);
        checks.append(prefix + "issuer: " + cert.issuerDisplayName());
        checks.append(prefix + "serial: " + QString::fromLatin1(cert.serialNumber()));
        checks.append(prefix + "valid from: " + cert.effectiveDate().toUTC().toString(Qt::ISODate));
        checks.append(prefix + "valid until: " + cert.expiryDate().toUTC().toString(Qt::ISODate));
    }
    return checks;
}

bool inspect(const QString &path, Part &part, QString &error, bool verify)
{
    part = {};
    part.path = QFileInfo(path).absoluteFilePath();
    part.name = QFileInfo(path).fileName();
    QZipReader zip(part.path);
    if (!zip.isReadable() || !zip.count()) return fail(error, "Not a readable APK: " + path);
    QStringList dex, abis;
    QMap<QString, qint64> groups;
    bool manifest = false;
    static const QRegularExpression classes(R"(^classes\d*\.dex$)");
    for (const auto &entry : zip.fileInfoList()) {
        if (!safeEntry(entry.filePath) || entry.isSymLink) return fail(error, "Unsafe APK entry.");
        if (!entry.isFile) continue;
        const auto name = entry.filePath;
        const auto group = name.section('/', 0, 0);
        if (name == "AndroidManifest.xml") manifest = true;
        if (classes.match(name).hasMatch()) dex << name;
        if (group == "lib" && name.endsWith(".so")) abis << name.section('/', 1, 1);
        groups[classes.match(name).hasMatch() ? "DEX" : group == "lib" ? "Native libraries"
            : group == "res" || name == "resources.arsc" ? "Resources" : group == "assets" ? "Assets" : "Other"] += entry.size;
    }
    if (!manifest) return fail(error, "AndroidManifest.xml is missing.");
    abis.removeDuplicates();
    QJsonObject breakdown;
    for (auto it = groups.cbegin(); it != groups.cend(); ++it) breakdown.insert(it.key(), it.value());
    const auto native = ApkAnalysis::resources(part.path);
    auto details = native->metadata;
    part.package = details.value("package").toString();
    part.version = details.value("versionCode").toString();
    part.split = details.value("split").toString();
    part.icon = native->icon;
    if (!validId(part.package) || part.version.isEmpty() || !native->tableError.isEmpty()) {
        const auto aapt = aaptPath();
        if (aapt.isEmpty() && !validId(part.package))
            return fail(error, native->error.isEmpty() ? "Cannot read the Android manifest." : native->error);
        if (!aapt.isEmpty()) {
            QString text;
            QStringList permissions;
            // Resource-only configuration splits sometimes have no application label.
            capture(aapt, {"dump", "badging", part.path}, text, error);
            part.package = field(text, "^package: name='([^']+)'");
            part.version = field(text, "^package: .*versionCode='([^']+)'");
            part.split = field(text, "^package: .*split='([^']+)'");
            if (part.package.isEmpty() || part.version.isEmpty() || text.contains("split='")) {
                QString tree;
                if (!capture(aapt, {"dump", "xmltree", part.path, "AndroidManifest.xml"}, tree, error)) return false;
                const auto root = tree.section("\n    E:", 0, 0);
                part.package = field(root, " A: package=\"([^\"]+)\"");
                part.split = field(root, " A: split=\"([^\"]+)\"");
                const auto version = field(root, " A: android:versionCode.*=\\(type 0x\\w+\\)0x([0-9a-fA-F]+)");
                if (!version.isEmpty()) part.version = QString::number(version.toULongLong(nullptr, 16));
            }
            if (!validId(part.package)) return fail(error, "Cannot identify the package in " + part.name);
            auto matches = QRegularExpression("^uses-permission[^:]*: name='([^']+)'", QRegularExpression::MultilineOption).globalMatch(text);
            while (matches.hasNext()) permissions << matches.next().captured(1);
            const auto icon = field(text, "^application: .*icon='([^']+)'");
            for (const auto &entry : zip.fileInfoList()) {
                if (entry.filePath == icon && entry.isFile && entry.size <= 4*1024*1024) part.icon = zip.fileData(icon);
            }

            details = {{"name", field(text, "^application-label:'(.*)'$")},
                {"versionName", field(text, "^package: .*versionName='([^']*)'")},
                {"minSdk", field(text, "^sdkVersion:'([^']+)'")}, {"targetSdk", field(text, "^targetSdkVersion:'([^']+)'")},
                {"launcher", field(text, "^launchable-activity: name='([^']+)'")},
                {"permissions", QJsonArray::fromStringList(permissions)}};
        }
    }
    QString signatureError;
    if (verify) {
        const auto jar = sdkTool("lib/apksigner.jar");
        QString result;
        bool verified = false;
        if (jar.isEmpty() || ProcessUtils::javaExe().isEmpty()) {
            signatureError = "Java or SDK apksigner unavailable";
        } else {
            const QStringList args{"-jar", jar, "verify", "--verbose", "--print-certs"};
            verified = capture(ProcessUtils::javaExe(), args + QStringList{"--print-certs-pem", part.path}, result, signatureError);
            if (!verified && signatureError.contains("print-certs-pem")) {
                signatureError.clear();
                verified = capture(ProcessUtils::javaExe(), args + QStringList{part.path}, result, signatureError);
            }
        }
        if (verified) {
            details.insert("signing", parseSigningReport(result, part));
            if (part.certificate.isEmpty())
                signatureError = "APK verified but no signing certificate digest was reported.";
        }
    }
    details.insert("package", part.package);
    details.insert("versionCode", part.version);
    details.insert("architectures", QJsonArray::fromStringList(abis));
    details.insert("split", part.split);
    details.insert("kind", kind(part.split));
    details.insert("bytes", QFileInfo(part.path).size());
    details.insert("contents", breakdown);
    details.insert("dex", QJsonArray::fromStringList(dex));
    details.insert("signer", part.signer);
    details.insert("sha256", part.certificate);
    details.insert("verificationError", signatureError);
    part.details = details;
    error.clear();
    return !cancelled();
}

bool saveNew(const QString &path, const QByteArray &bytes, QString &error)
{
    QFile file(path);
    if (bytes.isEmpty() || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return fail(error, "Choose a new output file: " + path);
    if (file.write(bytes) != bytes.size() || !file.flush() || cancelled()) {
        file.remove();
        return fail(error, "Could not save " + path);
    }
    return true;
}

bool unpack(const QString &archive, const QString &directory, QStringList &paths, QString &error)
{
    paths.clear();
    QZipReader zip(archive);
    qint64 total = 0;
    QSet<QString> names;
    for (const auto &entry : zip.fileInfoList()) {
        const auto path = entry.filePath;
        if (!path.endsWith(".apk", Qt::CaseInsensitive)) continue;
        if (!entry.isFile || entry.isSymLink || !safeEntry(path) || names.contains(path)
            || entry.size <= 0 || entry.size > 512LL*1024*1024 || (total += entry.size) > 2048LL*1024*1024 || names.size() >= 512)
            return fail(error, "Invalid, duplicate or oversized archive entry: " + path);
        names.insert(path);
        // Never use an archive-controlled directory or file name on the host.
        const auto dest = QDir(directory).filePath(QString("part-%1.apk").arg(names.size()));
        const auto bytes = zip.fileData(path);
        if (bytes.size() != entry.size) return fail(error, "Incomplete APK entry: " + path);
        if (!saveNew(dest, bytes, error)) return false;
        paths << dest;
    }
    return !names.isEmpty() || fail(error, "No readable APKs in " + archive);
}

bool load(const QStringList &paths, QList<Part> &parts, const ToolTask::Progress &progress, QString &error)
{
    parts.clear();
    for (const auto &path : paths) {
        progress(0, QString("Inspecting %1 of %2…").arg(parts.size()+1).arg(paths.size()));
        Part part;
        if (cancelled() || !inspect(path, part, error)) {
            parts.clear();
            return false;
        }
        parts << part;
    }
    return !parts.isEmpty() || fail(error, "Choose at least one APK.");
}

QString validate(const QList<Part> &parts, bool verify)
{
    if (parts.isEmpty()) return "Choose a base APK.";
    QSet<QString> seen;
    for (const auto &part : parts) {
        if (part.package != parts.first().package || part.version.isEmpty() || part.version != parts.first().version)
            return "Select APKs with the same package and version code.";
        if (seen.contains(part.split)) return "Select exactly one base APK and one copy of each split.";
        if (verify && (part.certificate.isEmpty() || part.certificate != parts.first().certificate))
            return "All APKs must have the same verified signing certificate.";
        seen.insert(part.split);
    }
    return seen.contains("") ? QString() : "Missing base APK.";
}

bool install(const QString &serial, const QList<Part> &parts, QString &error)
{
    if (serial.isEmpty()) return fail(error, "Choose a device.");
    error = validate(parts, parts.size() > 1);
    if (!error.isEmpty()) return false;
    QStringList args{"-s", serial, parts.size() == 1 ? "install" : "install-multiple", "-r"};
    for (const auto &part : parts) args << part.path;
    const auto adb = ProcessUtils::adbExe();
    if (adb.isEmpty()) return fail(error, "ADB is unavailable. Check Settings → Binaries.");
    const auto result = ProcessUtils::runCommand(adb, args);
    if (AdbInstallWorker::succeeded(result)) return true;
    return fail(error, AdbInstallWorker::failureMessage(result));
}

static QString currentUser(const QString &serial, QString &error)
{
    QString user;
    if (!capture(ProcessUtils::adbExe(), {"-s", serial, "shell", "am", "get-current-user"}, user, error)) return {};
    if (!QRegularExpression("^[0-9]+$").match(user).hasMatch()) {
        error = "Could not identify the active Android user.";
        return {};
    }
    return user;
}

QList<Installed> parseAppList(const QString &output, bool system, const QString &user)
{
    QList<Installed> rows;
    static const QRegularExpression pattern(R"(^package:(/.+\.apk)=([\w.]+)(?: versionCode:(\d+))?(?=\s|$))");
    for (const auto &line : output.split('\n')) {
        const auto m = pattern.match(line);
        if (m.hasMatch() && validId(m.captured(2)))
            rows.append({m.captured(2), m.captured(3), m.captured(1), system, false, user, {}, {}, {}});
    }
    return rows;
}

bool apps(const QString &serial, bool system, QList<Installed> &rows, QString &error)
{
    if (serial.isEmpty()) return fail(error, "Choose a device.");
    QString output;
    const auto user = currentUser(serial, error);
    if (user.isEmpty()) return false;
    QStringList args{"-s", serial, "shell", "pm", "list", "packages", "-f", system ? "-s" : "-3", "--user", user};
    if (!capture(ProcessUtils::adbExe(), args + QStringList{"--show-versioncode"}, output, error)
            || output.contains("Unknown option")) {
        if (!capture(ProcessUtils::adbExe(), args, output, error)) return false;
    }
    const auto parsed = parseAppList(output, system, user);
    if (!output.isEmpty() && parsed.isEmpty())
        return fail(error, "Could not read the device package list. " + output.left(240));
    rows.append(parsed);
    error.clear();
    return true;
}

void applyAppMetadata(QList<Installed> &rows, const QString &output)
{
    if (rows.isEmpty()) return;
    const auto user = rows.first().user;
    QHash<QString, Installed *> byId;
    for (auto &app : rows) {
        byId.insert(app.package, &app);
    }
    Installed *app = nullptr;
    bool active = true;
    for (const auto &line : output.split('\n')) {
        const auto text = line.trimmed();
        if (text.startsWith("Package [")) {
            app = byId.take(text.section('[', 1).section(']', 0, 0));
            active = true;
        } else if (text.startsWith("User ")) active = text.startsWith("User " + user + ":");
        else if (app && active) {
            const auto value = text.section('=', 1);
            if (text.startsWith("firstInstallTime=")) app->installed = value;
            if (text.startsWith("lastUpdateTime=")) app->updated = value;
            if (text.startsWith("versionName=")) app->versionName = value;
        }
    }
}

bool inventory(const QString &serial, QList<Installed> &rows, QString &error)
{
    rows.clear();
    if (!apps(serial, false, rows, error) || !apps(serial, true, rows, error)) return false;
    if (rows.isEmpty()) return true;
    QString output;
    const auto user = rows.first().user;
    if (!capture(ProcessUtils::adbExe(), {"-s", serial, "shell", "pm", "list", "packages", "-d", "--user", user}, output, error)) return false;
    QSet<QString> disabled;
    for (auto line : output.split('\n')) if (line.startsWith("package:")) disabled << line.mid(8).trimmed();
    for (auto &app : rows) {
        if (app.user != user) return fail(error, "Android user changed. Refresh the list.");
        app.disabled = disabled.contains(app.package);
    }
    // One filtered dump avoids starting a shell per package. Some devices
    // omit these fields, so the package list works independently of them.
    QString ignored;
    const QString query = "dumpsys package packages | grep -E '(^  Package \\[|firstInstallTime=|lastUpdateTime=|versionName=|^    User [0-9]+:)'";
    if (capture(ProcessUtils::adbExe(), {"-s", serial, "shell", query}, output, ignored)) {
        applyAppMetadata(rows, output);
    }
    return true;
}

Part appDetails(const QString &serial, const Installed &app, QString &error)
{
    Part result;
    error.clear();
    QStringList paths;
    if (!devicePaths(serial, app.package, paths, error, app.user)) return result;
    const auto adb = ProcessUtils::adbExe();
    // Fetch previews one at a time. Avoid large base APKs and
    // never put the temporary copy in the user's project.
    QTemporaryDir temp;
    QString size;
    const auto apk = temp.filePath("base.apk");
    if (temp.isValid() && paths.contains(app.path) && !app.path.contains('\'')
        && capture(adb, {"-s", serial, "shell", "stat", "-c", "%s", "'" + app.path + "'"}, size, error)
        && size.toLongLong() > 0 && size.toLongLong() <= 96 * 1024 * 1024) {
        QString ignored;
        if (capture(adb, {"-s", serial, "pull", app.path, apk}, ignored, error)) inspect(apk, result, error, false);
    }
    if (!temp.isValid()) error = temp.errorString();
    else if (!paths.contains(app.path)) error = "The installed APK changed. Refresh the app list.";
    else if (size.toLongLong() > 96 * 1024 * 1024) error = "Preview skipped for base APKs larger than 96 MiB.";
    result.details.insert("paths", QJsonArray::fromStringList(paths));
    if (!size.isEmpty()) result.details.insert("bytes", size.toLongLong());
    return result;
}

bool devicePaths(const QString &serial, const QString &package, QStringList &paths, QString &error, const QString &profile)
{
    paths.clear();
    if (serial.isEmpty() || !validId(package)) return fail(error, "Choose a device and valid package name.");
    QString output;
    const auto user = currentUser(serial, error);
    if (user.isEmpty()) return false;
    if (!profile.isEmpty() && profile != user) return fail(error, "Android user changed. Refresh the list.");
    if (!capture(ProcessUtils::adbExe(), {"-s",serial,"shell","pm","path","--user",user,package}, output, error)) return false;
    for (const auto &line : output.split('\n')) {
        if (line.startsWith("package:/") && line.endsWith(".apk")) paths << line.mid(8);
    }
    return !paths.isEmpty() || fail(error, "No installed APKs found for " + package);
}

bool pull(const QString &serial, const QString &package, const QString &folder,
          const ToolTask::Progress &progress, QString &error, const QString &profile)
{
    QStringList paths;
    if (!devicePaths(serial, package, paths, error, profile)) return false;
    const QFileInfo target(folder);
    if (target.exists() || target.isSymLink() || !target.dir().exists()) return fail(error, "Choose a new folder in an existing directory.");
    QTemporaryDir stage(target.dir().filePath(".pull-XXXXXX"));
    if (!stage.isValid()) return fail(error, stage.errorString());
    for (const auto &path : paths) {
        const auto name = path.section('/', -1);
        if (!QRegularExpression(R"(^[a-zA-Z0-9_+.-]+\.apk$)").match(name).hasMatch()
            || QFileInfo::exists(stage.filePath(name))) return fail(error, "Unexpected or duplicate APK name.");
        progress(0, "Pulling " + name + "…");
        if (ProcessUtils::runCommand(ProcessUtils::adbExe(), {"-s",serial,"pull",path,stage.filePath(name)}).code != 0
            || cancelled() || !QFileInfo(stage.filePath(name)).isFile() || QFileInfo(stage.filePath(name)).isSymLink())
            return fail(error, "Could not pull " + name);
    }
    if (!QDir().rename(stage.path(), target.absoluteFilePath())) return fail(error, "Cannot publish the extracted APKs.");
    stage.setAutoRemove(false);
    return true;
}

bool launch(const QString &serial, const QString &package, QString &error)
{
    Installed app;
    app.package = package;
    app.user = currentUser(serial, error);
    return !app.user.isEmpty() && deviceAction(serial, app, "launch", error);
}

bool deviceAction(const QString &serial, const Installed &app, const QString &operation, QString &error)
{
    const auto &package = app.package;
    const auto &user = app.user;
    if (serial.isEmpty() || !validId(package)) return fail(error, "Invalid device or package.");
    if (user.isEmpty() || currentUser(serial, error) != user) return fail(error, "Android user changed or unavailable. Refresh the list.");
    QStringList args{"-s",serial};
    if (operation == "launch") {
        const QStringList intent{"-a", "android.intent.action.MAIN", "-c", "android.intent.category.LAUNCHER"};
        QString resolved;
        if (!capture(ProcessUtils::adbExe(), args + QStringList{"shell", "cmd", "package", "resolve-activity", "--brief", "--user", user}
                     + intent + QStringList{"-p", package}, resolved, error)) return false;
        const auto component = resolved.section('\n', -1).trimmed();
        if (!component.startsWith(package + "/") || !QRegularExpression(R"(^[\w.]+/[\w.$]+$)").match(component).hasMatch())
            return fail(error, "No launcher activity found for " + package);
        args << "shell" << "am" << "start" << "--user" << user << intent << "-n" << ("'" + component + "'");
    } else if (operation == "stop") args << "shell" << "am" << "force-stop" << "--user" << user << package;
    else if (operation == "enable" || operation == "disable")
        args << "shell" << "pm" << (operation == "enable" ? "enable" : "disable-user") << "--user" << user << package;
    else if (operation == "uninstall" && !app.system) args << "shell" << "pm" << "uninstall" << "--user" << user << package;
    else return fail(error, "Unknown action.");
    const auto result = ProcessUtils::runCommand(ProcessUtils::adbExe(), args);
    const auto detail = result.output.join('\n');
    if ((operation == "enable" && !detail.contains("new state: enabled"))
        || (operation == "disable" && !detail.contains("new state: disabled"))
        || (operation == "uninstall" && !detail.contains("Success"))
        || result.code || detail.contains("Error:") || detail.contains("Failure [") || detail.contains("Exception"))
        return fail(error, detail.isEmpty() ? "Device command failed." : detail.right(500));
    return true;
}

bool decodeDex(const QString &input, const QString &folder, QString &error)
{
    QFile dex(input);
    if (!dex.open(QIODevice::ReadOnly) || !dex.peek(8).startsWith("dex\n") || dex.size() < 112 || dex.size() > 512LL*1024*1024)
        return fail(error, "Choose a standard DEX file up to 512 MiB.");
    if (QFileInfo::exists(folder) || QFileInfo(folder).isSymLink()) return fail(error, "Choose a new workspace folder.");
    QTemporaryDir work;
    QTemporaryDir stage(QFileInfo(folder).dir().filePath(".dex-XXXXXX"));
    if (!work.isValid() || !stage.isValid()) return fail(error, "Could not create the DEX workspace.");
    const auto wrapper = work.filePath("Dex.apk");
    QZipWriter zip(wrapper);
    zip.addFile("classes.dex", &dex);
    zip.close();
    DecompileOptions options;
    options.resources = false;
    const auto project = stage.filePath("workspace");
    if (dex.error() != QFile::NoError || zip.status() != QZipWriter::NoError || !ApkDecompileWorker(wrapper, project, options).decompile()
        || !QDir(project + "/smali").exists()) return fail(error, "DEX disassembly failed. Check Java and Apktool.");
    if (!saveNew(project + "/.apkstudio-dex", QFileInfo(input).fileName().toUtf8(), error)) return false;
    return QDir().rename(project, folder) || fail(error, "Could not save the DEX workspace.");
}

bool buildDex(const QString &folder, const QString &output, QString &error)
{
    if (!QFileInfo::exists(QDir(folder).filePath(".apkstudio-dex")) || !output.endsWith(".dex", Qt::CaseInsensitive))
        return fail(error, "Choose a DEX workspace and a new .dex output.");
    QTemporaryDir work;
    QString apk;
    if (!work.isValid()) return fail(error, "Cannot create a temporary directory for the DEX build.");
    if (!ApkRecompileWorker::build(folder, {"-o", work.filePath("Dex.apk")}, apk, error)) return false;
    QZipReader zip(apk);
    const auto bytes = zip.fileData("classes.dex");
    if (!bytes.startsWith("dex\n") || zip.count() != 1) return fail(error, "Expected exactly one DEX output.");
    return saveNew(output, bytes, error);
}
}
