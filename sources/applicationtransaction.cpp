#include "applicationproject.h"
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace Application {
namespace {
QString digest(const QByteArray &data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

QString backupPath(const QString &root)
{
    const auto base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    return base + "/application-backups/" + digest(root.toUtf8()) + ".json";
}

bool save(const QString &path, const QByteArray &bytes)
{
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

bool writeChange(const QString &root, const QString &path, const Change &change, bool undo)
{
    if (!safePath(root, path)) return false;
    const auto dest = root + '/' + path;
    if (undo ? !change.existed : change.remove) return QFile::remove(dest);
    return save(dest, undo ? change.before : change.after);
}

bool unchanged(const Plan &plan, const QString &path, const Change &change)
{
    if (!safePath(plan.root, path)) return false;
    if (!change.existed) return !QFileInfo::exists(plan.root + '/' + path);
    QByteArray bytes;
    QString error;
    return read(plan.root, path, bytes, error) && bytes == change.before;
}

QByteArray journal(const Plan &plan)
{
    QJsonArray entries;
    for (auto it = plan.changes.cbegin(); it != plan.changes.cend(); ++it) {
        entries.append(QJsonObject{{"path", it.key()}, {"existed", it->existed}, {"removed", it->remove},
                                   {"original", QString::fromLatin1(it->before.toBase64())},
                                   {"hash", digest(it->after)}});
    }
    return QJsonDocument(QJsonObject{{"root", plan.root}, {"files", entries}}).toJson(QJsonDocument::Compact);
}
}

// Project content and saved journals are untrusted. Never follow a link,
// including in a parent directory or at a destination which does not exist yet.
bool safePath(const QString &root, const QString &path)
{
    static const QRegularExpression allowed(R"(^(?:AndroidManifest\.xml|apktool\.yml|res/[^/]+/[^/]+|smali(?:_classes\d+)?/.+\.smali)$)");
    if (root.isEmpty() || !QDir::isAbsolutePath(root) || !allowed.match(path).hasMatch()
            || path.contains('\\') || path.contains(':') || path.contains(QChar::Null)) return false;
    QString current = root;
    const QFileInfo base(root);
    if (!base.isDir() || base.isSymLink() || base.isJunction() || base.canonicalFilePath() != root) return false;
    for (const auto &part : path.split('/')) {
        if (part.isEmpty() || part.endsWith('.') || part.endsWith(' ')) return false;
        current += '/' + part;
        const QFileInfo info(current);
        if (info.isSymLink() || info.isJunction()) return false;
    }
    return !QFileInfo(current).exists() || QFileInfo(current).isFile();
}

bool read(const QString &root, const QString &path, QByteArray &bytes, QString &error)
{
    QFile file(root + '/' + path);
    if (!safePath(root, path) || !file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024 * 1024) {
        error = QObject::tr("Cannot read %1. Check file size, links and permissions.").arg(path);
        return false;
    }
    bytes = file.readAll();
    if (file.error() == QFile::NoError && bytes.size() == file.size()) return true;
    error = QObject::tr("Could not read the complete file. %1").arg(path);
    return false;
}

bool stage(const Project &project, Plan &plan, const QString &path, const QByteArray &bytes, QString &error)
{
    if (!safePath(project.root, path)) {
        error = QObject::tr("Unsafe or unsupported output path %1").arg(path);
        return false;
    }
    Change change;
    if (project.originals.contains(path)) {
        change.before = project.originals.value(path);
    } else {
        change.existed = QFileInfo::exists(project.root + '/' + path);
        if (change.existed && !read(project.root, path, change.before, error)) return false;
    }
    change.after = bytes;
    if ((path.endsWith(".xml") || path.endsWith(".smali") || path.endsWith(".yml"))
            && change.before.startsWith("\xef\xbb\xbf") && !bytes.startsWith("\xef\xbb\xbf"))
        change.after.prepend("\xef\xbb\xbf");
    if (!change.existed || change.before != change.after) plan.changes[path] = change;
    return true;
}

bool hasBackup(const QString &folder)
{
    return QFileInfo::exists(backupPath(QFileInfo(folder).canonicalFilePath()));
}

bool restorePlan(const QString &folder, Plan &out, QString &error)
{
    out = {};
    out.root = QFileInfo(folder).canonicalFilePath();
    out.restoring = true;
    QFile file(backupPath(out.root));
    error = QObject::tr("No valid backup is available for this project.");
    if (!file.open(QIODevice::ReadOnly)) return false;
    const auto data = QJsonDocument::fromJson(file.readAll()).object();
    if (data.value("root").toString() != out.root) return false;
    const auto files = data.value("files").toArray();
    for (const auto &item : files) {
        const auto row = item.toObject();
        const auto path = row.value("path").toString();
        if (!safePath(out.root, path) || out.changes.contains(path) || !row.value("existed").isBool()
                || !row.value("removed").isBool() || !row.value("original").isString()) return false;
        Change change;
        change.existed = !row.value("removed").toBool();
        change.remove = !row.value("existed").toBool();
        const auto bytes = QByteArray::fromBase64Encoding(row.value("original").toString().toLatin1(),
                                                          QByteArray::AbortOnBase64DecodingErrors);
        if (!bytes) return false;
        change.after = bytes.decoded;
        if (change.existed && !read(out.root, path, change.before, error)) return false;
        if (digest(change.before) != row.value("hash").toString() || !unchanged(out, path, change)) {
            error = QObject::tr("%1 has changed since the last edit. Restore stopped to protect your work.").arg(path);
            return false;
        }
        out.changes.insert(path, change);
    }
    if (out.changes.isEmpty()) return false;
    error.clear();
    return true;
}

bool apply(const QList<Plan> &plans, QString &error)
{
    struct Step { const Plan *plan; QString path; };
    QList<Step> done;
    QMap<QString, QByteArray> previous;
    QSet<QString> roots;
    // Check all projects before touching any of them.
    for (const auto &plan : plans) {
        if (plan.changes.isEmpty()) continue;
        if (roots.contains(plan.root)) {
            error = QObject::tr("This project was selected more than once.");
            return false;
        }
        roots.insert(plan.root);
        for (auto it = plan.changes.cbegin(); it != plan.changes.cend(); ++it) {
            if (!unchanged(plan, it.key(), *it)) {
                error = QObject::tr("%1 has changed. Reopen Application properties to refresh the preview.").arg(it.key());
                return false;
            }
        }
    }
    for (const auto &plan : plans) {
        if (plan.changes.isEmpty() || plan.restoring) continue;
        QFile backup(backupPath(plan.root));
        if (backup.exists() && !backup.open(QIODevice::ReadOnly)) {
            error = QObject::tr("Cannot read the previous application backup.");
            goto rollback;
        }
        if (backup.isOpen()) {
            const auto contents = backup.readAll();
            if (backup.error() != QFile::NoError || contents.size() != backup.size()) {
                error = QObject::tr("Could not read the complete application backup.");
                goto rollback;
            }
            previous.insert(backup.fileName(), contents);
        } else {
            previous.insert(backup.fileName(), QByteArray());
        }
        backup.close();
        if (!save(backup.fileName(), journal(plan))) {
            error = QObject::tr("Cannot save the backup. No project files were changed.");
            goto rollback;
        }
    }
    // Write destinations before deleting sources in a package move.
    for (bool removing : {false, true}) {
        for (const auto &plan : plans) {
            for (auto it = plan.changes.cbegin(); it != plan.changes.cend(); ++it) {
                if (it->remove != removing) continue;
                if (!unchanged(plan, it.key(), *it) || !writeChange(plan.root, it.key(), *it, false)) {
                    error = QObject::tr("Cannot update %1. Check for external changes or write errors.").arg(it.key());
                    goto rollback;
                }
                done.append({&plan, it.key()});
            }
        }
    }
    for (const auto &plan : plans) if (plan.restoring) QFile::remove(backupPath(plan.root));
    return true;

rollback:
    bool complete = true;
    for (auto it = done.crbegin(); it != done.crend(); ++it) {
        const auto &plan = *it->plan;
        const auto &change = plan.changes.constFind(it->path).value();
        const Change reverse{change.after, change.before, !change.remove, !change.existed};
        if (!unchanged(plan, it->path, reverse) || !writeChange(plan.root, it->path, change, true)) complete = false;
    }
    if (complete) {
        for (auto it = previous.cbegin(); it != previous.cend(); ++it) {
            if (it->isNull()) QFile::remove(it.key());
            else if (!save(it.key(), *it)) error += QObject::tr("\nCould not restore the previous backup.");
        }
    } else error += QObject::tr("\nRollback incomplete. Inspect the project and the saved backup before continuing.");
    return false;
}
}
