#include "sourceinsight.h"
#include "smalinavigation.h"
#include "applicationproject.h"
#include "resourcepreview.h"
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <algorithm>
#include <QRegularExpression>
#include <QThread>
#include <QXmlStreamReader>

namespace Insight {
namespace {
const QRegularExpression &resourcePattern()
{
    static const QRegularExpression pattern(
        R"(@\+?([\w]+)/([\w.]+)|\b0[xX][\da-fA-F]{8}\b|R\$(\w+);->([\w.]+)|\bR\.(\w+)\.([\w]+))");
    return pattern;
}

QString keyFor(const Catalog &catalog, const QRegularExpressionMatch &m)
{
    if (m.captured().startsWith('0'))
        return catalog.ids.value(m.captured().toLower());
    for (int i : {1, 3, 5})
        if (!m.captured(i).isEmpty())
            return "@" + m.captured(i) + "/" + m.captured(i + 1);
    return {};
}

QString definition(const QString &text, int column)
{
    static const QRegularExpression tag(
        R"(<(string|color|style|bool|dimen|integer|array|plurals|item|public)\b[^>]*>)");
    static const QRegularExpression name(R"(\bname\s*=\s*["']([\w.]+)["'])");
    static const QRegularExpression type(R"(\btype\s*=\s*["'](\w+)["'])");
    for (auto i = tag.globalMatch(text); i.hasNext();) {
        auto t = i.next();
        if (column < t.capturedStart() || column > t.capturedEnd())
            continue;
        auto n = name.match(t.captured());
        if (!n.hasMatch())
            return {};
        auto kind = t.captured(1);
        if (kind == "item" || kind == "public")
            kind = type.match(t.captured()).captured(1);
        return kind.isEmpty() ? QString() : "@" + kind + "/" + n.captured(1);
    }
    return {};
}

// Keep offsets stable so results can select the original text.
QString javaCode(QString text, bool &comment)
{
    QChar quote;
    bool escaped = false;
    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        const QChar next = i + 1 < text.size() ? text.at(i + 1) : QChar();
        if (comment) {
            text[i] = ' ';
            if (ch == '*' && next == '/') {
                text[++i] = ' ';
                comment = false;
            }
        } else if (!quote.isNull()) {
            text[i] = ' ';
            if (!escaped && ch == quote)
                quote = QChar();
            escaped = !escaped && ch == '\\';
        } else if (ch == '/' && next == '/') {
            text.truncate(i);
            break;
        } else if (ch == '/' && next == '*') {
            text[i] = ' ';
            text[++i] = ' ';
            comment = true;
        } else if (ch == '"' || ch == '\'') {
            quote = ch;
            text[i] = ' ';
        }
    }
    return text;
}

bool inProject(const QString &root, const QString &path)
{
    return !root.isEmpty() && path.startsWith(root + "/");
}
} // namespace

Catalog catalog(const QString &root, const QStringList &files, const std::function<bool()> &cancel)
{
    Catalog result;
    result.root = root;
    for (const auto &path : files) {
        if (cancel())
            return {};
        if (!path.startsWith(root + "/res/"))
            continue;
        const auto relative = path.mid(root.size() + 1);
        if (relative.count('/') != 2)
            continue;
        auto dir = relative.section('/', 1, 1);
        auto kind = dir.section('-', 0, 0);
        auto config = dir.section('-', 1);
        if (kind != "values") {
            result.entries["@" + kind + "/" + QFileInfo(path).baseName()].append({path, relative, config, 1});
            continue;
        }
        if (!path.endsWith(".xml"))
            continue;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 32 * 1024 * 1024)
            continue;
        QXmlStreamReader xml(&file);
        if (!xml.readNextStartElement() || xml.name() != u"resources")
            continue;
        while (xml.readNextStartElement()) {
            if (cancel())
                return {};
            const auto name = xml.attributes().value("name").toString();
            const auto tag = xml.name().toString();
            const auto type = tag == "public" || tag == "item" ? xml.attributes().value("type").toString()
                              : tag.endsWith("-array")         ? QString("array")
                                                               : tag;
            const auto ref = "@" + type + "/" + name;
            if (tag == "public") {
                auto id = xml.attributes().value("id").toString().toLower();
                if (!id.isEmpty()) {
                    result.ids[id] = ref;
                    result.numbers[ref] = id;
                }
                xml.skipCurrentElement();
            } else {
                const auto line = int(xml.lineNumber());
                auto text = xml.readElementText(QXmlStreamReader::IncludeChildElements);
                if (!name.isEmpty() && !type.isEmpty())
                    result.entries[ref].append({path, text.left(1024), config, line});
            }
        }
    }
    for (auto it = result.entries.begin(); it != result.entries.end(); ++it)
        std::sort(it->begin(), it->end(),
                  [](const Resource &a, const Resource &b) { return a.config < b.config; });
    return result;
}

