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

QString Smali::declarationName(const QString &line, QString owner)
{
    return declaration(codeOnly(line), owner).name;
}

QFuture<Smali::Overview> Smali::overview(const QString &root, const QHash<QString, QString> &buffers,
                                         const Overview &previous)
{
    QPromise<Overview> promise;
    promise.start();
    auto future = promise.future();
    QThreadPool::globalInstance()->start([root, buffers, previous, task = std::move(promise)]() mutable {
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
                    } else {
                        data.definitions.insert(token.name, {path, number, line, token.start, token.length});
                        if (token.name == owner) {
                            data.owners.insert(path, owner);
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
                        if (--data.counts[ref.name] <= 0) {
                            data.counts.remove(ref.name);
                        }
                        if (parent) {
                            data.parents.remove(owner, ref.name);
                            data.children.remove(ref.name, owner);
                        }
                        continue;
                    }
                    ++data.counts[ref.name];
                    if (parent && !owner.isEmpty() && !data.parents.contains(owner, ref.name)) {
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
                                         const QString &symbol, Lookup lookup)
{
    QPromise<QList<SearchMatch>> promise;
    promise.start();
    auto future = promise.future();
    QThreadPool::globalInstance()->start([=, task = std::move(promise)]() mutable {
        QList<SearchMatch> matches;
        const QString owner = symbol.section("->", 0, 0);
        const QString filename = owner.mid(1, owner.size() - 2).section('/', -1) + ".smali";
        visitProject(root, buffers, lookup == Lookup::Definition ? filename : QString(), task,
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
                    if (token.name == symbol) {
                        matches.append({path, number, line, token.start, token.length});
                        break;
                    }
                } else if (line.contains(symbol)) {
                    const auto code = codeOnly(line);
                    const auto declared = declaration(code, className);
                    for (const auto &token : references(code)) {
                        if (token.name == symbol && (!declared.length || token.start != declared.start)) {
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

QFuture<Smali::CallGraph> Smali::callGraph(const QString &root, const QHash<QString, QString> &buffers)
{
    QPromise<CallGraph> promise;
    promise.start();
    auto future = promise.future();
    QThreadPool::globalInstance()->start([root, buffers, task = std::move(promise)]() mutable {
        CallGraph graph;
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
                        graph.sites.append({caller, token.name, {path, number, line, token.start, token.length}});
                        graph.incoming.insert(token.name, id);
                        graph.outgoing.insert(caller, id);
                        break;
                    }
                }
            }
        });
        task.addResult(std::move(graph));
        task.finish();
    });
    return future;
}

QString Smali::completionPrefix(const QString &line)
{
    const QString code = codeOnly(line);
    if (code.size() != line.size() || (!line.isEmpty() && code.back() != line.back())) {
        return {};
    }
    static const QRegularExpression word(R"([^\s,{}()=]+$)");
    return word.match(code).captured();
}

Smali::Analysis Smali::analyze(const QString &path, const QString &source)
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
    bool hasRegisters = false;
    bool payload = false;
    const auto finish = [&](bool closed) {
        if (openMethod.lineNumber && !closed) {
            result.diagnostics.append({openMethod, QObject::tr("Missing .end method")});
        }
        for (const auto &branch : branches) {
            if (!labels.contains(branch.lineText.mid(branch.matchStart, branch.matchLength))) {
                result.diagnostics.append({branch, QObject::tr("Unknown branch label")});
            }
        }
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
            }
        } else if (text == ".end method") {
            if (!openMethod.lineNumber) {
                result.diagnostics.append({here, QObject::tr("Unexpected .end method")});
            }
            finish(true);
        } else if (text.startsWith(".locals") || text.startsWith(".registers")) {
            if (!registers.match(text).hasMatch() || !openMethod.lineNumber || hasRegisters) {
                result.diagnostics.append({here, QObject::tr("Expected one valid register count per method")});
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
