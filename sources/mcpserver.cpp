#include "mcpserver.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QPointer>
#include <QTcpSocket>
#include <QTimer>

namespace
{
using Object = QJsonObject;
constexpr int maxHeader = 16384;
constexpr int maxBody = 1024 * 1024;
const QString modern = "2026-07-28";
const QStringList legacy { "2025-11-25", "2025-06-18", "2025-03-26" };

}

// One request per connection. Bound both incomplete requests and queued output.
struct McpRequest : QObject {
    explicit McpRequest(QTcpSocket *socket)
        : QObject(socket)
    {
    }
    QMap<QByteArray, QByteArray> headers;
    QByteArray data, body;
    bool parsed = false, chunked = false, done = false;
    int length = -1, chunks = 0;
};

namespace
{
void respond(QTcpSocket *socket, int status, const QByteArray &data = { }, bool sse = false)
{
    if (!socket || socket->state() != QAbstractSocket::ConnectedState) return;
    static const QMap<int, QByteArray> reasons { { 200, "OK" }, { 202, "Accepted" }, { 400, "Bad Request" },
        { 403, "Forbidden" }, { 404, "Not Found" }, { 405, "Method Not Allowed" }, { 406, "Not Acceptable" },
        { 413, "Content Too Large" }, { 415, "Unsupported Media Type" }, { 503, "Service Unavailable" } };
    QByteArray reply = "HTTP/1.1 " + QByteArray::number(status) + " " + reasons.value(status)
        + "\r\nConnection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n";
    if (status == 405) reply += "Allow: POST\r\n";
    if (!data.isEmpty())
        reply += sse ? "Content-Type: text/event-stream\r\n" : "Content-Type: application/json\r\n";
    reply += "Content-Length: " + QByteArray::number(data.size()) + "\r\n\r\n";
    socket->write(reply + data);
    socket->disconnectFromHost();
}

bool accepts(const QByteArray &accept, const QByteArray &type)
{
    for (const auto &part : accept.split(',')) {
        const auto mime = part.split(';').first().trimmed();
        if (mime == type || mime == "*/*") return true;
    }
    return false;
}

QString validate(const Object &schema, const Object &args)
{
    const auto properties = schema.value("properties").toObject();
    for (const auto &name : schema.value("required").toArray())
        if (!args.contains(name.toString())) return "Missing argument: " + name.toString();
    for (auto it = args.begin(); it != args.end(); ++it) {
        if (!properties.contains(it.key())) return "Unknown argument: " + it.key();
        const auto field = properties.value(it.key()).toObject();
        const auto type = field.value("type").toString();
        const auto v = it.value();
        bool valid = false;
        if (type == "string")
            valid = v.isString() && !v.toString().contains(QChar::Null)
                && v.toString().size() >= field.value("minLength").toInt();
        if (type == "boolean") valid = v.isBool();
        if (type == "integer")
            valid = v.isDouble() && v.toDouble() == v.toInt() && v.toInt() >= field.value("minimum").toInt()
                && v.toInt() <= field.value("maximum").toInt();
        if (type == "array") {
            const auto entries = v.toArray();
            valid = !entries.isEmpty() && entries.size() <= field.value("maxItems").toInt();
            for (const auto &entry : entries)
                valid &= entry.isString() && !entry.toString().isEmpty() && !entry.toString().contains(QChar::Null);
        }
        if (!valid || (field.contains("enum") && !field.value("enum").toArray().contains(v)))
            return "Invalid argument: " + it.key();
    }
    return { };
}
}

McpServer::McpServer(QObject *parent)
    : QObject(parent)
{
    connect(&m_Listener, &QTcpServer::newConnection, this, &McpServer::acceptConnections);
}

McpServer::~McpServer()
{
    // The owning window may already be tearing down its widgets.
    blockSignals(true);
    stop();
}

bool McpServer::start(quint16 port, QString &error)
{
    error.clear();
    if (running()) return true;
    m_Listener.setProxy(QNetworkProxy::NoProxy);
    if (!m_Listener.listen(QHostAddress::LocalHost, port)) {
        error = m_Listener.errorString();
        return false;
    }
    emit stateChanged();
    return true;
}

void McpServer::stop()
{
    if (!running()) return;
    m_Listener.close();
    const auto clients = m_Clients;
    for (auto socket : clients)
        socket->abort();
    m_Clients.clear();
    emit stateChanged();
}

QString McpServer::endpoint() const
{
    return running() ? QString("http://127.0.0.1:%1/mcp").arg(m_Listener.serverPort()) : QString();
}

QString McpServer::configuration() const
{
    Object entry { { "type", "http" }, { "url", endpoint() } };
    return QString::fromUtf8(
        QJsonDocument(Object { { "mcpServers", Object { { "apkstudio", entry } } } }).toJson());
}

