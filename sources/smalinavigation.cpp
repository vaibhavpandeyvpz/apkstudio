#include "smalinavigation.h"
#include <QDir>
#include <QFile>
#include <QPromise>
#include <QRegularExpression>
#include <QTextStream>
#include <QSet>
#include <algorithm>
#include <QThreadPool>

namespace {
// Mask literal text and comments without moving any UTF-16 cursor offsets.
QString codeOnly(QString line)
{
    QChar quote;
    bool escaped = false;
    for (int i = 0; i < line.size(); ++i) {
        auto &ch = line[i];
        if (!quote.isNull()) {
            if (!escaped && ch == quote) {
                quote = QChar();
            }
            escaped = !escaped && ch == '\\';
            ch = ' ';
        } else if (ch == '#') {
            line.truncate(i);
            break;
        } else if (ch == '"' || ch == '\'') {
            quote = ch;
            ch = ' ';
        }
    }
    return line;
}

const QString typePattern = R"(L[^\s;:(),{}\[\]="#]+;)";
const QString memberPattern = R"([^\s;:(),{}=]+(?:\([^\s()]*\)|:)\[*(?:[VZBSCIJFD]|)" + typePattern + ")";

struct Token {
    QString name;
    int start = 0;
    int length = 0;

    bool contains(int column) const {
        return length > 0 && column >= start && column < start + length;
    }
};

Token declaration(const QString &code, QString &owner)
{
    static const QRegularExpression pattern(
        QString(R"(^\s*\.(class|method|field)\s+(?:[\w-]+\s+)*(%1|%2)(?=\s|=|$))").arg(typePattern, memberPattern));
    const auto match = pattern.match(code);
    if (!match.hasMatch()) {
        return {};
    }
    const QString value = match.captured(2);
    const bool isClass = match.captured(1) == "class";
    if (isClass) {
        owner = value;
    }
    return {isClass ? owner : owner + "->" + value, int(match.capturedStart(2)), int(value.size())};
}

// A member and its owner are separate navigation targets. Keep scanning for
// object types inside parameter lists, array descriptors and return types.
QList<Token> references(const QString &code)
{
    static const QRegularExpression type(typePattern);
    static const QRegularExpression member("->(" + memberPattern + ")");
    QList<Token> tokens;
    auto matches = type.globalMatch(code);
    while (matches.hasNext()) {
        const auto match = matches.next();
        tokens.append({match.captured(), int(match.capturedStart()), int(match.capturedLength())});
        const auto tail = member.match(code, match.capturedEnd(), QRegularExpression::NormalMatch,
                                       QRegularExpression::AnchorAtOffsetMatchOption);
        if (tail.hasMatch()) {
            tokens.append({match.captured() + tail.captured(), int(tail.capturedStart(1)), int(tail.capturedLength(1))});
        }
    }
    return tokens;
}

template<typename Result, typename Visitor>
void visitProject(const QString &root, const QHash<QString, QString> &buffers, const QString &filename,
                  const QPromise<Result> &task, Visitor visit)
{
    QStringList directories{root};
    while (!directories.isEmpty() && !task.isCanceled()) {
        const QDir dir(directories.takeLast());
        const auto entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        for (const auto &entry : entries) {
            if (task.isCanceled()) {
                break;
            }
            if (entry.isJunction()) {
                continue;
            }
            const QString path = entry.absoluteFilePath();
            if (entry.isDir()) {
                directories.append(path);
                continue;
            }
            if (entry.suffix().compare("smali", Qt::CaseInsensitive) != 0) {
                continue;
            }
            // Decoded class files use the simple class name. Always inspect open
            // buffers too, since a declaration may have changed in the editor.
            if (!filename.isEmpty() && !buffers.contains(path)
                    && entry.fileName().compare(filename, Qt::CaseInsensitive) != 0) {
                continue;
            }
            QFile file(path);
            QString buffer;
            QTextStream input;
            if (buffers.contains(path)) {
                buffer = buffers.value(path);
                input.setString(&buffer, QIODevice::ReadOnly);
            } else if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
                input.setDevice(&file);
                input.setEncoding(QStringConverter::Utf8);
            } else {
                continue;
            }
            visit(path, input);
        }
    }
}
}