QString Catalog::at(const QString &text, int column) const
{
    for (auto i = resourcePattern().globalMatch(text); i.hasNext();) {
        const auto m = i.next();
        if (column >= m.capturedStart() && column <= m.capturedEnd())
            return keyFor(*this, m);
    }
    return definition(text, column);
}

QStringList Catalog::related(const QString &source, bool smali) const
{
    QStringList result;
    QSet<QString> seen;
    for (auto line : source.split('\n')) {
        if (smali)
            line = Smali::maskLiterals(line);
        for (auto it = resourcePattern().globalMatch(line); it.hasNext();) {
            auto key = keyFor(*this, it.next());
            if (!seen.contains(key) && entries.contains(key)) {
                seen.insert(key);
                result << key;
            }
        }
    }
    return result;
}

QString Catalog::hint(const QString &key) const
{
    if (key.isEmpty())
        return {};
    const auto list = entries.value(key);
    if (list.isEmpty() && !numbers.contains(key))
        return {};
    auto title = QString("R.%1").arg(QString(key.mid(1)).replace('/', '.').toHtmlEscaped());
    auto html = "<b>" + title + "</b>";
    if (numbers.contains(key))
        html += "   ·   " + numbers.value(key).toHtmlEscaped();
    if (list.isEmpty())
        return html;
    const auto &first = list.first();
    html += "<br>" + first.value.left(180).toHtmlEscaped();
    if (list.size() > 1)
        html += QObject::tr("<br>%1 configurations").arg(list.size());
    QMap<QString, QString> aliases;
    QString token = first.value;
    for (int i = 0; i < 10 && token.startsWith('@') && entries.contains(token); ++i) {
        auto next = entries.value(token).first().value;
        aliases[token] = next;
        token = next;
    }
    QImage image;
    if (key.startsWith("@color/")) {
        auto ink = ResourcePreview::color(first.value, aliases);
        if (ink.isValid()) {
            image = QImage(90, 22, QImage::Format_ARGB32);
            image.fill(ink);
        }
    } else if (key.startsWith("@drawable/") || key.startsWith("@mipmap/") || key.startsWith("@layout/")) {
        QFile file(first.path);
        if (file.size() <= 2 * 1024 * 1024 && file.open(QIODevice::ReadOnly))
            image = ResourcePreview::render(file.readAll(), aliases, 112);
    }
    if (!image.isNull()) {
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        html += "<br><img src=\"data:image/png;base64," + QString::fromLatin1(buffer.data().toBase64()) + "\">";
    }
    return html;
}