void McpServer::add(const QString &name, const QString &description, const Object &properties,
    const QStringList &required, bool readOnly, Handler handler)
{
    Q_ASSERT(!m_Tools.contains(name));
    const Object schema { { "type", "object" }, { "properties", properties }, { "additionalProperties", false },
        { "required", QJsonArray::fromStringList(required) } };
    m_Tools.insert(name,
        { { { "name", name }, { "description", description }, { "inputSchema", schema },
              { "annotations", Object { { "readOnlyHint", readOnly } } } },
            std::move(handler) });
}

QJsonArray McpServer::catalog() const
{
    QJsonArray tools;
    for (const auto &tool : m_Tools)
        tools.append(tool.spec);
    return tools;
}

void McpServer::acceptConnections()
{
    while (auto socket = m_Listener.nextPendingConnection()) {
        socket->setReadBufferSize(maxHeader + maxBody);
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            m_Clients.remove(socket);
            socket->deleteLater();
        });
        QTimer::singleShot(15000, socket, &QTcpSocket::abort);
        if (m_Clients.size() >= 24 || socket->peerAddress() != QHostAddress::LocalHost) {
            respond(socket, 503);
            continue;
        }
        m_Clients.insert(socket);
        auto request = new McpRequest(socket);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket, request] { receive(socket, *request); });
        if (socket->bytesAvailable()) receive(socket, *request);
    }
}

void McpServer::receive(QTcpSocket *socket, McpRequest &request)
{
    if (request.done || !running()) return;
    auto &data = request.data;
    auto &headers = request.headers;
    data += socket->readAll();
    if (!request.parsed) {
        const auto end = data.indexOf("\r\n\r\n");
        if (end > maxHeader || (end < 0 && data.size() > maxHeader)) return respond(socket, 413);
        if (end < 0) return;
        auto lines = data.left(end).split('\n');
        data.remove(0, end + 4);
        const auto parts = lines.takeFirst().trimmed().split(' ');
        if (parts.size() != 3 || parts.last() != "HTTP/1.1") return respond(socket, 400);
        for (const auto &line : lines) {
            const auto colon = line.indexOf(':');
            if (colon < 1) return respond(socket, 400);
            const auto key = line.left(colon).toLower();
            if (key.trimmed() != key || headers.contains(key)) return respond(socket, 400);
            headers.insert(key, line.mid(colon + 1).trimmed());
        }
        const auto host = "127.0.0.1:" + QByteArray::number(m_Listener.serverPort());
        const auto authority = headers.value("host").toLower();
        if ((authority != host && authority != "localhost:" + QByteArray::number(m_Listener.serverPort()))
            || (headers.contains("origin") && headers.value("origin") != "http://" + authority))
            return respond(socket, 403);
        if (parts.at(1) != "/mcp") return respond(socket, 404);
        if (parts.first() != "POST") return respond(socket, 405);
        if (headers.value("content-type").split(';').first().trimmed().toLower() != "application/json")
            return respond(socket, 415);
        const auto accept = headers.value("accept", "*/*").toLower();
        if (!accepts(accept, "application/json") && !accepts(accept, "text/event-stream"))
            return respond(socket, 406);
        request.chunked = headers.contains("transfer-encoding");
        if (request.chunked) {
            if (headers.contains("content-length") || headers.value("transfer-encoding").toLower() != "chunked")
                return respond(socket, 400);
        } else {
            bool ok = false;
            const auto length = headers.value("content-length").toLongLong(&ok);
            if (!ok || length < 0) return respond(socket, 400);
            if (length > maxBody) return respond(socket, 413);
            request.length = int(length);
        }
        request.parsed = true;
    }
    if (request.chunked) {
        while (true) {
            if (request.length < 0) {
                const auto eol = data.indexOf("\r\n");
                if (eol > 32 || (eol < 0 && data.size() > 32)) return respond(socket, 400);
                if (eol < 0) return;
                bool ok = false;
                request.length = data.left(eol).toInt(&ok, 16);
                if (!ok || request.length < 0) return respond(socket, 400);
                if (++request.chunks > 4096 || request.length + request.body.size() > maxBody)
                    return respond(socket, 413);
                data.remove(0, eol + 2);
            }
            if (data.size() < request.length + 2) return;
            if (data.mid(request.length, 2) != "\r\n") return respond(socket, 400);
            request.body.append(data.constData(), request.length);
            data.remove(0, request.length + 2);
            if (!request.length) break;
            request.length = -1;
        }
        if (!data.isEmpty()) return respond(socket, 400);
    } else {
        if (data.size() < request.length) return;
        if (data.size() != request.length) return respond(socket, 400);
        request.body = std::move(data);
    }
    request.done = true;
    dispatch(socket, headers, request.body);
}