QString Smali::maskLiterals(const QString &line) { return codeOnly(line); }

QString Smali::declarationName(const QString &line, QString owner)
{
    return declaration(codeOnly(line), owner).name;
}

static bool hasFlag(const SearchMatch &declaration, const QString &flag)
{
    static const QRegularExpression space(R"(\s+)");
    return declaration.lineText.left(declaration.matchStart).split(space).contains(flag);
}

QStringList Smali::Overview::lineage(const QString &type) const
{
    // Resolve along the class chain first, then visit implemented interfaces.
    QStringList result, interfaces;
    QSet<QString> visited;
    auto current = type;
    while (!current.isEmpty() && !visited.contains(current)) {
        visited.insert(current);
        result.append(current);
        const auto base = superclasses.value(current);
        for (const auto &parent : parents.values(current)) {
            if (parent != base) {
                interfaces << parent;
            }
        }
        current = base;
    }
    while (!interfaces.isEmpty()) {
        const auto next = interfaces.takeFirst();
        if (!visited.contains(next)) {
            result << next;
            visited.insert(next);
            interfaces << parents.values(next);
        }
    }
    return result;
}

QString Smali::Overview::resolve(const QString &symbol) const
{
    const auto arrow = symbol.indexOf("->");
    if (arrow < 0 || definitions.contains(symbol) || symbol.mid(arrow + 2).startsWith('<')) {
        return symbol;
    }
    const auto type = symbol.left(arrow);
    if (!parents.contains(type)) {
        return symbol;
    }
    for (const auto &base : lineage(type)) {
        const auto candidate = base + symbol.mid(arrow);
        auto it = definitions.constFind(candidate);
        if (it != definitions.cend() && !hasFlag(*it, "private")
                && !(candidate.contains('(') && hasFlag(*it, "static") && hasFlag(definitions.value(base), "interface"))) {
            return candidate;
        }
    }
    return symbol;
}

QStringList Smali::Overview::completions(const QString &prefix, const QString &instruction) const
{
    const auto arrow = prefix.indexOf("->");
    QStringList suggestions;
    if (arrow < 0) {
        if (prefix.startsWith('L')) {
            auto it = std::lower_bound(types.cbegin(), types.cend(), prefix);
            while (it != types.cend() && it->startsWith(prefix)) {
                suggestions << *it++;
            }
        }
        return suggestions;
    }
    const auto type = prefix.left(arrow);
    const bool invoke = instruction.startsWith("invoke-");
    const bool field = instruction.startsWith("iget") || instruction.startsWith("iput")
        || instruction.startsWith("sget") || instruction.startsWith("sput");
    const bool wantStatic = instruction.startsWith("invoke-static") || instruction.startsWith('s');
    QSet<QString> seen;
    for (const auto &base : lineage(type)) {
        for (const auto &member : members.values(base)) {
            const auto suggestion = type + "->" + member;
            if (!suggestion.startsWith(prefix) || seen.contains(member)
                    || (invoke && !member.contains('(')) || (field && !member.contains(':'))) {
                continue;
            }
            const auto key = base + "->" + member;
            if (base != type && resolve(suggestion) != key) {
                continue;
            }
            seen.insert(member);
            if ((invoke || field) && wantStatic != hasFlag(definitions.value(key), "static")) {
                continue;
            }
            if (member.startsWith("<clinit>") || (invoke && member.startsWith("<init>") && !instruction.startsWith("invoke-direct"))) {
                continue;
            }
            suggestions << suggestion;
        }
    }
    return suggestions;
}

QStringList Smali::Overview::implementations(const QString &symbol) const
{
    const auto target = resolve(symbol);
    const auto method = definitions.value(target);
    if (hasFlag(method, "final") || hasFlag(method, "private") || hasFlag(method, "static")) {
        return {};
    }
    const auto type = symbol.section("->", 0, 0);
    const auto suffix = symbol.mid(type.size());
    QSet<QString> visited{type}, matches;
    auto queue = children.values(type);
    while (!queue.isEmpty()) {
        const auto child = queue.takeFirst();
        if (visited.contains(child)) {
            continue;
        }
        visited.insert(child);
        queue << children.values(child);
        const auto candidate = resolve(child + suffix);
        const auto declaration = definitions.constFind(candidate);
        if (candidate != target && declaration != definitions.cend() && !hasFlag(*declaration, "abstract")
                && !hasFlag(*declaration, "private") && !hasFlag(*declaration, "static")) {
            matches.insert(candidate);
        }
    }
    auto names = matches.values();
    names.sort();
    return names;
}

