#include "applicationproject.h"
#include <QDate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QThread>
#include <QXmlStreamReader>
#include <algorithm>

namespace Application {
namespace {
const QString manifestFile = "AndroidManifest.xml";
const QString yamlFile = "apktool.yml";
const QString androidUri = "http://schemas.android.com/apk/res/android";

struct Edit { int start, end; QString replacement; };
using Patches = QMap<QString, QList<Edit>>;

QString arrayText(const QStringList &entries)
{
    return QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(entries)).toJson(QJsonDocument::Compact));
}

QString quoted(QString text)
{
    return text.toHtmlEscaped().replace("'", "&apos;").replace('\n', "&#10;").replace('\r', "&#13;");
}

QString literal(QString text)
{
    text.replace("\\", "\\\\").replace("'", "\\'").replace("\"", "\\\"").replace("\n", "\\n");
    if (text.startsWith('@') || text.startsWith('?')) text.prepend('\\');
    return text;
}

struct Scalar { int start, end; QString value; };
QMap<QString, Scalar> yamlFields(const QString &text)
{
    QMap<QString, Scalar> fields;
    static const QRegularExpression field(R"re(^[ ]+(versionName|versionCode|minSdkVersion|targetSdkVersion):[ \t]*('(?:[^']|'')*'|"(?:[^"\\]|\\.)*"|[^\r\n#]*))re");
    QString section;
    int offset = 0;
    for (const auto &line : text.split('\n')) {
        if (!line.isEmpty() && !line.front().isSpace() && !line.startsWith('#')) section = line.section(':', 0, 0);
        auto match = field.match(line);
        auto key = match.captured(1);
        if (match.hasMatch() && section == (key.startsWith("version") ? "versionInfo" : "sdkInfo")) {
            auto raw = match.captured(2).trimmed();
            auto value = raw;
            if (raw.startsWith('\'') && raw.endsWith('\'')) value = raw.mid(1, raw.size() - 2).replace("''", "'");
            if (raw.startsWith('"')) value = QJsonDocument::fromJson(("[" + raw + "]").toUtf8()).array().at(0).toString();
            int start = offset + match.capturedStart(2);
            fields.insert(key, {start, int(start + raw.size()), value});
        }
        offset += line.size() + 1;
    }
    return fields;
}

void inspectNetwork(Project &p, const QString &path, const QList<Tag> &tags)
{
    if (tags.isEmpty() || tags.first().name != "network-security-config") return;
    const auto ref = p.manifest.at(p.app).attr("networkSecurityConfig");
    const bool linked = ref == "@xml/" + QFileInfo(path).completeBaseName();
    QMap<int, QStringList> domains;
    for (const auto &tag : tags) {
        if (tag.name == "domain") domains[tag.parent] << (tag.attributes.value("includeSubdomains") == "true"
            ? "*." : "") + tag.text.trimmed();
    }
    for (int i = 0; i < tags.size(); ++i) {
        const auto &tag = tags.at(i);
        QString scope = QObject::tr("Base");
        for (int parent = i; parent >= 0; parent = tags.at(parent).parent) {
            if (domains.contains(parent)) { scope = domains.value(parent).join(", "); break; }
            if (tags.at(parent).name == "debug-overrides") scope = QObject::tr("Debug only");
        }
        if (!linked) scope.prepend(QObject::tr("Unlinked · "));
        const auto add = [&](const QString &name, const QString &detail) {
            p.policies << Policy{path, scope, name, detail, tag.line};
        };
        if (tag.attributes.contains("cleartextTrafficPermitted"))
            add(QObject::tr("Cleartext traffic"), tag.attributes.value("cleartextTrafficPermitted"));
        else if (tag.name == "domain") add(QObject::tr("Domain"), tag.text.trimmed());
        else if (tag.name == "certificates") {
            auto src = tag.attributes.value("src");
            if (tag.attributes.value("overridePins") == "true") src += QObject::tr(" · overrides pins");
            add(QObject::tr("Trust anchor"), src);
        } else if (tag.name == "pin-set") {
            const auto date = QDate::fromString(tag.attributes.value("expiration"), Qt::ISODate);
            auto exp = tag.attributes.value("expiration", QObject::tr("No expiration"));
            if (date.isValid() && date < QDate::currentDate()) exp += QObject::tr(" · expired");
            add(QObject::tr("Pin set"), exp);
        } else if (tag.name == "pin") add(QObject::tr("Certificate pin"), tag.attributes.value("digest") + "  " + tag.text.trimmed());
        else if (tag.name == "debug-overrides") add(QObject::tr("Debug overrides"), QObject::tr("Declared"));
    }
}

void indexValues(Project &p, const QString &path, const QList<Tag> &tags)
{
    const auto qualifier = path.section('/', 1, 1).mid(7);
    for (int i = 1; i < tags.size(); ++i) {
        const auto &tag = tags.at(i);
        if (tag.parent != 0) continue;
        auto type = tag.name == "item" ? tag.attributes.value("type") : tag.name;
        const auto key = tag.attributes.value("name");
        if (key.isEmpty() || !(type == "string" || type == "bool" || type == "integer" || type == "color"
                || type == "string-array" || type == "integer-array" || type == "array")) continue;
        bool editable = tag.simple && tag.close >= tag.content;
        QString value = tag.text;
        if (type.endsWith("array")) {
            QStringList entries;
            editable = tag.close >= tag.content;
            for (int j = i + 1; j < tags.size() && tags.at(j).parent != 0; ++j) {
                const auto &item = tags.at(j);
                if (item.parent != i || item.name != "item" || !item.simple || !item.attributes.isEmpty()) editable = false;
                entries << item.text;
            }
            value = arrayText(entries);
        }
        p.values << Value{path, qualifier, type, key, value, tag.line, tag.content, tag.close, editable};
    }
}
}

// Retain original ranges. Re-serializing whole Android XML documents can
// otherwise change resource whitespace, namespace prefixes and styled strings.
bool parseXml(const QString &source, QList<Tag> &tags, QString &error)
{
    tags.clear();
    QXmlStreamReader xml(source);
    QList<int> stack;
    while (!xml.atEnd()) {
        auto token = xml.readNext();
        const int end = int(xml.characterOffset());
        if (token == QXmlStreamReader::DTD) xml.raiseError(QObject::tr("DTD declarations are unsupported."));
        if (xml.isStartElement()) {
            Tag tag;
            tag.name = xml.qualifiedName().toString();
            tag.start = int(source.lastIndexOf('<', end - 1));
            tag.content = end;
            tag.line = int(xml.lineNumber());
            if (tag.start < 0 || source.mid(end - 1, 1) != ">") {
                error = QObject::tr("Cannot locate the XML element at line %1.").arg(tag.line);
                return false;
            }
            if (!stack.isEmpty()) {
                tag.parent = stack.last();
                tags[tag.parent].simple = false;
            }
            for (const auto &a : xml.attributes()) {
                const auto key = a.namespaceUri() == androidUri ? "android:" + a.name().toString() : a.qualifiedName().toString();
                tag.attributes.insert(key, a.value().toString());
            }
            stack.append(tags.size());
            tags.append(tag);
        } else if (xml.isEndElement() && !stack.isEmpty()) {
            auto &tag = tags[stack.takeLast()];
            tag.end = end;
            tag.close = end == tag.content ? end - 2 : int(source.lastIndexOf("</", end - 1));
        } else if (!stack.isEmpty()) {
            auto &tag = tags[stack.last()];
            if (xml.isCharacters()) tag.text += xml.text();
            if (xml.isCDATA() || xml.isComment() || xml.isProcessingInstruction()) tag.simple = false;
        }
    }
    if (!xml.hasError() && !tags.isEmpty()) return true;
    error = QObject::tr("Line %1 · %2").arg(xml.lineNumber()).arg(xml.errorString());
    return false;
}

int Project::valueIndex(const QString &ref, const QString &qualifier) const
{
    if (!ref.startsWith('@')) return -1;
    auto name = ref.mid(1);
    const auto type = name.section('/', 0, 0);
    name = name.section('/', 1);
    for (int i = 0; i < values.size(); ++i) {
        const auto &v = values.at(i);
        if (v.type == type && v.key == name && v.qualifier == qualifier) return i;
    }
    return -1;
}

QString Project::label() const
{
    auto index = valueIndex(labelRef);
    return index < 0 ? labelRef : values.at(index).text;
}

QStringList Project::variants(const QString &ref) const
{
    return images.value(ref);
}

bool load(const QString &folder, Project &p, QString &error)
{
    p = {};
    error.clear();
    p.root = QFileInfo(folder).canonicalFilePath();
    for (auto path : {manifestFile, yamlFile}) {
        if (!read(p.root, path, p.originals[path], error)) return false;
        const auto &bytes = p.originals[path];
        if (!bytes.isValidUtf8() || bytes.contains('\0')) {
            error = QObject::tr("Cannot edit %1 without valid UTF-8 text.").arg(path);
            return false;
        }
    }
    const auto xml = QString::fromUtf8(p.originals.value(manifestFile));
    if (!parseXml(xml, p.manifest, error)) return false;
    p.id = p.manifest.first().attributes.value("package");
    QXmlStreamReader reader(xml);
    reader.readNextStartElement();
    for (const auto &ns : reader.namespaceDeclarations()) {
        if (ns.namespaceUri() == androidUri) p.prefix = ns.prefix().toString();
    }
    for (int i = 0; i < p.manifest.size(); ++i) {
        const auto &tag = p.manifest.at(i);
        if (tag.name == "application" && tag.parent == 0) {
            p.app = i;
            p.icon = tag.attr("icon");
            p.roundIcon = tag.attr("roundIcon");
            p.labelRef = tag.attr("label");
            break;
        }
    }
    if (p.app < 0 || p.prefix.isEmpty() || p.id.isEmpty() || p.manifest.first().name != "manifest") {
        error = QObject::tr("Open a decoded project with a readable application manifest.");
        return false;
    }
    const auto fields = yamlFields(QString::fromUtf8(p.originals.value(yamlFile)));
    for (auto it = fields.cbegin(); it != fields.cend(); ++it) p.settings[it.key()] = it->value;
    const auto &app = p.manifest.at(p.app);
    for (const QString &key : {QString("usesCleartextTraffic"), QString("networkSecurityConfig"), QString("debuggable")}) {
        p.policies << Policy{manifestFile, QObject::tr("Application"), key,
            app.attr(key).isEmpty() ? QObject::tr("Not declared") : app.attr(key), app.line};
    }
    QDir resources(p.root + "/res");
    if (QFileInfo(resources.path()).isJunction() || QFileInfo(resources.path()).isSymLink()) {
        error = QObject::tr("Linked resource directories are unsupported.");
        return false;
    }
    const auto dirs = resources.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (const auto &dir : dirs) {
        const auto type = dir.fileName().section('-', 0, 0);
        if (dir.isJunction() || (type != "values" && type != "xml" && type != "drawable" && type != "mipmap")) continue;
        const auto entries = QDir(dir.absoluteFilePath()).entryInfoList(QDir::Files | QDir::NoSymLinks);
        for (const auto &file : entries) {
            if (QThread::currentThread()->isInterruptionRequested()) return false;
            const auto path = "res/" + dir.fileName() + "/" + file.fileName();
            if (type == "drawable" || type == "mipmap") {
                p.images["@" + type + "/" + file.baseName()] << path;
                continue;
            }
            if (file.suffix() != "xml" || file.fileName() == "public.xml") continue;
            QByteArray bytes;
            QList<Tag> tags;
            QString reason;
            if (!read(p.root, path, bytes, reason)) {
                p.warnings << path + " · " + reason;
                continue;
            }
            if (!bytes.isValidUtf8() || bytes.contains('\0')) {
                p.warnings << QObject::tr("Skipped %1 because it is not UTF-8 text.").arg(path);
                continue;
            }
            if (!parseXml(QString::fromUtf8(bytes), tags, reason)) {
                p.warnings << path + " · " + reason;
                continue;
            }
            if (type == "values") {
                p.originals.insert(path, bytes);
                indexValues(p, path, tags);
            } else inspectNetwork(p, path, tags);
        }
    }
    return true;
}

namespace {
bool validNumber(const QString &value)
{
    static const QRegularExpression positive("^[1-9][0-9]*$");
    return positive.match(value).hasMatch() && value.toInt() > 0;
}

bool metadata(const Project &p, const Edits &edits, Patches &changes, QString &error)
{
    const auto yaml = QString::fromUtf8(p.originals.value(yamlFile));
    const auto fields = yamlFields(yaml);
    auto settings = p.settings;
    settings.insert(edits.settings);
    if ((edits.settings.contains("minSdkVersion") || edits.settings.contains("targetSdkVersion"))
            && settings.value("targetSdkVersion").toInt() > 0
            && settings.value("minSdkVersion").toInt() > settings.value("targetSdkVersion").toInt()) {
        error = QObject::tr("Minimum SDK must not exceed target SDK.");
        return false;
    }
    for (auto it = edits.settings.cbegin(); it != edits.settings.cend(); ++it) {
        const bool version = it.key() == "versionName";
        if (!fields.contains(it.key()) || (version ? it->trimmed().isEmpty() || it->contains('\n') || it->contains('\r')
                : !validNumber(*it) || (it.key() == "versionCode" && it->toInt() > 2100000000))) {
            error = QObject::tr("Invalid or unavailable setting %1.").arg(it.key());
            return false;
        }
        const auto field = fields.value(it.key());
        auto value = *it;
        if (version || field.start >= yaml.size() || yaml.at(field.start) == '\'' || yaml.at(field.start) == '"')
            value = "'" + value.replace("'", "''") + "'";
        changes[yamlFile].append({field.start, field.end, value});
    }
    return true;
}

bool validValue(const QString &type, const QString &text)
{
    if (text.startsWith('@') || text.startsWith('?')) return true;
    if (type == "bool") return text == "true" || text == "false";
    if (type == "integer") {
        bool ok;
        text.toInt(&ok, 0);
        return ok;
    }
    if (type == "color") {
        static const QRegularExpression hex("^#(?:[a-fA-F0-9]{3,4}|[a-fA-F0-9]{6}|[a-fA-F0-9]{8})$");
        return hex.match(text).hasMatch();
    }
    return true;
}

bool resources(const Project &p, const QMap<int, QString> &values, Patches &changes, QString &error)
{
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (it.key() < 0 || it.key() >= p.values.size()) {
            error = QObject::tr("Resource no longer exists.");
            return false;
        }
        const auto &v = p.values.at(it.key());
        error = QObject::tr("Check %1 in %2. Use the XML editor for styled values.").arg(v.key, v.path);
        if (!v.editable || !validValue(v.type, *it)) return false;
        auto content = it->toHtmlEscaped();
        if (v.type.endsWith("array")) {
            const auto doc = QJsonDocument::fromJson(it->toUtf8());
            if (!doc.isArray()) return false;
            content.clear();
            const auto items = doc.array();
            for (const auto &item : items) {
                if (!item.isString() || (v.type == "integer-array" && !validValue("integer", item.toString()))) return false;
                content += "\n        <item>" + item.toString().toHtmlEscaped() + "</item>";
            }
            content += "\n    ";
        }
        changes[v.path].append({v.start, v.end, content});
        error.clear();
    }
    return true;
}

bool updateManifest(const Project &p, const Edits &edits, QMap<int, QMap<QString, QString>> attrs,
                    Patches &changes, QStringList &warnings, QString &error)
{
    const auto xml = QString::fromUtf8(p.originals.value(manifestFile));
    auto &patches = changes[manifestFile];
    auto name = p.prefix + ":name";
    QSet<QString> existing;
    QList<int> launcherCategories;
    for (int i = 0; i < p.manifest.size(); ++i) {
        auto &tag = p.manifest.at(i);
        if (tag.name == "uses-permission" || tag.name == "uses-permission-sdk-23") {
            if (edits.removedPermissions.contains(i)) patches.append(Edit{tag.start, tag.end, {}});
            else existing.insert(tag.attr("name"));
        }
        if (tag.name == "category" && tag.attr("name") == "android.intent.category.LAUNCHER" && tag.parent >= 0) {
            const auto &filter = p.manifest.at(tag.parent);
            if (filter.name != "intent-filter" || filter.parent < 0) continue;
            for (int j = tag.parent + 1; j < p.manifest.size() && p.manifest.at(j).start < filter.close; ++j) {
                const auto &child = p.manifest.at(j);
                if (child.name == "action" && child.attr("name") == "android.intent.action.MAIN") {
                    launcherCategories << i;
                    break;
                }
            }
        }
    }
    QSet<int> launchers;
    if (edits.launcher >= 0) launchers.insert(edits.launcher);
    else for (int index : launcherCategories)
        launchers.insert(p.manifest.at(p.manifest.at(index).parent).parent);
    for (int index : std::as_const(launchers)) {
        const auto &tag = p.manifest.value(index);
        if (tag.name != "activity" && tag.name != "activity-alias") continue;
        auto overrides = attrs.value(p.app);
        if (!edits.label.isNull() && !overrides.contains("label")) overrides["label"] = p.labelRef;
        for (const auto &key : {QString("label"), QString("icon"), QString("roundIcon")}) {
            if (key == "roundIcon" && overrides.contains("icon") && !overrides.contains(key))
                overrides[key] = overrides.value("icon");
            if (!overrides.contains(key) || tag.attr(key).isEmpty() || tag.attr(key) == overrides.value(key)) continue;
            if (!edits.syncLauncher) {
                warnings << QObject::tr("Launcher %1 has its own %2. Select Update launcher overrides in General to change it too.")
                                .arg(tag.attr("name"), key);
            } else if (attrs.value(index).contains(key) && attrs.value(index).value(key) != overrides.value(key)) {
                error = QObject::tr("Launcher and component edits conflict for %1.").arg(tag.attr("name"));
                return false;
            } else attrs[index][key] = overrides.value(key);
        }
    }
    QString permissions;
    for (const auto &permission : edits.permissions) {
        static const QRegularExpression valid("^[A-Za-z][A-Za-z0-9_.]*$");
        if (!valid.match(permission).hasMatch() || existing.contains(permission)) {
            error = QObject::tr("Invalid or duplicate permission %1").arg(permission);
            return false;
        }
        existing.insert(permission);
        permissions += "<uses-permission " + name + "=\"" + permission + "\"/>\n    ";
    }
    if (!permissions.isEmpty()) {
        auto offset = p.manifest.at(p.app).start;
        patches.append({offset, offset, permissions});
    }
    if (edits.launcher >= 0) {
        const auto target = p.manifest.value(edits.launcher);
        if (launcherCategories.size() != 1 || (target.name != "activity" && target.name != "activity-alias")
                || attrs.value(edits.launcher).value("enabled", target.attr("enabled")) == "false" || target.attr("exported") != "true") {
            error = QObject::tr("Switching launchers requires one existing launcher and an enabled, explicitly exported activity.");
            return false;
        }
        const auto old = p.manifest.at(launcherCategories.first());
        const auto &filter = p.manifest.at(old.parent);
        if (filter.parent != edits.launcher) {
            patches.append(Edit{old.start, old.end, {}});
            QString added = "\n            <intent-filter>\n                <action " + name
                + "=\"android.intent.action.MAIN\"/>\n                <category " + name
                + "=\"android.intent.category.LAUNCHER\"/>\n            </intent-filter>\n        ";
            if (target.close < target.content)
                patches.append({target.close, target.content, ">" + added + "</" + target.name + ">"});
            else patches.append({target.close, target.close, added});
        }
    }
    for (auto it = attrs.cbegin(); it != attrs.cend(); ++it) {
        const auto &tag = p.manifest.at(it.key());
        const auto startTag = xml.mid(tag.start, tag.content - tag.start);
        QString extra;
        for (auto a = it->cbegin(); a != it->cend(); ++a) {
            auto attr = a.key() == "package" ? a.key() : p.prefix + ':' + a.key();
            // Consume one complete attribute at a time, including embedded '=' signs.
            static const QRegularExpression attribute(R"re(\s+([:\w.-]+)\s*=\s*(?:"([^"]*)"|'([^']*)'))re");
            auto matches = attribute.globalMatch(startTag);
            bool found = false;
            while (matches.hasNext()) {
                const auto m = matches.next();
                if (m.captured(1) != attr) continue;
                const int group = m.capturedStart(2) >= 0 ? 2 : 3;
                patches.append({int(tag.start + m.capturedStart(group)), int(tag.start + m.capturedEnd(group)), quoted(*a)});
                found = true;
                break;
            }
            if (!found) extra += " " + attr + "=\"" + quoted(*a) + "\"";
        }
        const int at = tag.content - (startTag.endsWith("/>") ? 2 : 1);
        if (!extra.isEmpty()) patches.append({at, at, extra});
    }
    return true;
}
}

bool plan(const Project &p, const Edits &edits, Plan &out, QString &error)
{
    out = {};
    error.clear();
    out.root = p.root;
    out.warnings = p.warnings;
    Patches changes;
    for (auto group = edits.translationsToAdd.cbegin(); group != edits.translationsToAdd.cend(); ++group) {
        QString file;
        for (const auto &v : p.values) {
            if (v.qualifier != group.key() || v.qualifier.isEmpty()) continue;
            file = v.path;
            if (v.type == "string") break;
        }
        const auto source = QString::fromUtf8(p.originals.value(file));
        QList<Tag> tags;
        if (file.isEmpty() || !parseXml(source, tags, error) || tags.isEmpty() || tags.first().name != "resources") {
            error = QObject::tr("No editable resource file for %1.").arg(group.key());
            return false;
        }
        const int offset = tags.first().close;
        const auto newline = source.contains("\r\n") ? "\r\n" : "\n";
        QString extra;
        for (auto it = group->cbegin(); it != group->cend(); ++it) {
            const QString ref = "@string/" + it.key();
            const int base = p.valueIndex(ref);
            if (base < 0 || !p.values.at(base).editable || p.valueIndex(ref, group.key()) >= 0) {
                error = QObject::tr("Cannot add translation for %1 in %2.").arg(ref, file);
                return false;
            }
            extra += "    <string name=\"" + quoted(it.key()) + "\">" + it->toHtmlEscaped() + "</string>" + newline;
        }
        changes[file].append({offset, offset, extra});
    }
    auto values = edits.values;
    auto attrs = edits.attributes;
    if (!edits.label.isNull()) {
        if (edits.label.trimmed().isEmpty()) {
            error = QObject::tr("Enter an application name.");
            return false;
        }
        auto replacement = literal(edits.label);
        if (p.labelRef.startsWith('@')) {
            if (p.valueIndex(p.labelRef) < 0) {
                error = QObject::tr("Cannot resolve the default name. Inspect the manifest label first.");
                return false;
            }
            out.warnings << QObject::tr("The name updates %1 wherever this string is used.").arg(p.labelRef);
            for (int i = 0; i < p.values.size(); ++i) {
                auto &v = p.values.at(i);
                if (p.labelRef != "@string/" + v.key || v.type != "string" || (!edits.translations && !v.qualifier.isEmpty())) continue;
                if (values.contains(i) && values.value(i) != replacement) {
                    error = QObject::tr("The name and resource edits conflict for %1.").arg(v.path);
                    return false;
                }
                values.insert(i, replacement);
            }
        } else attrs[p.app]["label"] = replacement;
    }
    if ((!edits.icon.source.isNull() || !edits.replacements.isEmpty()) && !icons(p, edits, out, attrs[p.app], error)) return false;
    if (!metadata(p, edits, changes, error) || !resources(p, values, changes, error)
            || !updateManifest(p, edits, attrs, changes, out.warnings, error)) return false;
    for (auto it = changes.begin(); it != changes.end(); ++it) {
        if (it->isEmpty()) continue;
        auto source = QString::fromUtf8(p.originals.value(it.key()));
        std::sort(it->begin(), it->end(), [](const Edit &a, const Edit &b) {
            return a.start == b.start ? a.end > b.end : a.start > b.start;
        });
        int last = source.size();
        for (auto &patch : std::as_const(*it)) {
            if (patch.start < 0 || patch.end < patch.start || patch.end > last) {
                error = QObject::tr("Overlapping edits in %1").arg(it.key());
                return false;
            }
            source.replace(patch.start, patch.end - patch.start, patch.replacement);
            last = patch.start;
        }
        if (it.key().endsWith(".xml")) {
            QList<Tag> verify;
            if (!parseXml(source, verify, error)) return false;
        }
        if (!stage(p, out, it.key(), source.toUtf8(), error)) return false;
    }
    if (!edits.package.isEmpty() && edits.package != p.id && !renamePackage(p, edits.package, out, error)) return false;
    return true;
}
}
