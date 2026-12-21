#include "toolupdates.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QXmlStreamReader>

using Tool = ToolDownloadWorker;

ToolUpdates::ToolUpdates(QWidget *parent) : QObject(parent), m_Window(parent)
{
}

QVersionNumber ToolUpdates::version(QString text)
{
    static const QRegularExpression pattern(R"(^v?(\d+(?:\.\d+)+)(?:[-+].*)?$)");
    return QVersionNumber::fromString(pattern.match(text.trimmed()).captured(1));
}

QVersionNumber ToolUpdates::parseRelease(Tool::ToolType tool, const QByteArray &data, int javaMajor)
{
    if (tool == Tool::Java) {
        // Compare only releases in the installed JDK feature line.
        const auto pattern = QRegularExpression(QString(R"(microsoft-jdk-(%1(?:\.\d+)+)-)").arg(javaMajor));
        return version(pattern.match(QString::fromUtf8(data)).captured(1));
    }
    if (tool == Tool::Adb) {
        QXmlStreamReader xml(data);
        while (!xml.atEnd()) {
            xml.readNext();
            if (!xml.isStartElement() || xml.name() != u"remotePackage"
                    || xml.attributes().value("path") != u"platform-tools") {
                continue;
            }
            int major = 0, minor = 0, micro = 0;
            bool stable = false;
            while (xml.readNextStartElement()) {
                if (xml.name() == u"revision") {
                    while (xml.readNextStartElement()) {
                        if (xml.name() == u"major") {
                            major = xml.readElementText().toInt();
                        } else if (xml.name() == u"minor") {
                            minor = xml.readElementText().toInt();
                        } else if (xml.name() == u"micro") {
                            micro = xml.readElementText().toInt();
                        } else {
                            xml.skipCurrentElement();
                        }
                    }
                } else {
                    if (xml.name() == u"channelRef") {
                        stable = xml.attributes().value("ref") == u"channel-0";
                    }
                    xml.skipCurrentElement();
                }
            }
            if (!xml.hasError() && stable && major > 0) {
                return QVersionNumber(major, minor, micro);
            }
        }
        return {};
    }
    const auto json = QJsonDocument::fromJson(data).object();
    if (json["draft"].toBool() || json["prerelease"].toBool()) {
        return {};
    }
    return version(json["tag_name"].toString());
}

void ToolUpdates::check(const QMap<QString, QString> &versions, bool manual)
{
    if (m_Pending) {
        m_Manual |= manual;
        return;
    }
    QSettings settings;
    const auto now = QDateTime::currentSecsSinceEpoch();
    const auto last = settings.value("last_tool_check").toLongLong();
    if (!manual && (!settings.value("check_tool_updates", true).toBool() || (now >= last && now - last < 86400))) {
        return;
    }
    m_Manual = manual;
    m_Updates.clear();
    m_Failed.clear();
    struct Source {
        Tool::ToolType tool;
        QString key;
        QString name;
    };
    const QList<Source> sources{
        {Tool::Apktool, "apktool", "Apktool"}, {Tool::Jadx, "jadx", "JADX"},
        {Tool::UberApkSigner, "uas", "Uber APK Signer"}, {Tool::Adb, "platform_tools", "Android Platform Tools"},
        {Tool::Java, "java", "Microsoft OpenJDK"}
    };
    for (const auto &source : sources) {
        auto installed = version(versions.value(source.key));
        if (installed.isNull()) {
            continue;
        }
        const QString repo = Tool::releaseRepository(source.tool);
        QString feed = "https://api.github.com/repos/" + repo + "/releases/latest";
        QString page = "https://github.com/" + repo + "/releases/latest";
        if (source.tool == Tool::Java) {
            feed = page = "https://learn.microsoft.com/en-us/java/openjdk/download";
        } else if (source.tool == Tool::Adb) {
            feed = "https://dl.google.com/android/repository/repository2-1.xml";
            page = "https://developer.android.com/tools/releases/platform-tools";
        }
        QNetworkRequest request{QUrl(feed)};
        request.setRawHeader("User-Agent", "APK Studio");
        request.setTransferTimeout(15000);
        auto reply = m_Network.get(request);
        ++m_Pending;
        connect(reply, &QNetworkReply::finished, this, [this, source, installed, page, reply] {
            const auto latest = reply->error() == QNetworkReply::NoError
                ? parseRelease(source.tool, reply->readAll(), installed.majorVersion()) : QVersionNumber();
            reply->deleteLater();
            if (latest.isNull()) {
                m_Failed << source.name;
            } else if (latest.normalized() > installed.normalized()) {
                m_Updates << QString("<a href=\"%1\">%2</a> &nbsp; %3 &rarr; %4")
                                 .arg(page, source.name, installed.toString(), latest.toString());
            }
            if (--m_Pending == 0) {
                report();
            }
        });
    }
    if (m_Pending) {
        settings.setValue("last_tool_check", now);
    } else if (manual) {
        QMessageBox::information(m_Window, tr("Tool updates"), tr("No supported tool versions detected. Check Settings or wait for version detection."));
    }
}

void ToolUpdates::report()
{
    if (!m_Manual && (m_Updates.isEmpty() || !QSettings().value("check_tool_updates", true).toBool())) {
        return;
    }
    auto box = new QMessageBox(QMessageBox::Information, tr("Tool updates"), {}, QMessageBox::Close, m_Window);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setTextFormat(Qt::RichText);
    box->setTextInteractionFlags(Qt::TextBrowserInteraction);
    QString message;
    if (!m_Updates.isEmpty()) {
        message = tr("New releases are available. Select a tool to view its release page.") + "<br><br>" + m_Updates.join("<br>");
    } else if (m_Failed.isEmpty()) {
        message = tr("No updates found for detected tools.");
    } else {
        message = tr("The update check was incomplete.");
    }
    if (!m_Failed.isEmpty()) {
        message += "<br><br>" + tr("Could not check %1.").arg(m_Failed.join(", "));
    }
    box->setText(message);
    box->setWindowModality(Qt::NonModal);
    box->show();
}