namespace {
template<typename Result>
Smali::Overview readOverview(const QString &root, const QHash<QString, QString> &buffers,
                             const Smali::Overview &previous, const QPromise<Result> &task)
{
    using Smali::Overview;
    Overview data;
    const auto scan = [&](const QString &path, QTextStream &input, bool remove) {
        QString owner;
        int number = 0;
        while (!input.atEnd() && !task.isCanceled()) {
            const QString line = input.readLine();
            ++number;
            if (!line.contains(';') && !line.contains(".method") && !line.contains(".field")) {
                continue;
            }
            const auto code = codeOnly(line);
            const auto token = declaration(code, owner);
            if (token.length && !owner.isEmpty()) {
                if (remove) {
                    data.definitions.remove(token.name);
                    data.members.remove(owner, token.name.mid(owner.size() + 2));
                } else {
                    data.definitions.insert(token.name, {path, number, line, token.start, token.length});
                    if (token.name == owner) {
                        data.owners.insert(path, owner);
                    } else {
                        data.members.insert(owner, token.name.mid(owner.size() + 2));
                    }
                }
            }
            const auto trimmed = QStringView(code).trimmed();
            const bool parent = trimmed.startsWith(u".super ") || trimmed.startsWith(u".implements ")
                || trimmed.startsWith(u".super\t") || trimmed.startsWith(u".implements\t");
            for (const auto &ref : references(code)) {
                if (token.length && ref.start == token.start) {
                    continue;
                }
                if (remove) {
                    if (--data.rawCounts[ref.name] <= 0) {
                        data.rawCounts.remove(ref.name);
                    }
                    if (parent) {
                        if (trimmed.startsWith(u".super")) {
                            data.superclasses.remove(owner);
                        }
                        data.parents.remove(owner, ref.name);
                        data.children.remove(ref.name, owner);
                    }
                    continue;
                }
                ++data.rawCounts[ref.name];
                if (parent && !owner.isEmpty() && !data.parents.contains(owner, ref.name)) {
                    if (trimmed.startsWith(u".super")) {
                        data.superclasses.insert(owner, ref.name);
                    }
                    data.parents.insert(owner, ref.name);
                    data.children.insert(ref.name, owner);
                }
            }
        }
    };
    // Keep text only for open editors. After typing, subtract the previous
    // contributions of changed buffers before adding their new declarations.
    bool incremental = previous.root == root;
    QStringList changed;
    for (auto it = buffers.cbegin(); incremental && it != buffers.cend(); ++it) {
        if (!previous.openSources.contains(it.key())) {
            incremental = false;
        } else if (previous.openSources.value(it.key()) != it.value()) {
            changed << it.key();
        }
    }
    if (incremental) {
        data = previous;
        for (bool remove : {true, false}) {
            for (const auto &path : changed) {
                if (remove) {
                    data.owners.remove(path);
                }
                auto source = (remove ? previous.openSources : buffers).value(path);
                QTextStream input(&source, QIODevice::ReadOnly);
                scan(path, input, remove);
            }
        }
    } else {
        data.root = root;
        visitProject(root, buffers, {}, task, [&](const QString &path, QTextStream &input) {
            scan(path, input, false);
        });
    }
    data.openSources = buffers;
    if (!task.isCanceled()) {
        data.types = data.owners.values();
        data.types.sort();
        data.counts.clear();
        for (auto it = data.rawCounts.cbegin(); it != data.rawCounts.cend() && !task.isCanceled(); ++it) {
            data.counts[data.resolve(it.key())] += it.value();
        }
    }
    return data;
}
}

