#include "apkanalysis.h"
#include "apkbinary.h"
#include "manifest.h"
#include <QJsonArray>
#include <QLocale>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

namespace ApkAnalysis {
QString hexId(quint32 id)
{
    return QString("0x%1").arg(id, 8, 16, QChar('0'));
}

namespace {
Reader chunk(Reader parent, Offset pos)
{
    const auto header = parent.u16(pos + 2);
    const auto size = parent.u32(pos + 4);
    require(header >= 8 && size >= header);
    return parent.slice(pos, size);
}

template<class Visit> void children(Reader parent, Visit visit)
{
    for (Offset pos = parent.u16(2); pos < parent.data.size();) {
        const auto child = chunk(parent, pos);
        visit(child.u16(0), child);
        pos += child.data.size();
    }
}

struct Pool {
    Reader data;
    QString at(quint32 index) const {
        if (index == 0xffffffff) return {};
        require(data.u16(0) == 1 && index < data.u32(8));
        Offset p = Offset(data.u32(20)) + data.u32(data.u16(2) + 4LL * index);
        if (data.u32(16) & 0x100) {
            auto length = [&]() {
                int n = data.u8(p++);
                return n & 128 ? ((n & 127) << 8) | data.u8(p++) : n;
            };
            length(); // UTF-16 length precedes the byte length.
            int bytes = length();
            require(bytes <= 1024 * 1024);
            return QString::fromUtf8(data.slice(p, bytes).data);
        }
        quint32 n = data.u16(p);
        p += 2;
        if (n & 0x8000) {
            n = ((n & 0x7fff) << 16) | data.u16(p);
            p += 2;
        }
        require(n <= 524288);
        data.check(p, n * 2);
        QString result(n, Qt::Uninitialized);
        qFromLittleEndian<quint16>(data.data.data() + p, n, result.data());
        return result;
    }
};

QString value(const Pool &pool, int type, quint32 data)
{
    switch (type) {
    case 0: return "@null";
    case 1: case 7: return "@" + hexId(data);
    case 2: case 8: return "?" + hexId(data);
    case 3: return pool.at(data);
    case 4: {
        float f;
        memcpy(&f, &data, sizeof(f));
        return QString::number(f);
    }
    case 5: case 6: {
        const QStringList units = type == 5 ? QStringList{"px","dp","sp","pt","in","mm"} : QStringList{"%","%p"};
        const int shifts[] = {0, 7, 15, 23};
        const double n = double(qint32(data) >> 8) / (1 << shifts[(data >> 4) & 3]);
        return QString::number(type == 6 ? n * 100 : n) + units.value(data & 15);
    }
    case 16: return QString::number(qint32(data));
    case 18: return data ? "true" : "false";
    case 28: case 29: case 30: case 31: return "#" + hexId(data).mid(2);
    default: return hexId(data);
    }
}

QString binaryXml(const QByteArray &bytes)
{
    if (bytes.trimmed().startsWith('<')) return QString::fromUtf8(bytes);
    const auto root = chunk({bytes}, 0);
    require(root.u16(0) == 3);
    Pool pool;
    QString text;
    QXmlStreamWriter xml(&text);
    xml.setAutoFormatting(true);
    xml.writeStartDocument();
    QList<QPair<QString, QString>> namespaces;
    int depth = 0;
    bool hasRoot = false;
    Offset namespaceBytes = 0;
    children(root, [&](int type, Reader node) {
        require(text.size() < 16 * 1024 * 1024);
        const Offset ext = node.u16(2);
        auto str = [&](Offset p) { return pool.at(node.u32(p)); };
        if (type == 1) pool.data = node;
        else if (type == 0x100) {
            const auto prefix = str(ext), uri = str(ext + 4);
            namespaceBytes += prefix.size() + uri.size();
            require(namespaceBytes < 1024 * 1024 && namespaces.size() < 512);
            namespaces.append({prefix, uri});
        } else if (type == 0x102) {
            require(depth || !hasRoot);
            hasRoot = true;
            require(++depth <= 256);
            const auto uri = str(ext);
            const auto name = str(ext + 4);
            if (uri.isEmpty()) xml.writeStartElement(name);
            else xml.writeStartElement(uri, name);
            for (const auto &ns : namespaces) xml.writeNamespace(ns.second, ns.first);
            namespaces.clear();
            const auto size = node.u16(ext + 10);
            const auto count = node.u16(ext + 12);
            require(size >= 20 && count <= 8192);
            Offset pos = ext + node.u16(ext + 8);
            for (int i = 0; i < count; ++i, pos += size) {
                const auto ns = str(pos);
                const auto key = str(pos + 4);
                // Rebuilt manifests can also store a raw @type/name alongside the
                // compiled reference. Use its ID for resource lookup and navigation.
                const auto type = node.u8(pos + 15);
                const bool reference = type == 1 || type == 7;
                const auto v = !reference && node.u32(pos + 8) != 0xffffffff ? str(pos + 8)
                    : value(pool, type, node.u32(pos + 16));
                if (ns.isEmpty()) xml.writeAttribute(key, v);
                else xml.writeAttribute(ns, key, v);
                require(text.size() < 16 * 1024 * 1024);
            }
        } else if (type == 0x103) {
            require(depth-- > 0);
            xml.writeEndElement();
        } else if (type == 0x104) xml.writeCharacters(str(ext));
    });
    require(hasRoot && depth == 0 && !xml.hasError());
    xml.writeEndDocument();
    return text;
}

QString localeCode(Reader c, int off, char base)
{
    const int a = c.u8(off), b = c.u8(off + 1);
    if (!(a & 128)) return a ? QString::fromLatin1(c.data.data() + off, 2) : QString();
    return QString(QChar(base + (b & 31))) + QChar(base + ((b >> 5) | ((a & 3) << 3)))
        + QChar(base + ((a >> 2) & 31));
}

QString qualifiers(Reader c)
{
    QStringList parts;
    if (c.u16(4)) parts << "mcc" + QString::number(c.u16(4));
    if (c.u16(6)) parts << "mnc" + QString::number(c.u16(6));
    auto language = localeCode(c, 8, 'a');
    if (!language.isEmpty()) parts << language;
    auto region = localeCode(c, 10, '0');
    if (!region.isEmpty()) parts << "r" + region;
    if (c.data.size() >= 36) {
        if ((c.u8(28) & 0xc0) == 0x80) parts << "ldrtl";
        if (c.u16(30)) parts << QString("sw%1dp").arg(c.u16(30));
        if (c.u16(32)) parts << QString("w%1dp").arg(c.u16(32));
        if (c.u16(34)) parts << QString("h%1dp").arg(c.u16(34));
    }
    if (c.u8(12)) parts << (c.u8(12) == 2 ? "land" : "port");
    if (c.data.size() >= 30 && (c.u8(29) & 0x30)) parts << ((c.u8(29) & 0x30) == 0x20 ? "night" : "notnight");
    static const QHash<int, QString> densities{{120,"ldpi"},{160,"mdpi"},{213,"tvdpi"},{240,"hdpi"},
        {320,"xhdpi"},{480,"xxhdpi"},{640,"xxxhdpi"},{65534,"anydpi"},{65535,"nodpi"}};
    const int d = c.u16(14);
    if (d) parts << densities.value(d, QString::number(d) + "dpi");
    if (c.u16(24)) parts << "v" + QString::number(c.u16(24));
    return parts.join('-');
}

void readTable(const QByteArray &bytes, Resources &result)
{
    const auto root = chunk({bytes}, 0);
    require(root.u16(0) == 2);
    Pool global;
    Offset budget = 3000000;
    children(root, [&](int type, Reader pkg) {
        if (type == 1) global.data = pkg;
        if (type != 0x200) return;
        const Pool types{chunk(pkg, pkg.u32(268))}, keys{chunk(pkg, pkg.u32(276))};
        const quint32 pkgId = pkg.u32(8) << 24;
        const auto typeOffset = pkg.u16(2) >= 288 ? pkg.u32(284) : 0;
        children(pkg, [&](int kind, Reader t) {
            if (kind != 0x201) return;
            auto config = t.slice(20, t.u32(20));
            auto configName = qualifiers(config);
            auto typeName = types.at(t.u8(8) - 1);
            const auto base = pkgId | ((t.u8(8) + typeOffset) << 16);
            const auto count = t.u32(12);
            const auto start = t.u32(16);
            const bool sparse = t.u8(9) & 1, small = t.u8(9) & 2;
            require(count <= 65536 && (budget -= count) >= 0);
            for (quint32 i = 0; i < count; ++i) {
                Offset p = t.u16(2) + (small ? 2 : 4) * i;
                quint32 index = i;
                if (sparse) { index = t.u16(p); p += 2; }
                Offset off = 0;
                if (sparse || small) {
                    if (t.u16(p) == 0xffff) continue;
                    off = 4LL * t.u16(p);
                } else {
                    if (t.u32(p) == 0xffffffff) continue;
                    off = t.u32(p);
                }
                p = start + off;
                const auto flags = t.u16(p + 2);
                const auto key = keys.at((flags & 8) ? t.u16(p) : t.u32(p + 4));
                QString v;
                const auto data = p + t.u16(p);
                if (flags & 8) v = value(global, flags >> 8, t.u32(p + 4));
                else if (flags & 1) {
                    const auto n = t.u32(p + 12);
                    require((budget -= n) >= 0);
                    for (quint32 j = 0; j < n; ++j) {
                        const auto item = data + 12LL * j;
                        if (j) v += ", ";
                        v += hexId(t.u32(item)) + "=" + value(global, t.u8(item + 7), t.u32(item + 8));
                        require(v.size() < 524288);
                    }
                } else v = value(global, t.u8(data + 3), t.u32(data + 4));
                result.cost += sizeof(Resource) + (key.size() + v.size()) * 2 + 64;
                require(result.cost < 128 * 1024 * 1024);
                result.rows.append({base | index, typeName, key, configName, v, config.u16(14)});
            }
        });
    });
}

QString resolve(const Resources &res, QString text, bool image)
{
    const auto lang = QLocale().name().section('_', 0, 0);
    for (int depth = 0; depth < 10 && text.startsWith("@0x"); ++depth) {
        const auto id = text.mid(1).toUInt(nullptr, 16);
        int best = -1;
        text.clear();
        for (const auto &r : res.rows) {
            if (r.id != id) continue;
            int rank = r.config.startsWith(lang) ? 3 : r.config.isEmpty() ? 2 : 1;
            if (image && !r.value.endsWith(".xml")) rank += 100 + (r.density < 1000 ? r.density : 0);
            if (rank > best) { text = r.value; best = rank; }
        }
    }
    return text.startsWith('@') ? QString() : text;
}

void metadata(Resources &res, QZipReader &zip)
{
    QXmlStreamReader xml(res.manifest);
    QJsonArray permissions;
    const auto attr = [&](const QString &name) {
        return xml.attributes().value("http://schemas.android.com/apk/res/android", name).toString();
    };
    while (!xml.atEnd()) {
        if (xml.readNext() != QXmlStreamReader::StartElement) continue;
        if (xml.name() == u"manifest") {
            res.metadata["package"] = xml.attributes().value("package").toString();
            res.metadata["split"] = xml.attributes().value("split").toString();
            res.metadata["versionCode"] = attr("versionCode");
            res.metadata["versionName"] = resolve(res, attr("versionName"), false);
        } else if (xml.name() == u"uses-sdk") {
            res.metadata["minSdk"] = attr("minSdkVersion");
            res.metadata["targetSdk"] = attr("targetSdkVersion");
        } else if (xml.name().startsWith(u"uses-permission")) {
            if (!attr("name").isEmpty()) permissions.append(attr("name"));
        } else if (xml.name() == u"application") {
            res.metadata["name"] = resolve(res, attr("label"), false);
            const auto icon = resolve(res, attr("icon"), true);
            if (icon.startsWith("res/") && !icon.endsWith(".xml")) {
                try { res.icon = readEntry(zip, icon, 4 * 1024 * 1024); }
                catch (const QString &) { /* An optional image must not block inspection. */ }
            }
        }
    }
    if (xml.hasError()) throw xml.errorString();
    const auto launchers = Manifest::launchers(res.manifest);
    if (!launchers.isEmpty()) res.metadata["launcher"] = launchers.first().name;
    res.metadata["permissions"] = permissions;
}
}

QString decodeXml(const QByteArray &bytes, QString &error)
{
    error.clear();
    try { return binaryXml(bytes); }
    catch (const QString &message) { error = message; return {}; }
}

QString xmlFile(const QString &path, const QString &entry, QString &error)
{
    try {
        QZipReader zip(path);
        return decodeXml(readEntry(zip, entry, 8 * 1024 * 1024), error);
    } catch (const QString &message) { error = message; return {}; }
}

QSharedPointer<const Resources> resources(const QString &path)
{
    return cached<Resources>(path, "resources", [&](Resources &res) {
        QZipReader zip(path);
        bool table = false;
        for (const auto &file : zip.fileInfoList()) {
            if (file.filePath == "resources.arsc") table = true;
            if (file.filePath.endsWith(".xml", Qt::CaseInsensitive) && file.isFile) res.xmlFiles << file.filePath;
        }
        res.xmlFiles.sort();
        res.manifest = binaryXml(readEntry(zip, "AndroidManifest.xml", 8 * 1024 * 1024));
        if (table) {
            try { readTable(readEntry(zip, "resources.arsc", 64 * 1024 * 1024), res); }
            catch (const QString &message) { res.tableError = message; res.rows.clear(); }
        }
        metadata(res, zip);
        res.cost += res.icon.size() + 2 * res.manifest.size() + res.xmlFiles.size() * 160;
    });
}
}
