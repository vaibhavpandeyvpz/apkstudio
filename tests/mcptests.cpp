#include "mainwindow.h"
#include "mcpserver.h"
#include "studio.h"
#include <QApplication>
#include <QFile>
#include <QMessageBox>
#include <QTimer>
#include <QJsonDocument>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

using Obj = QJsonObject;

class McpTests : public QObject
{
    Q_OBJECT
    QTemporaryDir settings;
    static QByteArray wire(
        const McpServer &server, const QByteArray &body, const QByteArray &extra = { }, bool chunks = false)
    {
        auto data = "POST /mcp HTTP/1.1\r\nHost: " + QUrl(server.endpoint()).authority().toLatin1()
            + "\r\nContent-Type: application/json\r\n" + extra;
        if (chunks)
            return data + "Transfer-Encoding: chunked\r\n\r\n1\r\n" + body.left(1) + "\r\n"
                + QByteArray::number(body.size() - 1, 16) + "\r\n" + body.mid(1) + "\r\n0\r\n\r\n";
        return data + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;
    }
    static QByteArray exchange(const McpServer &server, const QByteArray &bytes, bool split = false)
    {
        QTcpSocket socket;
        socket.connectToHost(QHostAddress::LocalHost, QUrl(server.endpoint()).port());
        if (!socket.waitForConnected(1000)) return { };
        if (split) {
            socket.write(bytes.left(bytes.size() - 9));
            QTest::qWait(5);
            socket.write(bytes.right(9));
        } else
            socket.write(bytes);
        if (!QTest::qWaitFor([&] { return socket.state() == QAbstractSocket::UnconnectedState; }, 5000)) return { };
        return socket.readAll();
    }
    static Obj rpc(const McpServer &server, QString method, Obj params = { }, QByteArray headers = { })
    {
        Obj req { { "jsonrpc", "2.0" }, { "method", method }, { "id", "test" }, { "params", params } };
        auto response = exchange(server, wire(server, QJsonDocument(req).toJson(), headers));
        return QJsonDocument::fromJson(response.mid(response.indexOf("\r\n\r\n") + 4)).object();
    }
    static Obj call(const McpServer &server, QString name, Obj args = { })
    {
        return rpc(server, "tools/call", { { "name", name }, { "arguments", args } })["result"].toObject();
    }
    static Obj output(const McpServer &server, QString name, Obj args = { })
    {
        const auto result = call(server, name, args);
        if (!result.contains("structuredContent")) qWarning() << name << result;
        return result["structuredContent"].toObject();
    }
private slots:
    void initTestCase()
    {
        QVERIFY(settings.isValid());
        QCoreApplication::setOrganizationName("StudioMcpTest");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
        Studio::initialize();
    }
    void init() { QSettings().clear(); }
    void transport()
    {
        McpServer server;
        QString error;
        QVERIFY(server.start(0, error));
        const auto endpoint = server.endpoint();
        QCOMPARE(QUrl(endpoint).host(), "127.0.0.1");
        const QByteArray ping = R"({"jsonrpc":"2.0","method":"ping","id":5})";
        auto request = wire(server, ping);
        QVERIFY(exchange(server, request, true).contains("\"id\":5"));
        QVERIFY(exchange(server, wire(server, ping, { }, true), true).contains("\"id\":5"));
        QVERIFY(exchange(server, wire(server, ping, "Accept: text/event-stream, application/json\r\n"))
                .contains("event: message\ndata: "));
        QVERIFY(exchange(server, wire(server, ping, "Origin: https://example.org\r\n")).startsWith("HTTP/1.1 403"));
        QVERIFY(exchange(server, wire(server, ping, "Origin: null\r\n")).startsWith("HTTP/1.1 403"));
        QVERIFY(
            exchange(server, QByteArray(request).replace("127.0.0.1", "example.org")).startsWith("HTTP/1.1 403"));
        QVERIFY(exchange(server, QByteArray(request).replace("/mcp", "/else")).startsWith("HTTP/1.1 404"));
        for (QByteArray verb : { "GET", "DELETE", "OPTIONS" })
            QVERIFY(exchange(server, QByteArray(request).replace("POST", verb)).startsWith("HTTP/1.1 405"));
        QVERIFY(exchange(server, QByteArray(request).replace("application/json", "text/plain"))
                .startsWith("HTTP/1.1 415"));
        QVERIFY(exchange(server, wire(server, ping, "Content-Length: 2\r\n")).startsWith("HTTP/1.1 400"));
        QVERIFY(exchange(server, wire(server, ping, "Transfer-Encoding: chunked\r\n")).startsWith("HTTP/1.1 400"));
        QVERIFY(exchange(server, wire(server, ping, "Accept: text/html\r\n")).startsWith("HTTP/1.1 406"));
        QVERIFY(
            exchange(server, wire(server, { }).replace("Length: 0", "Length: 1048577")).startsWith("HTTP/1.1 413"));
        QVERIFY(exchange(server, wire(server, "{")).contains("-32700"));
        QVERIFY(exchange(server, wire(server, "[]")).contains("-32600"));
        QVERIFY(exchange(server, wire(server, R"({"jsonrpc":"2.0","method":"notifications/initialized"})"))
                .startsWith("HTTP/1.1 202"));
        McpServer conflict;
        QVERIFY(!conflict.start(QUrl(endpoint).port(), error));
        QVERIFY(!error.isEmpty());
        QTcpSocket paused;
        paused.connectToHost(QHostAddress::LocalHost, QUrl(endpoint).port());
        QVERIFY(paused.waitForConnected(1000));
        paused.write("POST /mcp");
        QTest::qWait(20);
        server.stop();
        QTRY_COMPARE(paused.state(), QAbstractSocket::UnconnectedState);
        QVERIFY(!server.running());
        QVERIFY(conflict.start(QUrl(endpoint).port(), error));
    }