QFuture<Smali::Overview> Smali::overview(const QString &root, const QHash<QString, QString> &buffers,
                                         const Overview &previous)
{
    QPromise<Overview> promise;
    promise.start();
    auto future = promise.future();
    QThreadPool::globalInstance()->start([root, buffers, previous, task = std::move(promise)]() mutable {
        auto data = readOverview(root, buffers, previous, task);
        if (!task.isCanceled()) {
            task.addResult(std::move(data));
        }
        task.finish();
    });
    return future;
}

QString Smali::symbolAt(const QString &source, int line, int column)
{
    QString buffer = source;
    QTextStream input(&buffer, QIODevice::ReadOnly);
    QString owner;
    for (int number = 1; !input.atEnd() && number <= line; ++number) {
        const QString text = input.readLine();
        if (number != line) {
            if (owner.isEmpty() && text.contains(".class")) {
                declaration(codeOnly(text), owner);
            }
            continue;
        }
        const QString code = codeOnly(text);
        const auto declared = declaration(code, owner);
        if (column == text.size() && column > 0) {
            --column;
        }
        // Prefer the most specific type under the cursor over its enclosing signature.
        const auto tokens = references(code);
        for (auto it = tokens.crbegin(); it != tokens.crend(); ++it) {
            if (it->contains(column)) {
                return it->name;
            }
        }
        if (!owner.isEmpty() && declared.contains(column)) {
            return declared.name;
        }
    }
    return {};
}

QList<SearchMatch> Smali::symbols(const QString &path, const QString &source)
{
    QList<SearchMatch> matches;
    QString buffer = source;
    QTextStream input(&buffer, QIODevice::ReadOnly);
    QString owner;
    int number = 0;
    while (!input.atEnd()) {
        const QString line = input.readLine();
        ++number;
        if (!line.trimmed().startsWith('.')) {
            continue;
        }
        const auto token = declaration(codeOnly(line), owner);
        if (token.length) {
            matches.append({path, number, line, token.start, token.length});
        }
    }
    return matches;
}

QFuture<QList<SearchMatch>> Smali::search(const QString &root, const QHash<QString, QString> &buffers,
                                         const QString &symbol, Lookup lookup, const Overview &data)
{
    QPromise<QList<SearchMatch>> promise;
    promise.start();
    auto future = promise.future();
    QThreadPool::globalInstance()->start([=, task = std::move(promise)]() mutable {
        QList<SearchMatch> matches;
        const bool member = symbol.contains("->");
        Overview index;
        if (data.root == root) {
            index = data;
        } else if (member) {
            index = readOverview(root, buffers, {}, task);
        }
        const auto target = index.resolve(symbol);
        if (lookup == Lookup::Definition && index.root == root && index.definitions.contains(target)) {
            matches.append(index.definitions.value(target));
            task.addResult(std::move(matches));
            task.finish();
            return;
        }
        const auto needle = member ? symbol.section("->", 1) : symbol;
        const QString owner = target.section("->", 0, 0);
        const QString filename = owner.mid(1, owner.size() - 2).section('/', -1) + ".smali";
        visitProject(root, buffers, lookup == Lookup::Definition && !member ? filename : QString(), task,
                     [&](const QString &path, QTextStream &input) {
            QString className;
            int number = 0;
            while (!input.atEnd() && !task.isCanceled()) {
                const QString line = input.readLine();
                ++number;
                if (lookup == Smali::Lookup::Definition) {
                    if (!line.trimmed().startsWith('.')) {
                        continue;
                    }
                    const auto token = declaration(codeOnly(line), className);
                    if (token.name == target) {
                        matches.append({path, number, line, token.start, token.length});
                        break;
                    }
                } else if (line.contains(needle)) {
                    const auto code = codeOnly(line);
                    const auto declared = declaration(code, className);
                    for (const auto &token : references(code)) {
                        if ((!declared.length || token.start != declared.start)
                                && (member ? index.resolve(token.name) : token.name) == target) {
                            matches.append({path, number, line, token.start, token.length});
                        }
                    }
                }
            }
        });
        task.addResult(std::move(matches));
        task.finish();
    });
    return future;
}

