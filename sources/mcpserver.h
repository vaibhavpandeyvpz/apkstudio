#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QTcpServer>
#include <functional>

class McpServer final : public QObject
{
    Q_OBJECT
public:
    using Handler = std::function<QJsonObject(const QJsonObject &)>;
    explicit McpServer(QObject *parent = nullptr);
    ~McpServer() override;
    void add(const QString &name, const QString &description, const QJsonObject &properties,
        const QStringList &required, bool readOnly, Handler handler);
    bool start(quint16 port, QString &error);
    void stop();
    bool running() const { return m_Listener.isListening(); }
    QString endpoint() const;
    QString configuration() const;
    QJsonArray catalog() const;

signals:
    void stateChanged();
    void invoked(const QString &name, bool success);

private:
    struct Tool {
        QJsonObject spec;
        Handler handler;
    };
    QMap<QString, Tool> m_Tools;
    QTcpServer m_Listener;
    QSet<QTcpSocket *> m_Clients;
    void acceptConnections();
    void receive(QTcpSocket *socket, struct McpRequest &request);
    void dispatch(QTcpSocket *socket, const QMap<QByteArray, QByteArray> &headers, const QByteArray &body);
};
