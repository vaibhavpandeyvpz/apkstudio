#include "smalinavigation.h"
#include <QDir>
#include <QFile>
#include <QPromise>
#include <QRegularExpression>
#include <QTextStream>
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

void scanFile(const QString &path, const QHash<QString, QString> &buffers, const QString &symbol,
              Smali::Lookup lookup, const QPromise<QList<SearchMatch>> &task, QList<SearchMatch> &matches)
{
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
        return;
    }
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
}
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
    auto future = promise.future();
    QThreadPool::globalInstance()->start([=, task = std::move(promise)]() mutable {
        task.start();
        QList<SearchMatch> matches;
        const QString owner = symbol.section("->", 0, 0);
        const QString filename = owner.mid(1, owner.size() - 2).section('/', -1) + ".smali";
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
                if (lookup == Lookup::Definition && !buffers.contains(path)
                        && entry.fileName().compare(filename, Qt::CaseInsensitive) != 0) {
                    continue;
                }
                scanFile(path, buffers, symbol, lookup, task, matches);
            }
        }
        task.addResult(std::move(matches));
        task.finish();
    });
    return future;
}