Hits uses(const Catalog &catalog, const QString &key, const QStringList &files,
          const QHash<QString, QString> &buffers)
{
    Hits result;
    for (auto &file : files) {
        if (!inProject(catalog.root, file))
            continue;
        auto path = file.mid(catalog.root.size() + 1);
        bool smali = file.endsWith(".smali");
        if (!(path == "AndroidManifest.xml" || (path.startsWith("res/") && path.endsWith(".xml")) ||
              (path.startsWith("smali") && smali) || (path.startsWith("sources/") && path.endsWith(".java"))))
            continue;
        if (path.endsWith("/public.xml"))
            continue;
        if (QThread::currentThread()->isInterruptionRequested())
            return {};
        QString source;
        if (buffers.contains(file))
            source = buffers.value(file);
        else {
            QFile input(file);
            if (!input.open(QIODevice::ReadOnly) || input.size() > 32 * 1024 * 1024) {
                result.incomplete = true;
                continue;
            }
            source = QString::fromUtf8(input.readAll());
        }
        const auto lines = source.split('\n');
        bool comment = false;
        for (int i = 0; i < lines.size(); ++i) {
            QString line = lines.at(i);
            if (line.endsWith('\r'))
                line.chop(1);
            auto code = smali ? Smali::maskLiterals(line) : line;
            if (file.endsWith(".java"))
                code = javaCode(code, comment);
            if (file.endsWith(".xml")) {
                for (int pos = 0; pos < code.size();) {
                    int start = comment ? pos : code.indexOf("<!--", pos);
                    if (start < 0)
                        break;
                    auto end = code.indexOf("-->", start);
                    comment = end < 0;
                    pos = comment ? code.size() : end + 3;
                    code.replace(start, pos - start, QString(pos - start, ' '));
                }
            }
            for (auto it = resourcePattern().globalMatch(code); it.hasNext();) {
                auto m = it.next();
                if (keyFor(catalog, m) != key || m.captured().startsWith("@+"))
                    continue;
                result.rows << SearchMatch{file, i + 1, line, int(m.capturedStart()), int(m.capturedLength())};
                if (result.rows.size() >= 10000) {
                    result.incomplete = true;
                    return result;
                }
            }
        }
    }
    return result;
}

