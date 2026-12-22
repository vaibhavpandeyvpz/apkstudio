#include "packages.h"
#include "apkdecompileworker.h"
#include "apkrecompileworker.h"
#include "processutils.h"
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTextStream>

int Packages::cli(QStringList args)
{
    QTextStream out(stdout), err(stderr);
    out.setEncoding(QStringConverter::Utf8);
    err.setEncoding(QStringConverter::Utf8);
    const auto help = QStringLiteral(
        "APK Studio --cli COMMAND [arguments]\n"
        "  inspect APK|ARCHIVE|FOLDER [APK ...]\n"
        "  apps SERIAL [--system]\n"
        "  pull SERIAL PACKAGE NEW_FOLDER\n"
        "  extract ARCHIVE NEW_FOLDER\n"
        "  install SERIAL APK|ARCHIVE|FOLDER [APK ...]\n"
        "  merge NEW_APK ARCHIVE|FOLDER|APK [APK ...]\n"
        "  decode APK NEW_FOLDER\n"
        "  build PROJECT [--sign]\n"
        "  dex-open DEX NEW_FOLDER\n"
        "  dex-build PROJECT NEW_DEX\n");
    if (args.isEmpty() || args.first() == "--help" || args.first() == "help") {
        out << help;
        return 0;
    }
    const auto cmd = args.takeFirst();
    const auto progress = [&err](int, const QString &stage) { err << stage << Qt::endl; };
    QObject context;
    QObject::connect(ProcessOutput::instance(), &ProcessOutput::commandOutput, &context,
        [&err](QThread *, const QStringList &lines) { err << lines.join('\n') << Qt::endl; });
    QString error;
    QJsonObject result;
    const auto run = [&]() -> bool {
        if (cmd == "apps" && (args.size() == 1 || (args.size() == 2 && args.last() == "--system"))) {
            QList<Installed> rows;
            if (!apps(args.first(), args.size() == 2, rows, error)) return false;
            QJsonArray applications;
            for (const auto &row : rows) applications.append(QJsonObject{
                {"package", row.package}, {"versionCode", row.version}, {"path", row.path}});
            result.insert("applications", applications);
            return true;
        }
        if (cmd == "pull" && args.size() == 3) {
            result.insert("folder", args.last());
            return pull(args[0], args[1], args[2], progress, error);
        }
        if (cmd == "build" && (args.size() == 1 || (args.size() == 2 && args.last() == "--sign"))) {
            QString path;
            const auto ok = args.size() == 2 ? ApkRecompileWorker::buildSigned(args[0], {}, progress, path, error)
                                             : ApkRecompileWorker::build(args[0], {}, path, error);
            result.insert("output", path);
            return ok;
        }
        if (args.size() == 2 && (cmd == "decode" || cmd == "dex-open" || cmd == "dex-build" || cmd == "extract")) {
            if (QFileInfo::exists(args[1]) || QFileInfo(args[1]).isSymLink()) {
                error = "Output already exists.";
                return false;
            }
            result.insert("output", args[1]);
            if (cmd == "dex-open") return decodeDex(args[0], args[1], error);
            if (cmd == "dex-build") return buildDex(args[0], args[1], error);
            if (cmd == "decode") {
                if (!QFileInfo(args[0]).isFile() || !QFileInfo(args[0]).isReadable())
                    error = "Cannot read input APK: " + args[0];
                else if (ProcessUtils::javaExe().isEmpty() || ProcessUtils::apktoolJar().isEmpty())
                    error = "Configure Java and Apktool before decoding an APK.";
                else if (ApkDecompileWorker(args[0], args[1], {}).decompile())
                    return true;
                else
                    error = "Could not decode " + args[0] + " into " + args[1] + ". Check the APK and output directory.";
                return false;
            }
            QTemporaryDir temp(QFileInfo(args[1]).dir().filePath(".extract-XXXXXX"));
            QStringList paths;
            if (!temp.isValid()) {
                error = temp.errorString();
                return false;
            }
            if (!unpack(args[0], temp.path(), paths, error)) return false;
            if (!QDir().rename(temp.path(), args[1])) {
                error = "Cannot move extracted APKs to " + args[1];
                return false;
            }
            temp.setAutoRemove(false);
            return true;
        }
        if ((cmd == "inspect" && !args.isEmpty()) || ((cmd == "install" || cmd == "merge") && args.size() >= 2)) {
            const auto target = cmd == "inspect" ? QString() : args.takeFirst();
            QTemporaryDir temp;
            QStringList paths;
            if (args.size() == 1 && QFileInfo(args.first()).isDir()) {
                const QDir dir(args.first());
                for (const auto &name : dir.entryList({"*.apk"}, QDir::Files | QDir::NoSymLinks)) paths << dir.filePath(name);
            } else if (args.size() == 1 && !args.first().endsWith(".apk", Qt::CaseInsensitive)) {
                if (!temp.isValid()) {
                    error = temp.errorString();
                    return false;
                }
                if (!unpack(args.first(), temp.path(), paths, error)) return false;
            } else paths = args;
            QList<Part> parts;
            if (!load(paths, parts, progress, error)) return false;
            if (cmd == "merge") {
                result.insert("output", target);
                return merge(parts, target, progress, error);
            }
            if (cmd == "install") {
                result.insert("device", target);
                return install(target, parts, error);
            }
            QJsonArray metadata;
            for (const auto &part : parts) {
                auto data = part.details;
                data.insert("file", part.name);
                metadata.append(data);
            }
            result.insert("apks", metadata);
            result.insert("validation", validate(parts, true));
            return true;
        }
        error = help;
        return false;
    };
    if (!run()) {
        err << (error.isEmpty() ? "Operation failed." : error) << Qt::endl;
        return 1;
    }
    out << QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact)) << Qt::endl;
    return 0;
}