void McpServer::dispatch(QTcpSocket *socket, const QMap<QByteArray, QByteArray> &headers, const QByteArray &body)
{
    const QPointer<QTcpSocket> client(socket);
    const auto accept = headers.value("accept").toLower();
    const bool stream = accepts(accept, "text/event-stream") && accept.startsWith("text/event-stream");
    const auto document = QJsonDocument::fromJson(body);
    const auto request = document.object();
    const auto method = request.value("method").toString();
    const auto id = request.value("id");
    const bool validId = id.isString() || (id.isDouble() && double(id.toInteger()) == id.toDouble());
    const auto params = request.value("params").toObject();
    const auto meta = params.value("_meta").toObject();
    const auto headerVersion = QString::fromLatin1(headers.value("mcp-protocol-version"));
    const auto version = meta.value("io.modelcontextprotocol/protocolVersion").toString();
    const auto reply = [&](Object result, int code = 0, int status = 200) {
        if (!client) return;
        if (!code && version == modern) result.insert("resultType", "complete");
        Object response { { "jsonrpc", "2.0" }, { "id", validId ? id : QJsonValue(QJsonValue::Null) } };
        response.insert(code ? "error" : "result", result);
        auto bytes = QJsonDocument(response).toJson(QJsonDocument::Compact);
        const bool sse = stream && status == 200;
        if (sse) bytes = "event: message\ndata: " + bytes + "\n\n";
        respond(client, status, bytes, sse);
    };
    const auto fail = [&](int code, const QString &message, int status = 200) {
        reply({ { "code", code }, { "message", message } }, code, status);
    };
    if (!body.isValidUtf8() || document.isNull()) return fail(-32700, "Parse error", 400);
    if (request.value("jsonrpc") != "2.0" || method.isEmpty() || (!validId && !id.isUndefined()))
        return fail(-32600, "Invalid request", 400);
    if (request.contains("params") && !request.value("params").isObject())
        return fail(-32602, "Expected an object for params", 400);
    if (headerVersion == modern || !version.isEmpty()) {
        if (headerVersion != version || headers.value("mcp-method") != method.toUtf8()
            || (method == "tools/call" && headers.value("mcp-name") != params.value("name").toString().toUtf8()))
            return fail(-32020, "MCP headers do not match the request", 400);
    }
    const auto supported = QJsonArray::fromStringList(QStringList { modern } + legacy);
    if (!headerVersion.isEmpty() && headerVersion != modern && !legacy.contains(headerVersion)) {
        return reply({ { "code", -32022 }, { "message", "Unsupported protocol version" },
                         { "data", Object { { "requested", headerVersion }, { "supported", supported } } } },
            -32022, 400);
    }
    if (id.isUndefined()) {
        if (!method.startsWith("notifications/")) return fail(-32600, "Missing request ID", 400);
        return respond(socket, 202);
    }
    const Object info { { "name", "apkstudio" }, { "title", "APK Studio" },
        { "version", QStringLiteral(STUDIO_VERSION) } };
    const Object capabilities { { "tools", Object { } } };
    const auto instructions = tr("Use absolute local paths. For jobs, poll task_status with the returned jobId. "
                                 "UI commands can require user input in APK Studio.");
    if (method == "initialize") {
        const auto requested = params.value("protocolVersion").toString();
        if (requested.isEmpty() || !params.value("capabilities").isObject()
            || !params.value("clientInfo").isObject())
            return fail(-32602, "Missing initialization parameters");
        return reply({ { "serverInfo", info },
            { "protocolVersion", legacy.contains(requested) ? requested : legacy.first() },
            { "capabilities", capabilities }, { "instructions", instructions } });
    }
    if (method == "server/discover")
        return reply({ { "supportedVersions", supported }, { "capabilities", capabilities },
            { "instructions", instructions },
            { "_meta", Object { { "io.modelcontextprotocol/serverInfo", info } } } });
    if (method == "ping") return reply({ });
    if (method == "tools/list") {
        if (params.contains("cursor")) return fail(-32602, "Invalid cursor");
        return reply({ { "tools", catalog() } });
    }
    if (method != "tools/call") return fail(-32601, "Method not found");
    const auto name = params.value("name").toString();
    auto tool = m_Tools.constFind(name);
    if (tool == m_Tools.cend()) return fail(-32602, "Unknown tool");
    if (params.contains("arguments") && !params.value("arguments").isObject())
        return fail(-32602, "Expected an object for arguments");
    const auto args = params.value("arguments").toObject();
    const auto invalid = validate(tool->spec.value("inputSchema").toObject(), args);
    if (!invalid.isEmpty()) return fail(-32602, invalid);

    Object output;
    QString error;
    try {
        output = tool->handler(args);
    } catch (const QString &message) {
        error = message.isEmpty() ? tr("Tool failed.") : message;
    } catch (...) {
        error = tr("Unexpected tool failure.");
    }
    auto bytes = QJsonDocument(output).toJson(QJsonDocument::Compact);
    if (bytes.size() > 2 * maxBody) error = tr("Result too large. Narrow the query or reduce the page size.");
    const auto text = error.isEmpty() ? QString::fromUtf8(bytes) : error;
    Object result { { "isError", !error.isEmpty() },
        { "content", QJsonArray { Object { { "type", "text" }, { "text", text } } } } };
    if (error.isEmpty() && headerVersion != "2025-03-26") result.insert("structuredContent", output);
    emit invoked(name, error.isEmpty());
    reply(result);
}
