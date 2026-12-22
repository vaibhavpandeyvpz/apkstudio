#pragma once

#include <QDir>
#include <QJsonArray>
#include <QJsonObject>

namespace Mcp
{
using Obj = QJsonObject;
using Array = QJsonArray;
inline Obj str(const QString &description, bool allowEmpty = false)
{
    return { { "type", "string" }, { "description", description }, { "minLength", allowEmpty ? 0 : 1 } };
}
inline Obj flag(const QString &description)
{
    return { { "type", "boolean" }, { "description", description } };
}
inline Obj number(const QString &description, int min = 0, int max = 10000000)
{
    return { { "type", "integer" }, { "minimum", min }, { "maximum", max }, { "description", description } };
}
inline Obj choice(const QStringList &values)
{
    return { { "type", "string" }, { "enum", Array::fromStringList(values) } };
}
inline Obj strings(const QString &description)
{
    return { { "type", "array" }, { "items", Obj { { "type", "string" }, { "minLength", 1 } } }, { "minItems", 1 },
        { "maxItems", 100 }, { "description", description } };
}
inline QString local(const QString &input, bool folder = false, bool create = false)
{
    const auto path = QDir::cleanPath(QDir::fromNativeSeparators(input));
    const QFileInfo file(path);
    if (!file.isAbsolute() || path.startsWith("//") || file.isSymLink() || file.isJunction())
        throw QString("Use an absolute local path without links: ") + input;
    if (create) {
        if (file.exists() || !file.dir().exists())
            throw QString("Choose a new path in an existing folder: ") + path;
    } else if (!file.isReadable() || (folder ? !file.isDir() : !file.isFile())) {
        throw QString("Cannot read ") + path;
    }
    return path;
}
inline Obj paged(Obj properties = { })
{
    properties.insert("offset", number("First matching result, zero based."));
    properties.insert("limit", number("Maximum rows, default 100.", 1, 500));
    return properties;
}
struct Page {
    int skip, limit;
    Array rows;
    bool more = false;
    explicit Page(const Obj &args)
        : skip(args.value("offset").toInt())
        , limit(args.value("limit").toInt(100))
    {
    }
    bool add(const QJsonValue &item)
    {
        if (skip > 0) {
            --skip;
            return true;
        }
        if (rows.size() >= limit) {
            more = true;
            return false;
        }
        rows.append(item);
        return true;
    }
    Obj result() const { return { { "items", rows }, { "more", more } }; }
};
}
