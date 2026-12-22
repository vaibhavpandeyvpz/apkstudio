#include "apkanalysis.h"
#include "apkbinary.h"
#include "processutils.h"
#include <QBitArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryDir>

namespace ApkAnalysis {
namespace {
struct DexReader : Reader {
    quint32 leb(Offset &p) const {
        quint32 result = 0;
        for (int shift = 0; shift <= 28; shift += 7) {
            const auto b = u8(p++);
            require(shift != 28 || b <= 15);
            result |= quint32(b & 127) << shift;
            if (b < 128) return result;
        }
        throw QStringLiteral("Invalid LEB128.");
    }

    QString string(Offset pos) const {
        const auto length = leb(pos);
        require(length <= 4 * 1024 * 1024);
        check(pos, length + 1);
        QString s;
        s.reserve(length);
        auto next = [&]() {
            const auto b = u8(pos++);
            require((b & 0xc0) == 0x80);
            return b & 63;
        };
        // DEX encodes NUL and each UTF-16 surrogate separately.
        for (quint32 i = 0; i < length; ++i) {
            auto b = u8(pos++);
            require(b && b < 0xf0 && (b < 128 || b >= 192));
            int c = b;
            if (b >= 224) {
                c = ((b & 15) << 12) | (next() << 6);
                c |= next();
            } else if (b >= 192) c = ((b & 31) << 6) | next();
            s.append(QChar(c));
        }
        require(u8(pos) == 0);
        return s;
    }
};

const QString &lookup(const QStringList &strings, quint32 id)
{
    require(id < quint32(strings.size()));
    return strings.at(id);
}

int width(Reader ins, int pc)
{
    const auto word = ins.u16(pc * 2LL);
    const auto op = word & 255;
    if (!op && word) {
        const auto count = ins.u16(pc * 2LL + 2);
        if (word == 0x100) return 4 + 2 * count;
        if (word == 0x200) return 2 + 4 * count;
        require(word == 0x300 && count && count <= 8);
        const auto size = 4 + (qint64(count) * ins.u32(pc * 2LL + 4) + 1) / 2;
        require(size <= ins.data.size() / 2);
        return int(size);
    }
    if (op == 0x18) return 5;
    if (op == 0xfa || op == 0xfb) return 4;
    if (op == 3 || op == 6 || op == 9 || op == 0x14 || op == 0x17 || op == 0x1b ||
        (op >= 0x24 && op <= 0x26) || (op >= 0x2a && op <= 0x2c) ||
        (op >= 0x6e && op <= 0x72) || (op >= 0x74 && op <= 0x78) || op == 0xfc || op == 0xfd) return 3;
    if (op == 2 || op == 5 || op == 8 || op == 0x13 || op == 0x15 || op == 0x16 || op == 0x19 ||
        op == 0x1a || op == 0x1c || op == 0x1f || op == 0x20 || op == 0x22 || op == 0x23 ||
        op == 0x29 || (op >= 0x2d && op <= 0x3d) || (op >= 0x44 && op <= 0x6d) ||
        (op >= 0x90 && op <= 0xaf) || (op >= 0xd0 && op <= 0xe2) || op >= 0xfe) return 2;
    return 1;
}

Reader instructions(Reader r, Offset start)
{
    return r.slice(start + 16, 2LL * r.u32(start + 12));
}

void parse(Dex &out)
{
    const DexReader r{{out.bytes}};
    require(r.data.startsWith("dex\n") && r.u8(7) == 0 && r.u32(32) == r.data.size() && r.u32(40) == 0x12345678);
    out.cost = out.bytes.size();
    const auto charge = [&](Offset bytes) {
        out.cost += bytes;
        require(out.cost <= 256LL * 1024 * 1024);
    };
    auto table = [&](int header, int size, auto visit) {
        const auto count = r.u32(header);
        Offset pos = r.u32(header + 4);
        require(count <= 1000000);
        r.check(pos, Offset(count) * size);
        for (quint32 i = 0; i < count; ++i, pos += size) visit(pos);
    };
    table(56, 4, [&](Offset p) {
        auto s = r.string(r.u32(p));
        charge(48 + s.size() * 2);
        out.strings << s;
    });
    table(64, 4, [&](Offset p) { out.types << lookup(out.strings, r.u32(p)); });
    const auto type = [&](quint32 id) { return lookup(out.types, id); };
    QStringList protos;
    table(72, 12, [&](Offset p) {
        QString sig = "(";
        const Offset args = r.u32(p + 8);
        if (args) {
            const auto count = r.u32(args);
            require(count <= 65535);
            for (quint32 i = 0; i < count; ++i) {
                sig += type(r.u16(args + 4 + 2*i));
                require(sig.size() < 65536);
            }
        }
        sig += ")" + type(r.u32(p + 4));
        charge(48 + sig.size() * 2);
        protos << sig;
    });
    table(80, 8, [&](Offset p) {
        auto field = type(r.u16(p)) + "->" + lookup(out.strings, r.u32(p + 4)) + ":" + type(r.u16(p + 2));
        charge(48 + field.size() * 2);
        out.fields << field;
    });
    QList<Method> methods;
    table(88, 8, [&](Offset p) {
        const auto owner = type(r.u16(p));
        auto signature = lookup(out.strings, r.u32(p + 4)) + lookup(protos, r.u16(p + 2));
        charge(160 + signature.size() * 4 + owner.size() * 2);
        methods.append({owner, signature, 0});
        out.methods << owner + "->" + signature;
    });
    Offset budget = 32000000;
    table(96, 32, [&](Offset p) {
        const auto owner = type(r.u32(p));
        out.classes << owner;
        Offset cursor = r.u32(p + 24);
        if (!cursor) return;
        quint32 counts[4];
        for (auto &n : counts) n = r.leb(cursor);
        for (int group = 0; group < 4; ++group) {
            Offset index = 0;
            for (quint32 i = 0; i < counts[group]; ++i) {
                index += r.leb(cursor);
                r.leb(cursor); // Access flags
                charge(112);
                if (group < 2) {
                    require(index < out.fields.size());
                    auto name = out.fields.at(index).mid(owner.size() + 2);
                    charge(name.size() * 2);
                    out.classFields[owner].append(name);
                    continue;
                }
                require(index < methods.size());
                auto m = methods.at(index);
                require(m.owner == owner);
                m.code = r.leb(cursor);
                const int id = out.definitions.size();
                out.classMethods[owner].append(id);
                out.definitions.append(m);
                if (!m.code) continue;
                const auto ins = instructions(r, m.code);
                const int end = ins.data.size() / 2;
                require((budget -= end) >= 0);
                for (int pc = 0; pc < end;) {
                    const auto op = ins.u8(2LL * pc);
                    const auto units = width(ins, pc);
                    require(units <= end - pc);
                    if (op == 0x1a || op == 0x1b) {
                        const quint32 s = op == 0x1a ? ins.u16(2LL * pc + 2) : ins.u32(2LL * pc + 2);
                        require(s < quint32(out.strings.size()));
                        charge(72);
                        out.uses[int(s)].append({id, pc});
                    }
                    pc += units;
                }
            }
        }
    });
    out.classes.sort();
}

QString opcode(int op)
{
    static const auto names = [] {
        QStringList list(256);
        auto fill = [&](int start, const QString &words) {
            for (const auto &s : words.split(' ')) list[start++] = s;
        };
        fill(0, "nop move move/from16 move/16 move-wide move-wide/from16 move-wide/16 move-object move-object/from16 move-object/16 "
                "move-result move-result-wide move-result-object move-exception return-void return return-wide return-object "
                "const/4 const/16 const const/high16 const-wide/16 const-wide/32 const-wide const-wide/high16 "
                "const-string const-string/jumbo const-class monitor-enter monitor-exit check-cast instance-of array-length "
                "new-instance new-array filled-new-array filled-new-array/range fill-array-data throw goto goto/16 goto/32 "
                "packed-switch sparse-switch cmpl-float cmpg-float cmpl-double cmpg-double cmp-long "
                "if-eq if-ne if-lt if-ge if-gt if-le if-eqz if-nez if-ltz if-gez if-gtz if-lez");
        int pos = 0x44;
        for (QString base : {"aget","aput","iget","iput","sget","sput"})
            for (QString tail : {"","-wide","-object","-boolean","-byte","-char","-short"}) list[pos++] = base + tail;
        fill(0x6e, "invoke-virtual invoke-super invoke-direct invoke-static invoke-interface");
        fill(0x74, "invoke-virtual/range invoke-super/range invoke-direct/range invoke-static/range invoke-interface/range");
        fill(0x7b, "neg-int not-int neg-long not-long neg-float neg-double int-to-long int-to-float int-to-double "
                   "long-to-int long-to-float long-to-double float-to-int float-to-long float-to-double "
                   "double-to-int double-to-long double-to-float int-to-byte int-to-char int-to-short");
        pos = 0x90;
        for (QString kind : {"int","long","float","double"}) {
            for (QString operation : {"add","sub","mul","div","rem","and","or","xor","shl","shr","ushr"}) {
                list[pos] = operation + "-" + kind;
                list[pos+32] = list[pos] + "/2addr";
                ++pos;
                if (operation == "rem" && (kind == "float" || kind == "double")) break;
            }
        }
        fill(0xd0, "add-int/lit16 rsub-int mul-int/lit16 div-int/lit16 rem-int/lit16 and-int/lit16 or-int/lit16 xor-int/lit16 "
                   "add-int/lit8 rsub-int/lit8 mul-int/lit8 div-int/lit8 rem-int/lit8 and-int/lit8 or-int/lit8 xor-int/lit8 "
                   "shl-int/lit8 shr-int/lit8 ushr-int/lit8");
        fill(0xfa, "invoke-polymorphic invoke-polymorphic/range invoke-custom invoke-custom/range const-method-handle const-method-type");
        return list;
    }();
    return names.at(op).isEmpty() ? QString("op-%1").arg(op, 2, 16, QChar('0')) : names.at(op);
}

// Decode register and literal operands independently from pool references.
QString operands(int op, Reader ins, Offset p)
{
    const int a = ins.u8(p+1);
    const auto reg = [](int i) { return QString("v%1").arg(i); };
    const auto pair = [&] { return reg(a & 15) + ", " + reg(a >> 4); };
    const auto literal = [](qint64 i) { return QString::number(i); };
    if (op == 1 || op == 4 || op == 7 || op == 0x21 || (op >= 0x32 && op < 0x38)
        || (op >= 0x7b && op < 0x90) || (op >= 0xb0 && op < 0xd0)) return pair();
    if (op == 2 || op == 5 || op == 8) return reg(a) + ", " + reg(ins.u16(p+2));
    if (op == 3 || op == 6 || op == 9) return reg(ins.u16(p+2)) + ", " + reg(ins.u16(p+4));
    if ((op >= 0xa && op <= 0x11 && op != 0xe) || op == 0x1d || op == 0x1e || op == 0x27
        || op == 0x2b || op == 0x2c || (op >= 0x38 && op <= 0x3d)) return reg(a);
    if (op == 0x12) return reg(a & 15) + ", " + literal(qint8(a) >> 4);
    if (op == 0x13 || op == 0x16) return reg(a) + ", " + literal(qint16(ins.u16(p+2)));
    if (op == 0x14 || op == 0x17) return reg(a) + ", " + literal(qint32(ins.u32(p+2)));
    if (op == 0x15 || op == 0x19) return reg(a) + ", " + literal(qint16(ins.u16(p+2)));
    if (op == 0x18) return reg(a) + ", 0x" + QString::number((quint64(ins.u32(p+6)) << 32) | ins.u32(p+2), 16);
    if (op == 0x1c || op == 0x1f || op == 0x22 || (op >= 0x60 && op <= 0x6d)) return reg(a) + ",";
    if (op == 0x20 || op == 0x23 || (op >= 0x52 && op <= 0x5f)) return pair() + ",";
    if (op == 0x24 || (op >= 0x6e && op <= 0x72) || op == 0xfa || op == 0xfc) {
        const int count = a >> 4;
        require(count <= 5);
        const quint32 regs = ins.u16(p+4) | ((a & 15) << 16);
        QStringList values;
        for (int i = 0; i < count; ++i) values << reg((regs >> (4*i)) & 15);
        return "{" + values.join(", ") + "},";
    }
    if (op == 0x25 || (op >= 0x74 && op <= 0x78) || op == 0xfb || op == 0xfd) {
        const int first = ins.u16(p+4);
        return a ? "{" + reg(first) + " .. " + reg(first+a-1) + "}," : QString("{},");
    }
    if (op == 0x26) return reg(a) + ", " + literal(p/2 + qint32(ins.u32(p+2)));
    if ((op >= 0x2d && op <= 0x31) || (op >= 0x44 && op <= 0x51) || (op >= 0x90 && op <= 0xaf))
        return reg(a) + ", " + reg(ins.u8(p+2)) + ", " + reg(ins.u8(p+3));
    if (op >= 0xd0 && op <= 0xd7) return pair() + ", " + literal(qint16(ins.u16(p+2)));
    if (op >= 0xd8 && op <= 0xe2) return reg(a) + ", " + reg(ins.u8(p+2)) + ", " + literal(qint8(ins.u8(p+3)));
    if (op >= 0xfe) return reg(a) + ", #" + literal(ins.u16(p+2));
    return {};
}
}

QSharedPointer<const Dex> dex(const QString &path, const QString &entry)
{
    return cached<Dex>(path, entry, [&](Dex &d) {
        QZipReader zip(path);
        d.bytes = readEntry(zip, entry, 128 * 1024 * 1024);
        parse(d);
    });
}

Code code(const Dex &dex, int method)
{
    Code result;
    try {
        require(method >= 0 && method < dex.definitions.size());
        const auto start = dex.definitions.at(method).code;
        if (!start) throw QStringLiteral("No bytecode for this method.");
        auto ins = instructions({dex.bytes}, start);
        const int end = ins.data.size() / 2;
        require(end > 0 && end <= 1024 * 1024);
        QBitArray instructionStarts(end);
        QList<int> branchOffsets;
        Offset textSize = 0;
        for (int pc = 0; pc < end;) {
            const Offset p = pc * 2LL;
            const int n = width(ins, pc);
            require(n <= end - pc);
            const auto op = ins.u8(p);
            if (!op && ins.u8(p+1)) { pc += n; continue; }
            instructionStarts.setBit(pc);
            Instruction row{pc, opcode(op)};
            const auto args = operands(op, ins, p);
            if (!args.isEmpty()) row.text += " " + args;
            auto target = [&](Offset delta) {
                const auto dest = pc + delta;
                require(dest >= 0 && dest < end && branchOffsets.size() < 100000);
                branchOffsets.append(int(dest));
                row.text += QString("  → %1").arg(dest, 4, 16, QChar('0'));
            };
            if (op == 0x28) target(qint8(ins.u8(p+1)));
            if (op == 0x29 || (op >= 0x32 && op <= 0x3d)) target(qint16(ins.u16(p+2)));
            if (op == 0x2a) target(qint32(ins.u32(p+2)));
            if (op == 0x2b || op == 0x2c) {
                const Offset data = p + 2LL * qint32(ins.u32(p+2));
                require(ins.u16(data) == (op == 0x2b ? 0x100 : 0x200));
                const int count = ins.u16(data+2);
                Offset table = data + (op == 0x2b ? 8 : 4 + count * 4);
                for (int i = 0; i < count; ++i) target(qint32(ins.u32(table + i * 4)));
            }
            const quint32 id = n >= 2 ? ins.u16(p+2) : 0;
            if (op == 0x1a || op == 0x1b) {
                const auto &s = lookup(dex.strings, op == 0x1a ? id : ins.u32(p+2));
                row.text += QString(" v%1, \"%2\"").arg(ins.u8(p+1)).arg(s.left(400).replace('\n',"\\n").replace('\r',"\\r"));
            } else if ((op >= 0x6e && op <= 0x72) || (op >= 0x74 && op <= 0x78) || op == 0xfa || op == 0xfb)
                row.text += " " + lookup(dex.methods, id);
            else if (op >= 0x52 && op <= 0x6d) row.text += " " + lookup(dex.fields, id);
            else if (op == 0x1c || op == 0x1f || op == 0x20 || (op >= 0x22 && op <= 0x25))
                row.text += " " + lookup(dex.types, id);
            else if (op == 0xfc || op == 0xfd) row.text += QString(" call site #%1").arg(id);
            textSize += row.text.size();
            require(textSize <= 8000000 && result.instructions.size() < 100000);
            result.instructions.append(row);
            pc += n;
        }
        // A branch operand must point to an instruction, not its payload.
        for (int offset : std::as_const(branchOffsets)) require(instructionStarts.testBit(offset));
    } catch (const QString &message) { result = {}; result.error = message; }
    return result;
}

namespace {
struct JavaClass {
    QJsonObject data;
    QString error;
    qsizetype cost = 0;
};

QString methodSource(const QJsonObject &cls, const QString &signature)
{
    for (const auto &item : cls.value("methods").toArray()) {
        const auto m = item.toObject();
        if (m.value("signature").toString() != signature) continue;
        QStringList lines{m.value("declaration").toString().trimmed() + " {"};
        for (const auto &line : m.value("lines").toArray()) {
            const auto s = line.toObject().value("code").toString();
            lines << (s.isEmpty() ? QString() : "    " + s);
        }
        lines << "}";
        return lines.join('\n');
    }
    return {};
}
}

QString javaPreview(const QString &path, const QString &entry, const Method &method, QString &error)
{
    error.clear();
    const auto name = method.owner.mid(1, method.owner.size() - 2).replace('/', '.');
    static const QRegularExpression valid(R"(\A[\p{L}_$][\p{L}\p{N}_$.]*\z)");
    if (!valid.match(name).hasMatch()) { error = "Unsupported class name."; return {}; }
    const auto cls = cached<JavaClass>(path, entry + "/" + name, [&](JavaClass &out) {
        const auto tool = ProcessUtils::jadxExe();
        if (tool.isEmpty()) throw QStringLiteral("Configure JADX in Settings → Binaries for Java previews.");
        QTemporaryDir temp;
        if (!temp.isValid()) throw temp.errorString();
        const auto output = temp.filePath("class.json");
        // Only pass the selected DEX to the decompiler. Same-named classes
        // in other parts of a multi-DEX package cannot mask the selection.
        const auto input = temp.filePath("classes.dex");
        QFile file(input);
        const auto data = dex(path, entry);
        if (!data->error.isEmpty()) throw data->error;
        if (!file.open(QIODevice::NewOnly | QIODevice::WriteOnly) || file.write(data->bytes) != data->bytes.size())
            throw file.errorString();
        file.close();
        ProcessUtils::runCommand(tool, {"-d", temp.filePath("output"), "--single-class", name, "--single-class-output", output,
            "--output-format", "json", "--no-res", "--no-move-inner-classes", "--no-inline-methods", input}, 90);
        QFile json(output);
        if (!json.open(QIODevice::ReadOnly) || json.size() > 16 * 1024 * 1024)
            throw QStringLiteral("No Java output for this class. Check the configured JADX version and Console.");
        out.cost = json.size() * 4;
        out.data = QJsonDocument::fromJson(json.readAll()).object();
        if (out.data.isEmpty()) throw QStringLiteral("Cannot read the decompiler output.");
        if (out.data.value("name").toString() != name)
            throw QStringLiteral("The decompiler returned a different class. Use Instructions to view this method.");
    });
    if (!cls->error.isEmpty()) { error = cls->error; return {}; }
    auto source = methodSource(cls->data, method.signature);
    if (source.isEmpty()) error = "No matching Java signature in this class. The method may be synthetic or renamed.";
    return source;
}
}
