#pragma once

#include <QMap>
#include <QNetworkAccessManager>
#include <QVersionNumber>
#include "tooldownloadworker.h"

class ToolUpdates : public QObject
{
    Q_OBJECT
public:
    explicit ToolUpdates(QWidget *parent);
    void check(const QMap<QString, QString> &versions, bool manual);
    static QVersionNumber parseRelease(ToolDownloadWorker::ToolType tool, const QByteArray &data, int javaMajor);
    static QVersionNumber version(QString text);
    static ToolDownloadWorker::Release release(ToolDownloadWorker::ToolType tool, const QByteArray &data,
                                               const QVersionNumber &latest);
signals:
    void installed();
private:
    void report();
    QMap<ToolDownloadWorker::ToolType, ToolDownloadWorker::Release> m_Releases;
    QList<ToolDownloadWorker::ToolType> m_Tools;
    QNetworkAccessManager m_Network;
    QWidget *m_Window;
    int m_Pending = 0;
    bool m_Manual = false;
    QStringList m_Updates;
    QStringList m_Failed;
};
