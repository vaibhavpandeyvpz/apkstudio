#include "manifest.h"
#include <QXmlStreamReader>
#include <QSet>

QList<Manifest::Launcher> Manifest::launchers(const QString &source)
{
    QXmlStreamReader xml(source);
    QList<Launcher> result;
    QSet<QString> disabled;
    const QString android = "http://schemas.android.com/apk/res/android";
    if (!xml.readNextStartElement() || xml.name() != u"manifest") {
        return {};
    }
    const QString package = xml.attributes().value("package").toString();
    const auto attr = [&](const QString &key) { return xml.attributes().value(android, key).toString(); };
    const auto qualified = [&](QString name) -> QString {
        if (name.isEmpty() || package.isEmpty()) {
            return name;
        }
        if (name.startsWith('.')) {
            return package + name;
        }
        return name.contains('.') ? name : package + '.' + name;
    };
    while (xml.readNextStartElement()) {
        if (xml.name() != u"application" || attr("enabled") == "false") {
            xml.skipCurrentElement();
            continue;
        }
        while (xml.readNextStartElement()) {
            const bool alias = xml.name() == u"activity-alias";
            if (!alias && xml.name() != u"activity") {
                xml.skipCurrentElement();
                continue;
            }
            const auto name = qualified(attr("name"));
            const auto target = alias ? qualified(attr("targetActivity")) : name;
            const int line = int(xml.lineNumber());
            if (!alias && attr("enabled") == "false") {
                disabled.insert(name);
            }
            if (target.isEmpty() || name.isEmpty() || attr("enabled") == "false" || attr("exported") == "false") {
                xml.skipCurrentElement();
                continue;
            }
            bool found = false;
            while (xml.readNextStartElement()) {
                if (xml.name() != u"intent-filter") {
                    xml.skipCurrentElement();
                    continue;
                }
                bool main = false, launcher = false;
                while (xml.readNextStartElement()) {
                    const auto value = attr("name");
                    main |= xml.name() == u"action" && value == "android.intent.action.MAIN";
                    launcher |= xml.name() == u"category" && (value == "android.intent.category.LAUNCHER"
                                || value == "android.intent.category.LEANBACK_LAUNCHER");
                    xml.skipCurrentElement();
                }
                found |= main && launcher;
            }
            if (found) {
                result.append({name, target, line});
            }
        }
    }
    while (!xml.atEnd()) {
        xml.readNext();
    }
    if (xml.hasError()) {
        return {};
    }
    result.removeIf([&](const Launcher &entry) { return disabled.contains(entry.target); });
    return result;
}