    void protocol()
    {
        McpServer server;
        QString error;
        QVERIFY(server.start(0, error));
        for (QString v : { "2025-03-26", "2025-06-18", "2025-11-25", "unknown" }) {
            auto result = rpc(server, "initialize",
                { { "protocolVersion", v }, { "capabilities", Obj { } },
                    { "clientInfo", Obj { { "name", "test" }, { "version", "1" } } } })["result"]
                              .toObject();
            QCOMPARE(result["protocolVersion"].toString(), v == "unknown" ? QString("2025-11-25") : v);
            QVERIFY(result["capabilities"].toObject().contains("tools"));
        }
        QCOMPARE(rpc(server, "missing")["error"].toObject()["code"].toInt(), -32601);
        QCOMPARE(rpc(server, "tools/call", { { "name", "absent" } })["error"].toObject()["code"].toInt(), -32602);
        const Obj meta { { "io.modelcontextprotocol/protocolVersion", "2026-07-28" },
            { "io.modelcontextprotocol/clientInfo", Obj { { "name", "test" }, { "version", "1" } } },
            { "io.modelcontextprotocol/clientCapabilities", Obj { } } };
        const QByteArray headers = "MCP-Protocol-Version: 2026-07-28\r\nMcp-Method: ";
        auto discover
            = rpc(server, "server/discover", { { "_meta", meta } }, headers + "server/discover\r\n")["result"]
                  .toObject();
        QVERIFY(discover["supportedVersions"].toArray().contains("2026-07-28"));
        server.add("echo", "Test", { }, { }, true, [](const Obj &) { return Obj { { "ok", true } }; });
        const Obj params { { "_meta", meta }, { "name", "echo" } };
        const auto callHeaders = headers + "tools/call\r\nMcp-Name: echo\r\n";
        const auto result = rpc(server, "tools/call", params, callHeaders)["result"].toObject();
        QCOMPARE(result["resultType"].toString(), "complete");
        QVERIFY(result["structuredContent"].toObject()["ok"].toBool());
        QCOMPARE(rpc(server, "tools/call", params, headers + "tools/call\r\n")["error"].toObject()["code"].toInt(),
            -32020);
        QCOMPARE(rpc(server, "tools/list", { { "_meta", meta } }, headers + "ping\r\n")["error"]
                     .toObject()["code"]
                     .toInt(),
            -32020);
        QCOMPARE(
            rpc(server, "ping", { }, "MCP-Protocol-Version: unsupported\r\n")["error"].toObject()["code"].toInt(),
            -32022);
    }

    void controlPanel()
    {
        MainWindow window({ });
        auto server = window.findChild<McpServer *>();
        QVERIFY(server && !server->running());
        auto button = window.findChild<QToolButton *>("McpStatus");
        QVERIFY(button);
        button->click();
        auto toggle = window.findChild<QPushButton *>("McpToggle");
        auto port = window.findChild<QSpinBox *>("McpPort");
        QVERIFY(port && toggle);
        QTcpServer other;
        QVERIFY(other.listen(QHostAddress::LocalHost, 0));
        port->setValue(other.serverPort());
        toggle->click();
        QVERIFY(!server->running());
        other.close();
        toggle->click();
        QVERIFY(server->running() && !port->isEnabled());
        QVERIFY(button->text().contains("on"));
        auto config = QJsonDocument::fromJson(server->configuration().toUtf8()).object();
        QCOMPARE(config["mcpServers"].toObject()["apkstudio"].toObject()["url"].toString(), server->endpoint());
        toggle->click();
        QVERIFY(!server->running() && port->isEnabled());
    }

