#include "packages.h"
#include "apkdecompileworker.h"
#include "apkrecompileworker.h"
#include "apksignworker.h"
#include <QDirIterator>
#include <QDomDocument>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QThread>

namespace {
bool readXml(const QString &path, QDomDocument &doc, QString &error)
{
    QFile file(path);
    if (file.open(QIODevice::ReadOnly) && file.size() < 32*1024*1024
        && doc.setContent(&file, QDomDocument::ParseOption::PreserveSpacingOnlyNodes)) return true;
    error = "Cannot read decoded XML: " + path;
    return false;
}

bool prepareManifest(const QString &root, QString &error)
{
    const auto path = root + "/AndroidManifest.xml";
    QDomDocument doc;
    if (!readXml(path, doc, error)) return false;
    auto manifest = doc.documentElement();
    auto app = manifest.firstChildElement("application");
    if (app.isNull() || !manifest.firstChildElement("uses-split").isNull()) {
        error = "Base manifest has a feature dependency or no application.";
        return false;
    }
    for (const auto &key : {"android:isSplitRequired", "android:requiredSplitTypes", "android:splitTypes"}) {
        manifest.removeAttribute(key);
        app.removeAttribute(key);
    }
    for (auto node = app.firstChildElement("meta-data"); !node.isNull();) {
        const auto next = node.nextSiblingElement("meta-data");
        const auto name = node.attribute("android:name");
        if (name == "com.android.vending.splits.required" || name == "com.android.vending.splits") app.removeChild(node);
        node = next;
    }
    QSaveFile file(path);
    const auto data = doc.toByteArray(-1);
    if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit()) return true;
    error = file.errorString();
    return false;
}

bool addConfiguration(const QDir &base, const QDir &source, int number, QString &error)
{
    QDomDocument manifest;
    if (!readXml(source.filePath("AndroidManifest.xml"), manifest, error)) return false;
    const auto root = manifest.documentElement();
    const auto app = root.firstChildElement("application");
    if (root.attribute("android:isFeatureSplit") == "true" || !root.attribute("configForSplit").isEmpty()
        || !root.firstChildElement("uses-split").isNull() || !app.firstChildElement().isNull()) {
        error = "Feature manifests cannot be flattened without losing declarations.";
        return false;
    }
    QDirIterator entries(source.path(), QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        const auto file = entries.nextFileInfo();
        const auto relative = source.relativeFilePath(file.filePath());
        if (file.isSymLink() || file.isJunction()) {
            error = "Unexpected link in configuration split.";
            return false;
        }
        if (file.isDir() || relative == "apktool.yml" || relative == "AndroidManifest.xml"
            || relative.startsWith("original/") || relative.startsWith("META-INF/")) continue;
        if (!relative.startsWith("res/") && !relative.startsWith("lib/") && !relative.startsWith("assets/")) {
            error = "Unsupported split content: " + relative;
            return false;
        }
        if (QThread::currentThread()->isInterruptionRequested()) return false;
        auto dest = base.filePath(relative);
        if (relative == "res/values/public.xml") {
            // Base IDs must be stable for all DEX references. Never invent replacement IDs.
            QDomDocument originals, incoming;
            if (!readXml(dest, originals, error) || !readXml(file.filePath(), incoming, error)) return false;
            QHash<QString,QString> ids;
            for (const auto &doc : {originals, incoming}) {
                auto node = doc.documentElement().firstChildElement("public");
                for (; !node.isNull(); node = node.nextSiblingElement("public")) {
                    const auto id = node.attribute("id");
                    const auto key = node.attribute("type") + "/" + node.attribute("name");
                    if (doc == originals) ids.insert(id, key);
                    else if (ids.value(id) != key) {
                        error = "Unresolved resource ID " + id + " (" + key + "). Keep the APKs as a set.";
                        return false;
                    }
                }
            }
            continue;
        }
        if (QFileInfo::exists(dest)) {
            if (relative.startsWith("res/values") && relative.endsWith(".xml")) {
                dest = QFileInfo(dest).dir().filePath(QString("config_%1_").arg(number) + file.fileName());
            } else {
                error = "Conflicting split file: " + relative;
                return false;
            }
        }
        if (!base.mkpath(QFileInfo(dest).absolutePath()) || !QFile::copy(file.filePath(), dest)) {
            error = "Could not add " + relative;
            return false;
        }
    }
    return true;
}
}

bool Packages::merge(const QList<Part> &parts, const QString &output, const ToolTask::Progress &progress, QString &error)
{
    error = validate(parts, true);
    if (!error.isEmpty()) return false;
    if (parts.size() < 2 || !output.endsWith(".apk", Qt::CaseInsensitive) || QFileInfo::exists(output) || QFileInfo(output).isSymLink()) {
        error = "Select a base, configuration splits and a new APK filename.";
        return false;
    }
    QTemporaryDir work(QFileInfo(output).dir().filePath(".merge-XXXXXX"));
    if (!work.isValid()) { error = work.errorString(); return false; }
    const auto base = work.filePath("base");
    DecompileOptions opts;
    opts.smali = false;
    QStringList configs;
    for (const auto &part : parts) {
        if (kind(part.split) == "Feature") {
            error = "Feature split " + part.split + " must be installed as part of a set.";
            return false;
        }
        const auto path = part.split.isEmpty() ? base : work.filePath(QString("part%1").arg(configs.size()));
        progress(0, "Decoding " + part.name + "…");
        if (!ApkDecompileWorker(part.path, path, opts).decompile()) {
            error = "Cannot decode " + part.name;
            return false;
        }
        if (path != base) configs << path;
    }
    if (!prepareManifest(base, error)) return false;
    for (int i = 0; i < configs.size(); ++i) {
        if (!addConfiguration(QDir(base), QDir(configs[i]), i, error)) return false;
    }
    progress(0, "Building and signing merged APK…");
    QString merged;
    if (!ApkRecompileWorker::build(base, {"-o", work.filePath("merged.apk")}, merged, error)) return false;
    if (!ApkSignWorker::signConfigured(merged)) {
        error = "Signing failed. Check signing settings.";
        return false;
    }
    Part check;
    if (!inspect(merged, check, error) || check.certificate.isEmpty() || !check.split.isEmpty()
        || check.package != parts.first().package || check.version != parts.first().version) {
        error = "Merged APK did not pass package, version and signature checks.";
        return false;
    }
    if (!QFile::rename(merged, output)) {
        error = "Could not publish the merged APK.";
        return false;
    }
    return true;
}