QString Smali::methodAt(const QString &source, int line, int column)
{
    const auto symbol = symbolAt(source, line, column);
    if (symbol.contains('(')) {
        return symbol;
    }
    QString buffer = source;
    QTextStream input(&buffer, QIODevice::ReadOnly);
    QString owner, method;
    for (int i = 1; i <= line && !input.atEnd(); ++i) {
        const auto text = input.readLine().trimmed();
        if (text.startsWith(".method") || text.startsWith(".class")) {
            const auto token = declaration(codeOnly(text), owner);
            if (text.startsWith(".method")) {
                method = token.name;
            }
        } else if (text.startsWith(".end method") && i < line) {
            method.clear();
        }
    }
    return method;
}

QFuture<Smali::CallGraph> Smali::callGraph(const QString &root, const QHash<QString, QString> &buffers,
                                           const Overview &data)
{
    QPromise<CallGraph> promise;
    promise.start();
    auto future = promise.future();
    QThreadPool::globalInstance()->start([root, buffers, data, task = std::move(promise)]() mutable {
        CallGraph graph;
        graph.data = data.root == root ? data : readOverview(root, buffers, {}, task);
        visitProject(root, buffers, {}, task, [&](const QString &path, QTextStream &input) {
            int number = 0;
            QString owner, caller;
            while (!input.atEnd() && !task.isCanceled()) {
                const auto line = input.readLine();
                const auto text = QStringView(line).trimmed();
                ++number;
                if (text.startsWith(u".class")) {
                    declaration(codeOnly(line), owner);
                } else if (text.startsWith(u".method")) {
                    caller = declaration(codeOnly(line), owner).name;
                } else if (text.startsWith(u".end method")) {
                    caller.clear();
                } else if (!caller.isEmpty() && text.startsWith(u"invoke-")) {
                    for (const auto &token : references(codeOnly(line))) {
                        if (!token.name.contains('(')) {
                            continue;
                        }
                        const int id = graph.sites.size();
                        const auto target = graph.data.resolve(token.name);
                        const bool dispatch = text.startsWith(u"invoke-virtual") || text.startsWith(u"invoke-interface");
                        graph.sites.append({caller, target, {path, number, line, token.start, token.length},
                                            dispatch ? token.name : QString()});
                        graph.incoming.insert(target, id);
                        if (dispatch) {
                            graph.virtualSites.insert(token.name, id);
                        }
                        graph.outgoing.insert(caller, id);
                        break;
                    }
                }
            }
        });
        // Store possible dispatch targets once per descriptor, not once per call site.
        for (const auto &symbol : graph.virtualSites.uniqueKeys()) {
            if (task.isCanceled()) {
                break;
            }
            for (const auto &target : graph.data.implementations(symbol)) {
                graph.overrides.insert(symbol, target);
                graph.overriddenBy.insert(target, symbol);
            }
        }
        task.addResult(std::move(graph));
        task.finish();
    });
    return future;
}

QList<Smali::CallGraph::Edge> Smali::CallGraph::edges(const QString &method, bool callers) const
{
    QList<Edge> result;
    for (const int id : (callers ? incoming : outgoing).values(method)) {
        const auto &call = sites.at(id);
        result.append({id, callers ? call.caller : call.callee, false});
        if (!callers && !call.virtualTarget.isEmpty()) {
            for (const auto &target : overrides.values(call.virtualTarget)) {
                result.append({id, target, true});
            }
        }
    }
    if (callers) {
        for (const auto &base : overriddenBy.values(method)) {
            for (const auto id : virtualSites.values(base)) {
                result.append({id, sites.at(id).caller, true});
            }
        }
    }
    std::sort(result.begin(), result.end(), [](const Edge &a, const Edge &b) {
        if (a.site != b.site) {
            return a.site < b.site;
        }
        return a.possible != b.possible ? !a.possible : a.method < b.method;
    });
    return result;
}

QString Smali::completionPrefix(const QString &line)
{
    const QString code = codeOnly(line);
    if (code.size() != line.size() || (!line.isEmpty() && code.back() != line.back())) {
        return {};
    }
    static const QRegularExpression word(R"([^\s,{}()=]+$)");
    const auto prefix = word.match(code).captured();
    // Complete the type portion of a field or an array descriptor.
    static const QRegularExpression descriptor(R"((?:\[|:)(L[^\s;]*$))");
    const auto part = descriptor.match(prefix);
    return part.hasMatch() && !prefix.startsWith(':') ? part.captured(1) : prefix;
}