QString opcodeHelp(const QString &line, int column)
{
    static const QRegularExpression opcode(R"(^\s*([a-z][a-z0-9/-]*)(?=\s|$))");
    const auto m = opcode.match(line);
    if (!m.hasMatch() || column < m.capturedStart(1) || column >= m.capturedEnd(1))
        return {};
    const auto op = m.captured(1);
    const auto group = op.section('/', 0, 0);
    struct Entry {
        const char *name, *args, *description;
    };
    static const Entry entries[] = {
        {"move-result", "dest", "Copy the result of the preceding invocation or filled array into dest."},
        {"move-exception", "dest", "Capture the exception at the start of a handler."},
        {"move", "dest, source", "Copy the source register into the destination."},
        {"const-string", "dest, string", "Load a string constant."},
        {"const-class", "dest, type", "Load the Class object for a type descriptor."},
        {"const-method", "dest, reference", "Load a method handle or method type constant."},
        {"const", "dest, literal", "Load the literal bits into the destination register."},
        {"return-void", "", "Return from a method with no result."},
        {"return", "value", "Return a value of the declared result type to the caller."},
        {"invoke-static", "{arguments}, method", "Call a static method. No receiver register is required."},
        {"invoke-direct", "{receiver, arguments}, method", "Call a constructor or private instance method."},
        {"invoke-super", "{receiver, arguments}, method", "Invoke the superclass implementation."},
        {"invoke-interface", "{receiver, arguments}, method", "Dispatch an interface method on the receiver."},
        {"invoke-virtual", "{receiver, arguments}, method",
         "Dispatch an instance method using the receiver's runtime type."},
        {"invoke-custom", "{arguments}, call site", "Invoke a dynamically linked call site."},
        {"invoke-polymorphic", "{receiver, arguments}, method, prototype",
         "Invoke a signature-polymorphic method."},
        {"sget", "dest, field", "Read a static field into dest."},
        {"sput", "value, field", "Write a register value to a static field."},
        {"iget", "dest, object, field", "Read an instance field from object."},
        {"iput", "value, object, field", "Write a register value to an instance field."},
        {"aget", "dest, array, index", "Read an array element at the given index."},
        {"aput", "value, array, index", "Store a value in an array element."},
        {"array-length", "dest, array", "Read the number of elements in the array."},
        {"new-instance", "dest, type", "Allocate an uninitialized object. Call its constructor before use."},
        {"new-array", "dest, length, type", "Allocate an array with the specified element count."},
        {"filled-new-array", "{values}, type", "Create an array. Read it with move-result-object."},
        {"fill-array-data", "array, :payload", "Copy primitive values from the data payload into the array."},
        {"check-cast", "object, type", "Check that the object can be cast to the requested type."},
        {"instance-of", "dest, object, type", "Set dest to 1 for a matching non-null object, otherwise 0."},
        {"goto", ":target", "Continue execution at the target label."},
        {"packed-switch", "value, :table", "Branch using a dense table of integer cases."},
        {"sparse-switch", "value, :table", "Branch using a sorted set of integer keys."},
        {"monitor-enter", "object", "Acquire the object's monitor."},
        {"monitor-exit", "object", "Release the object's monitor."},
        {"throw", "exception", "Throw the exception in the given register."},
        {"nop", "", "Perform no operation."}};
    QString args, help;
    for (const auto &entry : entries) {
        if (group == entry.name || group.startsWith(QString(entry.name) + "-")) {
            args = entry.args;
            help = entry.description;
            break;
        }
    }
    if (group.startsWith("if-")) {
        const bool zero = group.endsWith('z');
        static const QHash<QString, QString> cmp{{"eq", "=="}, {"ne", "!="}, {"lt", "<"},
                                                 {"le", "<="}, {"gt", ">"},  {"ge", ">="}};
        const auto test = cmp.value(group.mid(3, 2));
        if (test.isEmpty())
            return {};
        args = zero ? "a, :target" : "a, b, :target";
        help = "Branch to target when a " + test + (zero ? " 0 (or null for a reference)." : " b.");
    } else if (group.startsWith("cmp")) {
        args = "dest, a, b";
        help = "Compare the operands and write -1, 0 or 1 to dest.";
    } else if (group.contains("-to-") || group.startsWith("neg-") || group.startsWith("not-")) {
        args = "dest, source";
        help = "Apply the named conversion or unary operation to source.";
    } else if (help.isEmpty()) {
        static const QHash<QString, QString> operations{
            {"add", "+"}, {"sub", "-"}, {"mul", "*"},  {"div", "/"},  {"rem", "%"},    {"and", "&"},
            {"or", "|"},  {"xor", "^"}, {"shl", "<<"}, {"shr", ">>"}, {"ushr", ">>>"}, {"rsub", "-"}};
        auto name = group.section('-', 0, 0);
        if (!operations.contains(name))
            return {};
        bool two = op.endsWith("/2addr");
        args = two ? "a, b" : op.contains("/lit") || name == "rsub" ? "dest, a, literal" : "dest, a, b";
        help = name == "rsub" ? "dest = literal - a"
                              : QString(two ? "a" : "dest") + " = a " + operations[name] +
                                    (op.contains("/lit") ? " literal" : " b");
    }
    if (op.contains("-wide"))
        help += " A wide value occupies two consecutive registers.";
    if (op.endsWith("/range"))
        help += " Supply a contiguous register range.";
    return "<code><b>" + op + "</b> " + args.toHtmlEscaped() + "</code><br>" + help.toHtmlEscaped();
}

namespace {
QString prettyType(QString desc)
{
    static const QHash<QString, QString> primitives{{"V", "void"},  {"I", "int"},    {"Z", "boolean"},
                                                    {"B", "byte"},  {"C", "char"},   {"J", "long"},
                                                    {"F", "float"}, {"D", "double"}, {"S", "short"}};
    int dims = 0;
    while (desc.startsWith('[')) {
        desc.remove(0, 1);
        ++dims;
    }
    auto name = primitives.value(desc);
    if (desc.startsWith('L') && desc.endsWith(';'))
        name = desc.mid(1, desc.size() - 2).section('/', -1).section('$', -1);
    return name.isEmpty() ? QString() : name + QString("[]").repeated(dims);
}

QStringList arguments(const QString &signature)
{
    static const QRegularExpression arg(R"(\[*(?:L[^;]+;|[IZBCJFDS]))");
    QStringList types;
    const auto params = signature.section('(', 1).section(')', 0, 0);
    for (auto i = arg.globalMatch(params); i.hasNext();)
        types << prettyType(i.next().captured());
    return types;
}

struct Registers {
    QMap<QString, QString> types, names;
    QString returned;
    int start = -1;
    bool active = false;