    void liveWorkspace()
    {
        QTemporaryDir project;
        MainWindow window({ });
        QTimer dialogGuard;
        connect(&dialogGuard, &QTimer::timeout, &window, [] {
            if (auto box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                const auto message = box->windowTitle() + " - " + box->text();
                box->reject();
                QFAIL(qPrintable(message));
            }
        });
        dialogGuard.start(50);
        auto &server = *window.findChild<McpServer *>();
        QString error;
        QVERIFY(server.start(0, error));
        auto list = rpc(server, "tools/list")["result"].toObject()["tools"].toArray();
        QVERIFY(list.size() >= 25);
        QCOMPARE(list, server.catalog());
        QSet<QString> names;
        for (const auto &value : list) {
            const auto spec = value.toObject();
            const auto name = spec["name"].toString();
            QVERIFY(!name.isEmpty() && !names.contains(name));
            names.insert(name);
            QCOMPARE(spec["inputSchema"].toObject()["type"].toString(), "object");
            auto invalid
                = rpc(server, "tools/call", { { "name", name }, { "arguments", Obj { { "unknown", true } } } });
            QCOMPARE(invalid["error"].toObject()["code"].toInt(), -32602);
        }
        QVERIFY(call(server, "editor_read")["isError"].toBool());
        QVERIFY(!output(server, "command_list")["items"].toArray().isEmpty());
        const auto commands = output(server, "command_list", { { "query", "Minimap" } })["items"].toArray();
        QCOMPARE(commands.size(), 1);
        const auto cmd = commands.first().toObject();
        QVERIFY(output(server, "command_run", { { "id", cmd["id"] } })["queued"].toBool());
        QTRY_COMPARE(QSettings().value("editor_minimap").toBool(), !cmd["checked"].toBool());
        QVERIFY(project.isValid());
        QCOMPARE(
            output(server, "project_open", { { "path", project.path() } })["project"].toString(), project.path());
        QVERIFY(call(server, "project_create", { { "path", "../outside.txt" } })["isError"].toBool());
        const auto path = project.filePath("notes.txt");
        QCOMPARE(output(server, "project_create", { { "path", "notes.txt" }, { "text", "hello\nworld" } })["path"]
                     .toString(),
            path);
        QVERIFY(call(server, "project_create", { { "path", "notes.txt" } })["isError"].toBool());
        auto opened = output(server, "editor_open", { { "path", "notes.txt" }, { "line", 2 } });
        QCOMPARE(opened["line"].toInt(), 2);
        Obj edit { { "path", path }, { "revision", opened["revision"] }, { "start", 0 }, { "end", 5 },
            { "text", "changed" } };
        auto changed = output(server, "editor_replace", edit);
        QVERIFY(changed["modified"].toBool());
        QVERIFY(call(server, "editor_replace", edit)["isError"].toBool());
        QCOMPARE(output(server, "editor_read")["text"].toString(), "changed\nworld");
        QVERIFY(call(server, "tab_select", { { "id", path }, { "close", true } })["isError"].toBool());
        const Obj saveArgs { { "path", path }, { "revision", changed["revision"] } };
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("external"), 8);
        file.close();
        QVERIFY(call(server, "editor_save", saveArgs)["isError"].toBool());
        QVERIFY(output(server, "editor_read")["modified"].toBool());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), "external");
        file.close();
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("hello\nworld"), 11);
        file.close();
        auto saved = output(server, "editor_save", saveArgs);
        QVERIFY(saved.contains("modified") && !saved["modified"].toBool());
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), "changed\nworld");
        file.close();
        QVERIFY(!call(server, "tab_select", { { "id", path }, { "close", true } })["isError"].toBool());
        const auto job = output(server, "project_search", { { "query", "world" } });
        QVERIFY(!job["jobId"].toString().isEmpty());
        QTRY_COMPARE(
            output(server, "task_status", { { "jobId", job["jobId"] } })["status"].toString(), "succeeded");
        auto rows
            = output(server, "task_status", { { "jobId", job["jobId"] } })["result"].toObject()["items"].toArray();
        QCOMPARE(rows.size(), 1);
        QCOMPARE(rows.first().toObject()["line"].toInt(), 2);
        auto operation = output(server, "project_manage",
            { { "path", "notes.txt" }, { "confirm", "notes.txt" }, { "operation", "rename" },
                { "destination", "renamed.txt" } });
        QVERIFY(QFileInfo(operation["destination"].toString()).isFile());
        server.stop();
        QVERIFY(server.start(0, error));
        QVERIFY(call(server, "task_status", { { "jobId", job["jobId"] } })["isError"].toBool());
    }
    void sdk()
    {
        if (!qEnvironmentVariableIsSet("APKSTUDIO_MCP_SDK"))
            QSKIP("Set APKSTUDIO_MCP_SDK to the TypeScript SDK package directory.");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow window({ });
        auto &server = *window.findChild<McpServer *>();
        QString error;
        QVERIFY(server.start(0, error));
        QProcess client;
        client.setProcessChannelMode(QProcess::MergedChannels);
        const auto apk = QFINDTESTDATA("fixtures/hello/hello.apk");
        QVERIFY(!apk.isEmpty());
        client.start("node", { QFINDTESTDATA("mcpclient.mjs"), server.endpoint(), dir.path(), apk });
        QVERIFY(client.waitForStarted());
        QTRY_VERIFY_WITH_TIMEOUT(client.state() == QProcess::NotRunning, 100000);
        auto log = client.readAll();
        qInfo().noquote() << log;
        QVERIFY2(client.exitCode() == 0, log.constData());
    }
};
QTEST_MAIN(McpTests)
#include "mcptests.moc"
