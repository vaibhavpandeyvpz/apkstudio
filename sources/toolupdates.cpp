#include "toolupdates.h"
#include "tooldownloaddialog.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QJsonArray>
#include <QVBoxLayout>
#include <QPushButton>
#include <QSysInfo>
#include <QTextDocumentFragment>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <QXmlStreamReader>
#include <utility>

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
    m_Releases.clear();
    m_Tools.clear();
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
            const auto bytes = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
            const auto latest = parseRelease(source.tool, bytes, installed.majorVersion());
            reply->deleteLater();
            if (latest.isNull()) {
                m_Failed << source.name;
            } else if (latest.normalized() > installed.normalized()) {
                m_Tools << source.tool;
                m_Releases.insert(source.tool, release(source.tool, bytes, latest));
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

Tool::Release ToolUpdates::release(Tool::ToolType tool, const QByteArray &data, const QVersionNumber &latest)
{
    Tool::Release result{latest.toString(), {}, {}};
#ifdef Q_OS_WIN
    const QString platform = "windows";
#elif defined(Q_OS_MACOS)
    const QString platform = "darwin";
#else
    const QString platform = "linux";
#endif
    if (tool == Tool::Adb) {
        result.url = "https://dl.google.com/android/repository/platform-tools-latest-" + platform + ".zip";
    } else if (tool == Tool::Java) {
        // Use a private portable JDK, never a system-wide MSI or PKG upgrade.
        const auto cpu = QSysInfo::currentCpuArchitecture();
        if (cpu != "x86_64" && cpu != "arm64") {
            return result;
        }
        const auto suffix = (platform == "darwin" ? "macos" : platform)
            + (cpu == "arm64" ? "-aarch64" : "-x64") + (platform == "windows" ? ".zip" : ".tar.gz");
        const QRegularExpression archive("https://aka\\.ms/download-jdk/microsoft-jdk-"
            + QRegularExpression::escape(result.version) + "(?:-\\d+)?-" + QRegularExpression::escape(suffix));
        result.url = archive.match(QString::fromUtf8(data)).captured();
    } else {
        const auto repo = Tool::releaseRepository(tool);
        const auto prefix = "https://github.com/" + repo + "/releases/download/";
        const auto names = tool == Tool::Apktool ? QStringList{"apktool_" + result.version + ".jar"}
            : tool == Tool::UberApkSigner ? QStringList{"uber-apk-signer-" + result.version + ".jar"}
            : QStringList{"jadx-" + result.version + ".zip", "jadx-" + result.version + "-" + platform + ".zip"};
        const auto assets = QJsonDocument::fromJson(data).object()["assets"].toArray();
        for (const auto &name : names) {
            for (const auto &value : assets) {
                const auto asset = value.toObject();
                const QString url = asset["browser_download_url"].toString();
                if (url.startsWith(prefix, Qt::CaseInsensitive) && QUrl(url).fileName() == name) {
                    result.url = url;
                    const QString digest = asset["digest"].toString();
                    if (digest.startsWith("sha256:")) {
                        result.sha256 = digest.mid(7).toLatin1().toLower();
                    }
                    return result;
                }
            }
        }
    }
    return result;
}

void ToolUpdates::report()
{
    if (!m_Manual && (m_Updates.isEmpty() || !QSettings().value("check_tool_updates", true).toBool())) {
        return;
    }
    auto dialog = new QDialog(m_Window);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Tool updates"));
    dialog->setMinimumWidth(460);
    auto layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(12);
    auto message = new QLabel(dialog);
    message->setWordWrap(true);
    message->setText(m_Updates.isEmpty()
        ? (m_Failed.isEmpty() ? tr("No updates found for detected tools.") : tr("The update check was incomplete."))
        : tr("Choose upgrades to install for APK Studio. Current installations will remain on disk. Select a tool name for release notes."));
    layout->addWidget(message);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    auto install = buttons->addButton(tr("Install selected"), QDialogButtonBox::AcceptRole);
    install->setVisible(!m_Tools.isEmpty());
    install->setEnabled(false);
    QMap<Tool::ToolType, QCheckBox *> choices;
    for (int i = 0; i < m_Tools.size(); ++i) {
        const auto tool = m_Tools.at(i);
        auto row = new QHBoxLayout;
        auto check = new QCheckBox(dialog);
        auto detail = new QLabel(m_Updates.at(i), dialog);
        detail->setOpenExternalLinks(true);
        detail->setTextInteractionFlags(Qt::TextBrowserInteraction);
        check->setAccessibleName(QTextDocumentFragment::fromHtml(detail->text()).toPlainText());
        check->setEnabled(!m_Releases.value(tool).url.isEmpty());
        row->addWidget(check);
        row->addWidget(detail, 1);
        if (!check->isEnabled()) {
            row->addWidget(new QLabel(tr("Manual download"), dialog));
        }
        layout->addLayout(row);
        choices.insert(tool, check);
        connect(check, &QCheckBox::toggled, dialog, [dialog, install] {
            for (auto box : dialog->findChildren<QCheckBox *>()) {
                if (box->isChecked()) {
                    install->setEnabled(true);
                    return;
                }
            }
            install->setEnabled(false);
        });
    }
    if (!m_Failed.isEmpty()) {
        layout->addWidget(new QLabel(tr("Could not check %1.").arg(m_Failed.join(", ")), dialog));
    }
    int available = 0;
    for (const auto check : std::as_const(choices)) {
        available += check->isEnabled();
    }
    if (available > 1) {
        auto select = buttons->addButton(tr("Select all"), QDialogButtonBox::ActionRole);
        connect(select, &QPushButton::clicked, dialog, [choices] {
            for (const auto check : choices) {
                check->setChecked(check->isEnabled());
            }
        });
    }
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(install, &QPushButton::clicked, dialog, [this, dialog, choices, releases = m_Releases] {
        QList<Tool::ToolType> tools;
        for (auto it = choices.cbegin(); it != choices.cend(); ++it) {
            if (it.value()->isChecked()) {
                tools << it.key();
            }
        }
        ToolDownloadDialog download(tools, dialog, releases);
        download.exec();
        if (!download.downloadedPaths().isEmpty()) {
            emit installed();
        }
        dialog->accept();
    });
    dialog->show();
}