    QString label(const QString &reg) const
    {
        auto display = types.value(reg);
        if (names.contains(reg))
            display += " " + names.value(reg);
        return display.trimmed();
    }

    QString accept(QString text, int row)
    {
        static const QRegularExpression param(R"re(^\.(param|local)\s+([pv]\d+),\s*"([^"]+)"(?::(\S+))?)re");
        static const QRegularExpression dest(R"(^([\w/-]+)\s+([vp]\d+)(?=,|\s|$))");
        text = text.trimmed();
        if (text.startsWith(".method ")) {
            active = true;
            start = row;
            types.clear();
            names.clear();
            returned.clear();
            const auto header = Smali::maskLiterals(text).simplified();
            int p = 0;
            if (!header.contains(" static ")) {
                types["p0"] = "this";
                ++p;
            }
            const auto args = arguments(header);
            for (const auto &type : args) {
                types["p" + QString::number(p)] = type;
                p += type == "long" || type == "double" ? 2 : 1;
            }
            return {};
        }
        if (text.startsWith(".end method"))
            active = false;
        if (!active || text.isEmpty() || text.startsWith('#'))
            return {};
        if (text.startsWith('.')) {
            const auto m = param.match(text);
            if (m.hasMatch()) {
                const auto reg = m.captured(2);
                names[reg] = m.captured(3);
                if (m.hasCaptured(4))
                    types[reg] = prettyType(m.captured(4));
                if (m.captured(1) == "param")
                    return {};
                return reg + " · " + label(reg);
            }
            if (text.startsWith(".end local "))
                names.remove(text.section(' ', 2, 2));
            return {};
        }
        if (text.startsWith(':')) {
            // No inference across joins without a known incoming register state.
            types.clear();
            names.clear();
            returned.clear();
            return {};
        }
        auto code = Smali::maskLiterals(text).trimmed();
        auto previous = returned;
        returned.clear();
        if (code.startsWith("invoke-")) {
            returned = prettyType(code.section(')', -1));
            return {};
        }
        if (code.startsWith("filled-new-array")) {
            returned = prettyType(code.section(',', -1).trimmed());
            return {};
        }
        auto m = dest.match(code);
        if (!m.hasMatch())
            return {};
        auto op = m.captured(1), reg = m.captured(2);
        if (op.startsWith("if-") || op.startsWith("return") || op.contains("put") || op.startsWith("monitor") ||
            op.endsWith("switch") || op == "throw" || op == "fill-array-data")
            return {};
        QString value;
        if (op.startsWith("const-string"))
            value = "String";
        else if (op == "const-class")
            value = "Class";
        else if (op.startsWith("move-result"))
            value = previous;
        else if (op.startsWith("move"))
            value = types.value(code.section(',', 1, 1).trimmed());
        else if (op == "check-cast" || op == "new-instance" || op == "new-array")
            value = prettyType(code.section(',', -1).trimmed());
        else if (op.startsWith("iget") || op.startsWith("sget"))
            value = prettyType(code.section(':', -1));
        else if (op == "instance-of")
            value = "boolean";
        else if (op == "array-length" || op.startsWith("cmp"))
            value = "int";
        else if (op.startsWith("const"))
            value = op.contains("wide") ? "64-bit constant" : "constant";
        else if (op.startsWith("aget")) {
            auto array = types.value(code.section(',', 1, 1).trimmed());
            if (array.endsWith("[]"))
                value = array.chopped(2);
        } else {
            auto type = op.section('/', 0, 0).section('-', -1);
            if (QStringList{"int", "long", "float", "double", "short", "char", "byte"}.contains(type))
                value = type;
        }
        types.remove(reg);
        if (value.isEmpty() || value == "void")
            return {};
        types.insert(reg, value);
        if (op.startsWith("const") && !op.startsWith("const-string"))
            return {};
        return reg + " · " + label(reg);
    }
};
} // namespace

QMap<int, QString> registerHints(const QStringList &lines)
{
    QMap<int, QString> hints;
    Registers state;
    for (int i = 0; i < lines.size(); ++i) {
        auto text = state.accept(lines[i], i);
        if (!text.isEmpty())
            hints[i] = text;
        if (state.active &&
            (lines[i].trimmed().startsWith(".method ") || lines[i].trimmed().startsWith(".param "))) {
            QStringList parameters;
            for (auto it = state.types.cbegin(); it != state.types.cend(); ++it)
                if (it.key().startsWith('p'))
                    parameters << it.key() + " " + state.label(it.key());
            if (!parameters.isEmpty())
                hints[state.start] = parameters.join(", ");
        }
    }
    return hints;
}

QString registerHelp(const QStringList &lines, int row, int column)
{
    if (row < 0 || row >= lines.size())
        return {};
    static const QRegularExpression reg(R"(\b[vp]\d+\b)");
    const auto code = Smali::maskLiterals(lines[row]);
    for (auto it = reg.globalMatch(code); it.hasNext();) {
        auto token = it.next();
        if (column < token.capturedStart() || column >= token.capturedEnd())
            continue;
        int start = row;
        while (start > 0 && !lines[start].trimmed().startsWith(".method "))
            --start;
        Registers state;
        const auto name = token.captured();
        for (int i = start; i < row; ++i)
            state.accept(lines[i], i);
        const auto before = state.label(name);
        auto hint = state.accept(lines[row], row);
        auto value = hint.startsWith(name + " ") ? state.label(name) : before;
        if (state.active && !value.isEmpty())
            return "<b>" + name + "</b> · " + value.toHtmlEscaped();
    }
    return {};
}

int counterpart(const QString &smali, const QString &java, int line, bool toJava)
{
    QMap<int, QString> bytecode, source;
    int n = 0;
    QString cls;
    for (const auto &text : smali.split('\n')) {
        ++n;
        if (text.trimmed().startsWith(".end method"))
            bytecode[n + 1] = QString();
        if (text.trimmed().startsWith(".class "))
            cls = prettyType(Smali::declarationName(text, {}));
        if (!text.trimmed().startsWith(".method "))
            continue;
        auto signature = Smali::declarationName(text, "Lowner;").section("->", 1);
        if (signature.isEmpty())
            continue;
        auto name = signature.section('(', 0, 0);
        if (name == "<init>")
            name = cls;
        bytecode[n] = name + "(" + arguments(signature).join(',') + ")";
    }
    static const QRegularExpression method(
        R"(^\s*(?:[\w.$\[\]<>?,]+\s+)*([\w$]+)\s*\(([^()]*)\)\s*(?:throws\s+[\w., ]+)?\s*\{)");
    static const QRegularExpression generic("<[^<>]+>");
    n = 0;
    int depth = 0, methodDepth = -1;
    bool comment = false;
    for (auto text : java.split('\n')) {
        ++n;
        text = javaCode(text, comment);
        const auto before = depth;
        depth += text.count('{') - text.count('}');
        if (methodDepth >= 0) {
            if (depth <= methodDepth) {
                source[n + 1] = QString();
                methodDepth = -1;
            }
            continue;
        }
        const auto match = method.match(text);
        if (!match.hasMatch())
            continue;
        if (depth > before)
            methodDepth = before;
        else
            source[n + 1] = QString();
        auto params = match.captured(2);
        while (params.contains(generic))
            params.remove(generic);
        QStringList types;
        for (auto arg : params.split(',', Qt::SkipEmptyParts)) {
            auto type = arg.simplified().section(' ', -2, -2).replace("...", "[]");
            types << type.section('.', -1).section('$', -1);
        }
        source[n] = match.captured(1) + "(" + types.join(',') + ")";
    }
    const auto &from = toJava ? bytecode : source;
    const auto &dest = toJava ? source : bytecode;
    auto current = from.upperBound(line);
    if (current == from.begin())
        return 1;
    const auto key = (--current).value();
    if (key.isEmpty())
        return 1;
    const auto matches = dest.keys(key);
    return matches.size() == 1 && from.keys(key).size() == 1 ? matches.first() : 1;
}

bool rename(const QString &root, const QString &symbol, const QString &name, Application::Plan &plan,
            Hits &preview, QString &error)
{
    plan = {};
    preview = {};
    static const QRegularExpression valid(R"(^[A-Za-z_$][A-Za-z0-9_$]*$)");
    if (!valid.match(name).hasMatch() || !symbol.contains("->")) {
        error = QObject::tr("Select a field or method and enter a valid identifier.");
        return false;
    }
    Application::Project project;
    project.root = QFileInfo(root).canonicalFilePath();
    if (project.root.isEmpty()) {
        error = QObject::tr("Open the project first.");
        return false;
    }
    const auto index = Smali::overview(project.root, {}).result();
    if (QThread::currentThread()->isInterruptionRequested())
        return false;
    const auto target = index.resolve(symbol);
    const auto declaration = index.definitions.value(target);
    auto flags = declaration.lineText.left(declaration.matchStart).simplified().split(' ');
    const QString signature = target.section("->", 1);
    const QString old = signature.section('(', 0, 0).section(':', 0, 0);
    if (old.isEmpty() || old.startsWith('<') || !flags.contains("private") || flags.contains("native")) {
        error = QObject::tr(
            "Only private fields and private, non-native methods can be renamed. Constructors are excluded.");
        return false;
    }
    const QString owner = target.section("->", 0, 0);
    const auto replacement = owner + "->" + name + signature.mid(old.size());
    if (index.types.count(owner) != 1 || index.members.values(owner).count(signature) != 1) {
        error = QObject::tr("The declaration is ambiguous. Check for duplicate classes and members.");
        return false;
    }
    if (name == old || index.definitions.contains(index.resolve(replacement)) ||
        index.rawCounts.contains(replacement)) {
        error = QObject::tr("That name is already in use for this signature.");
        return false;
    }
    for (auto it = index.definitions.cbegin(); it != index.definitions.cend(); ++it) {
        if (it.key().endsWith("->" + name + signature.mid(old.size())) &&
            index.lineage(it.key().section("->", 0, 0)).contains(owner)) {
            error = QObject::tr("A subclass already defines this member.");
            return false;
        }
    }

    preview.rows = Smali::search(project.root, {}, target, Smali::Lookup::References, index).result();
    if (preview.rows.size() != index.counts.value(target)) {
        error = QObject::tr("The reference count changed during the scan. Try again.");
        return false;
    }
    preview.rows.prepend(declaration);
    QMap<QString, QList<SearchMatch>> changes;
    for (const auto &hit : std::as_const(preview.rows)) {
        const auto path = QDir(project.root).relativeFilePath(hit.filePath);
        changes[path].append(hit);
        preview.descriptions << QString("%1:%2    %3").arg(path).arg(hit.lineNumber).arg(hit.lineText.trimmed());
    }
    plan.root = project.root;
    for (auto it = changes.begin(); it != changes.end(); ++it) {
        QByteArray bytes;
        if (!Application::read(project.root, it.key(), bytes, error))
            return false;
        project.originals[it.key()] = bytes;
        auto lines = QString::fromUtf8(bytes).split('\n');
        if (lines.join('\n').toUtf8() != (bytes.startsWith("\xef\xbb\xbf") ? bytes.mid(3) : bytes)) {
            error = QObject::tr("Cannot rename in a file with invalid UTF-8.");
            return false;
        }
        std::sort(it->begin(), it->end(), [](const SearchMatch &a, const SearchMatch &b) {
            return a.lineNumber != b.lineNumber ? a.lineNumber > b.lineNumber : a.matchStart > b.matchStart;
        });
        int previous = 0;
        for (const auto &hit : std::as_const(it.value())) {
            const auto current = lines.value(hit.lineNumber - 1);
            if ((previous != hit.lineNumber && current != hit.lineText && current != hit.lineText + '\r') ||
                current.mid(hit.matchStart, signature.size()) != signature) {
                error = QObject::tr("Source changed during the scan. Review the file and try again.");
                return false;
            }
            lines[hit.lineNumber - 1].replace(hit.matchStart, old.size(), name);
            previous = hit.lineNumber;
        }
        if (!Application::stage(project, plan, it.key(), lines.join('\n').toUtf8(), error))
            return false;
    }
    return true;
}
} // namespace Insight