namespace {
// DEX argument counts are register words. Arrays are references even if
// their elements are wide primitives.
int argumentWords(const QString &signature, bool isStatic)
{
    int words = isStatic ? 0 : 1;
    const auto parameters = signature.section('(', 1).section(')', 0, 0);
    static const QRegularExpression type(R"(\[*(?:L[^;]+;|[ZBSCIJFD]))");
    auto it = type.globalMatch(parameters);
    while (it.hasNext()) {
        const auto descriptor = it.next().captured();
        words += descriptor == "J" || descriptor == "D" ? 2 : 1;
    }
    return words;
}

QString valueSuffix(const QString &type)
{
    if (type.startsWith('L') || type.startsWith('[')) {
        return "-object";
    }
    if (type == "J" || type == "D") {
        return "-wide";
    }
    return type == "V" ? "-void" : "";
}

struct MethodChecks {
    int parameters = 0;
    int total = -1;
    QString returns;
    bool noBody = false;
    QString pendingResult;

    void instruction(const QString &text, const SearchMatch &location, const Smali::Overview &data,
                     QList<Smali::Diagnostic> &issues)
    {
        const auto fail = [&](const QString &message) { issues.append({location, message}); };
        const auto op = text.simplified().section(' ', 0, 0);
        const bool invoke = op.startsWith("invoke-");
        if (op.startsWith("move-result")) {
            if (pendingResult.isEmpty() || pendingResult == "V") {
                fail(QObject::tr("No result is available from the previous instruction"));
            } else if (pendingResult != "?" && op != "move-result" + valueSuffix(pendingResult)) {
                fail(QObject::tr("Expected %1 for result type %2")
                     .arg("move-result" + valueSuffix(pendingResult), pendingResult));
            }
        }
        pendingResult.clear();
        if (invoke) {
            pendingResult = "?";
        } else if (op.startsWith("filled-new-array")) {
            pendingResult = "[";
        }
        if (op.startsWith("return") && !returns.isEmpty() && op != "return" + valueSuffix(returns)) {
            fail(QObject::tr("Expected %1 for return type %2").arg("return" + valueSuffix(returns), returns));
        }
        // Restrict register parsing to operands. Descriptors, names and branch
        // labels may themselves contain text such as v123.
        const auto operands = text.mid(op.size()).trimmed().section('}', 0, 0).section(':', 0, 0);
        static const QRegularExpression reg(R"((?:^|[\s,{.])([vp])(\d+)(?=$|[\s,.]))");
        auto registers = reg.globalMatch(operands);
        QList<int> args;
        while (registers.hasNext()) {
            const auto match = registers.next();
            const bool parameter = match.captured(1) == "p";
            bool ok = false;
            const int index = match.captured(2).toInt(&ok);
            const bool wide = op == "return-wide" || op == "move-wide" || op == "move-wide/from16"
                || op == "move-wide/16" || op == "move-result-wide" || op.startsWith("const-wide");
            const int limit = parameter ? parameters : total;
            if (!ok || index >= 65535 || (limit >= 0 && index >= limit - int(wide))) {
                fail(QObject::tr("Register %1%2 is outside the method's register range")
                     .arg(match.captured(1), match.captured(2)));
                return;
            }
            args << (parameter && total >= 0 ? total - parameters + index : index);
        }
        const bool field = op.startsWith("iget") || op.startsWith("iput") || op.startsWith("sget") || op.startsWith("sput");
        if ((!invoke && !field) || op.startsWith("invoke-custom") || op.startsWith("invoke-polymorphic")) {
            return;
        }
        for (const auto &token : references(text)) {
            if (!token.name.contains("->")) {
                continue;
            }
            const bool isStatic = op.startsWith("invoke-static") || op.startsWith('s');
            const auto resolved = data.resolve(token.name);
            const auto declaration = data.definitions.constFind(resolved);
            if (declaration != data.definitions.cend() && hasFlag(*declaration, "static") != isStatic) {
                fail(QObject::tr("%1 requires a %2 member").arg(op, isStatic ? QObject::tr("static") : QObject::tr("non-static")));
            }
            if (invoke && token.name.contains('(')) {
                pendingResult = token.name.section(')', -1);
                const auto expected = argumentWords(token.name, isStatic);
                int actual = args.size();
                if (op.endsWith("/range") && args.size() == 2) {
                    actual = args.last() - args.first() + 1;
                }
                if (actual != expected) {
                    fail(QObject::tr("Invocation expects %1 register words, found %2").arg(expected).arg(actual));
                } else if (!op.endsWith("/range") && actual > 5) {
                    fail(QObject::tr("Use a range invocation for more than five register words"));
                }
            } else if (field) {
                const auto type = token.name.section(':', -1);
                QString suffix = valueSuffix(type);
                if (type == "Z") {
                    suffix = "-boolean";
                } else if (type == "B") {
                    suffix = "-byte";
                } else if (type == "C") {
                    suffix = "-char";
                } else if (type == "S") {
                    suffix = "-short";
                }
                if (op != op.left(4) + suffix) {
                    fail(QObject::tr("Expected %1 for field type %2").arg(op.left(4) + suffix, type));
                }
            }
            break;
        }
    }
};
}

