#include "applicationproject.h"
#include <QRegularExpression>
#include <QThread>

namespace Application {
// Only move the exact namespace inside each dex root. A shared parent
// directory may contain unrelated libraries, even in the same dex.
bool renamePackage(const Project &p, const QString &name, Plan &out, QString &error)
{
    static const QRegularExpression id(R"(^[A-Za-z][A-Za-z0-9_]*(?:\.[A-Za-z][A-Za-z0-9_]*)+$)");
    if (!id.match(name).hasMatch() || !id.match(p.id).hasMatch() || name.size() > 255
            || name.compare(p.id, Qt::CaseInsensitive) == 0) {
        error = QObject::tr("Use at least two identifiers starting with letters. Case-only moves are unsupported.");
        return false;
    }
    const auto slash = QString(p.id).replace('.', '/');
    const auto dest = QString(name).replace('.', '/');
    const QRegularExpression dotted("(?<![\\w.$/:-])" + QRegularExpression::escape(p.id) + "(?=\\.|[\"'\\s<:;]|$)");
    const QRegularExpression descriptor("(?<=L)" + QRegularExpression::escape(slash) + "(?=/)");
    const QRegularExpression literalPath("(?<=\")" + QRegularExpression::escape(slash) + "(?=/)");
    const QRegularExpression dex("^smali(?:_classes[0-9]+)?$");
    QStringList folders;
    const auto roots = QDir(p.root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const auto &entry : roots) {
        if (entry.fileName() != "res" && !dex.match(entry.fileName()).hasMatch()) continue;
        if (entry.isSymLink() || entry.isJunction()) {
            error = QObject::tr("Cannot refactor a linked source directory.");
            return false;
        }
        folders << entry.fileName();
    }
    QStringList paths{"AndroidManifest.xml"};
    while (!folders.isEmpty()) {
        const auto folder = folders.takeLast();
        const auto entries = QDir(p.root + '/' + folder).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
        for (const auto &entry : entries) {
            if (QThread::currentThread()->isInterruptionRequested()) return false;
            const auto path = folder + '/' + entry.fileName();
            if (entry.isSymLink() || entry.isJunction()) {
                error = QObject::tr("Cannot refactor a linked file or folder %1.").arg(path);
                return false;
            }
            if (entry.isDir()) folders << path;
            else if (path.startsWith("smali") && path.endsWith(".smali")) paths << path;
            else if (path.startsWith("res/") && path.endsWith(".xml") && !path.startsWith("res/raw")) paths << path;
        }
    }
    QSet<QString> declarations;
    int moved = 0;
    for (const auto &path : paths) {
        if (QThread::currentThread()->isInterruptionRequested()) return false;
        const bool smali = path.endsWith(".smali");
        QByteArray original;
        if (out.changes.contains(path)) original = out.changes.value(path).after;
        else if (!read(p.root, path, original, error)) return false;
        if (!original.isValidUtf8() || original.contains('\0')) {
            error = QObject::tr("Cannot safely refactor the non-text source %1.").arg(path);
            return false;
        }
        auto text = QString::fromUtf8(original);
        const auto before = text;
        if (smali) {
            text.replace(descriptor, dest).replace(literalPath, dest).replace(dotted, name);
            static const QRegularExpression declaration(R"((?m)^\s*\.class\s+[^;\r\n]*?\s*(L[^;\s]+);)");
            const auto type = declaration.match(text).captured(1);
            if (type.startsWith("L" + dest + "/") && declarations.contains(type)) {
                error = QObject::tr("Duplicate class across dex folders %1").arg(type);
                return false;
            }
            declarations.insert(type);
        } else {
            if (!text.contains(p.id)) continue;
            QList<Tag> tags;
            if (!parseXml(text, tags, error)) return false;
            // Rewrite qualified XML names and attributes only. Leave displayed
            // strings, comments and unrelated URI hosts alone.
            for (auto it = tags.crbegin(); it != tags.crend(); ++it) {
                if (it->close >= it->content && it->name.startsWith(p.id + '.'))
                    text.replace(it->close + 2, p.id.size(), name);
                auto start = text.mid(it->start, it->content - it->start);
                if (it->name.startsWith(p.id + '.')) start.replace(1, p.id.size(), name);
                static const QRegularExpression attr(R"re(([\w:.-]+)\s*=\s*("[^"]*"|'[^']*'))re");
                auto matches = attr.globalMatch(start);
                QList<QRegularExpressionMatch> selected;
                while (matches.hasNext()) {
                    auto m = matches.next();
                    auto key = m.captured(1).section(':', -1);
                    if (key == "package" || key == "name" || key == "targetActivity" || key == "authorities"
                            || key == "permission" || key == "permissionGroup" || key == "readPermission"
                            || key == "writePermission" || key == "taskAffinity" || key == "class"
                            || key == "parentActivityName" || key == "targetPackage" || key == "process"
                            || key == "backupAgent" || key == "appComponentFactory" || key == "manageSpaceActivity")
                        selected.append(m);
                }
                for (auto m = selected.crbegin(); m != selected.crend(); ++m) {
                    auto value = m->captured(2);
                    value.replace(dotted, name);
                    start.replace(m->capturedStart(2), m->capturedLength(2), value);
                }
                text.replace(it->start, it->content - it->start, start);
            }
            if (!parseXml(text, tags, error)) return false;
            if (path == "AndroidManifest.xml" && tags.first().attributes.value("package") != name) {
                error = QObject::tr("Could not update the manifest package.");
                return false;
            }
        }
        const auto prefix = path.section('/', 0, 0) + '/';
        if (smali && path.startsWith(prefix + slash + '/')) {
            const auto target = prefix + dest + path.mid(prefix.size() + slash.size());
            if (QFileInfo::exists(p.root + '/' + target) || out.changes.contains(target)) {
                error = QObject::tr("Package move would overwrite %1.").arg(target);
                return false;
            }
            auto bytes = text.toUtf8();
            if (original.startsWith("\xef\xbb\xbf")) bytes.prepend("\xef\xbb\xbf");
            if (!stage(p, out, target, bytes, error)) return false;
            out.changes.insert(path, Change{original, {}, true, true});
            ++moved;
        } else if (text != before) {
            if (!out.changes.contains(path) && !p.originals.contains(path)) {
                out.changes.insert(path, Change{original, text.toUtf8(), true, false});
                if (original.startsWith("\xef\xbb\xbf")) out.changes[path].after.prepend("\xef\xbb\xbf");
            } else if (!stage(p, out, path, text.toUtf8(), error)) return false;
        }
    }
    out.warnings << QObject::tr("New application ID · %1 classes moved. Review shared permissions and providers. Native code, reflection, external integrations and signature restrictions may need manual changes.").arg(moved);
    if (QDir(p.root + "/lib").exists()) out.warnings << QObject::tr("Native libraries detected. JNI bindings may depend on the old class names.");
    return true;
}
}