Smali::Analysis Smali::analyze(const QString &path, const QString &source, const Overview &data)
{
    static const QStringList keywords = QString(
        ".class .super .source .implements .method .field .annotation .subannotation .enum "
        ".locals .registers .line .local .param .prologue .epilogue .catch .catchall .restart "
        ".array-data .packed-switch .sparse-switch .end "
        "public protected private static final native abstract synchronized synthetic constructor interface "
        "invoke-direct invoke-direct/range invoke-static invoke-static/range invoke-virtual invoke-virtual/range "
        "invoke-interface invoke-interface/range invoke-super invoke-super/range "
        "move move-object move-wide move-result move-result-object move-result-wide move-exception "
        "const/4 const/16 const const-wide const-string const-string/jumbo const-class "
        "return return-void return-object return-wide goto goto/16 goto/32 "
        "if-eq if-ne if-lt if-ge if-gt if-le if-eqz if-nez if-ltz if-gez if-gtz if-lez "
        "new-instance new-array array-length filled-new-array fill-array-data check-cast instance-of throw "
        "monitor-enter monitor-exit packed-switch sparse-switch nop add-int sub-int mul-int div-int "
        "aget aput iget iput sget sput aget-object aput-object iget-object iput-object sget-object sput-object "
        "iget-boolean iput-boolean sget-boolean sput-boolean").split(' ');
    static const QRegularExpression directive(R"(^\.(class|method|field)(?:\s|$))");
    static const QRegularExpression target(R"((:[^\s,]+)$)");
    static const QString descriptor = R"(\[*(?:[ZBSCIJFD]|L[^\s;():]+;))";
    static const QRegularExpression method(QString(R"(^[^():]+\((?:%1)*\)(?:V|%1)$)").arg(descriptor));
    static const QRegularExpression field(QString(R"(^[^():]+:%1$)").arg(descriptor));
    static const QRegularExpression registers(R"(^\.(locals|registers)\s+(?:\d+|0x[\da-fA-F]+)$)");
    QSet<QString> words(keywords.cbegin(), keywords.cend());
    words << ".end method" << ".end field" << ".end annotation" << ".end local" << ".end param";
    Analysis result;
    QSet<QString> members, labels;
    QList<SearchMatch> branches;
    QString owner;
    SearchMatch openMethod{};
    MethodChecks checks;
    bool hasRegisters = false;
    bool payload = false;
    const auto finish = [&](bool closed) {
        if (openMethod.lineNumber && !closed) {
            result.diagnostics.append({openMethod, QObject::tr("Missing .end method"), Diagnostic::EndMethod});
        }
        for (const auto &branch : branches) {
            if (!labels.contains(branch.lineText.mid(branch.matchStart, branch.matchLength))) {
                result.diagnostics.append({branch, QObject::tr("Unknown branch label")});
            }
        }
        checks = {};
        openMethod = {};
        labels.clear();
        branches.clear();
        hasRegisters = payload = false;
    };
    QString buffer = source;
    QTextStream input(&buffer, QIODevice::ReadOnly);
    int number = 0;
    while (!input.atEnd()) {
        const QString line = input.readLine();
        ++number;
        const QString code = codeOnly(line);
        const QString text = code.trimmed();
        if (text.isEmpty()) {
            continue;
        }
        const SearchMatch here{path, number, line, int(code.indexOf(text)), int(text.size())};
        const auto kind = directive.match(text).captured(1);
        if (!kind.isEmpty()) {
            if (kind == "method") {
                finish(false);
                openMethod = here;
            }
            const bool hadClass = !owner.isEmpty();
            const auto token = declaration(code, owner);
            const auto name = code.mid(token.start, token.length);
            const bool valid = kind == "method" ? method.match(name).hasMatch()
                : kind == "field" ? field.match(name).hasMatch() : name.startsWith('L') && name.endsWith(';');
            if (!valid) {
                result.diagnostics.append({here, QObject::tr("Invalid .%1 declaration").arg(kind)});
            } else if ((kind == "class" && hadClass) || members.contains(token.name)) {
                result.diagnostics.append({here, QObject::tr("Duplicate declaration")});
            } else {
                members.insert(token.name);
                words << token.name << name;
                if (kind == "method") {
                    const auto flags = text.simplified().split(' ');
                    checks.parameters = argumentWords(name, flags.contains("static"));
                    checks.returns = name.section(')', -1);
                    checks.noBody = flags.contains("abstract") || flags.contains("native");
                }
            }
        } else if (text == ".end method") {
            if (!openMethod.lineNumber) {
                result.diagnostics.append({here, QObject::tr("Unexpected .end method"), Diagnostic::RemoveDirective});
            }
            finish(true);
        } else if (text.startsWith(".locals") || text.startsWith(".registers")) {
            if (!registers.match(text).hasMatch() || !openMethod.lineNumber || hasRegisters) {
                result.diagnostics.append({here, QObject::tr("Expected one valid register count per method")});
            } else {
                const auto value = text.simplified().section(' ', 1);
                bool ok = false;
                int count = value.toInt(&ok, value.startsWith("0x") ? 16 : 10);
                const int extra = text.startsWith(".locals") ? checks.parameters : 0;
                if (checks.noBody) {
                    result.diagnostics.append({here, QObject::tr("Abstract and native methods cannot declare registers"), Diagnostic::RemoveDirective});
                } else if (!ok || count > 65535 - extra || count + extra < checks.parameters) {
                    result.diagnostics.append({here, QObject::tr("Register count must cover %1 parameter words and fit in 65535 registers")
                        .arg(checks.parameters)});
                } else {
                    checks.total = count + extra;
                }
            }
            hasRegisters = true;
        } else if (text.startsWith(".packed-switch") || text == ".sparse-switch") {
            payload = true;
        } else if (text == ".end packed-switch" || text == ".end sparse-switch") {
            payload = false;
        } else if (text.startsWith(':') && !payload) {
            if (labels.contains(text)) {
                result.diagnostics.append({here, QObject::tr("Duplicate label")});
            }
            labels.insert(text);
            words << text;
        } else if (text.startsWith("if-") || text.startsWith("goto") || text.startsWith("packed-switch ")
                   || text.startsWith("sparse-switch ") || text.startsWith("fill-array-data ")) {
            const auto label = target.match(text);
            if (label.hasMatch()) {
                branches.append({path, number, line, here.matchStart + int(label.capturedStart()), int(label.capturedLength())});
            }
        }
        if (openMethod.lineNumber && !checks.returns.isEmpty() && !payload && text.front().isLower()) {
            checks.instruction(text, here, data, result.diagnostics);
        }
        if (code.contains(';')) {
            for (const auto &token : references(code)) {
                words << token.name;
            }
        }
    }
    finish(false);
    std::stable_sort(result.diagnostics.begin(), result.diagnostics.end(), [](const Diagnostic &a, const Diagnostic &b) {
        return a.location.lineNumber < b.location.lineNumber;
    });
    result.completions = words.values();
    result.completions.sort();
    return result;
}
