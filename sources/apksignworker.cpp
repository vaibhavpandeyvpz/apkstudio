#include <QDebug>
#include <QSettings>
#include <QTemporaryDir>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QDir>
#include <QThread>
#include "apksignworker.h"
#include "processutils.h"

ApkSignWorker::ApkSignWorker(const QString &apk, const QString &keystore, const QString &keystorePassword, const QString &alias, const QString &aliasPassword, const bool zipalign, QObject *parent)
    : QObject(parent), m_Apk(apk), m_Keystore(keystore), m_KeystorePassword(keystorePassword), m_Alias(alias), m_AliasPassword(aliasPassword), m_Zipalign(zipalign)
{
}

bool ApkSignWorker::signConfigured(const QString &path)
{
    QSettings settings;
    const auto key = settings.value("signing_keystore").toString();
    const auto alias = settings.value("signing_alias").toString();
    if (key.isEmpty() != alias.isEmpty()) {
        return false;
    }
    ApkSignWorker worker(path, key, settings.value("signing_keystore_password").toString(),
                         alias, settings.value("signing_alias_password").toString(),
                         settings.value("signing_zipalign", true).toBool());
    return worker.sign();
}

bool ApkSignWorker::signExisting(const QString &path, QString &error)
{
    // Build and merge already sign disposable outputs. An existing APK must
    // survive cancellation, tool failures and concurrent changes on disk.
    const QFileInfo info(path);
    error = tr("Cannot create a working copy of the APK.");
    if (!info.isFile() || info.isSymLink() || info.size() <= 0) return false;
    QTemporaryDir stage(info.dir().filePath(".sign-XXXXXX"));
    if (!stage.isValid()) return false;
    const auto staged = stage.filePath("app.apk");
    if (!QFile::copy(path, staged)) return false;
    const auto digest = [](const QString &fileName) {
        QFile file(fileName);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file) || file.error() != QFile::NoError)
            return QByteArray();
        return hash.result();
    };
    const auto original = digest(staged);
    if (original.isEmpty()) return false;
    error = tr("Signing failed. Check the keystore, alias and console.");
    if (!signConfigured(staged)) return false;
    QFile signedFile(staged);
    QSaveFile output(path);
    error = tr("Could not save the signed APK. The original was preserved.");
    if (!signedFile.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)) return false;
    while (!signedFile.atEnd()) {
        if (QThread::currentThread()->isInterruptionRequested()) return false;
        const auto chunk = signedFile.read(1024 * 1024);
        if (chunk.isEmpty() || output.write(chunk) != chunk.size()) return false;
    }
    if (signedFile.error() != QFile::NoError || output.pos() != signedFile.size()) return false;
    if (QFileInfo(path).isSymLink() || digest(path) != original) {
        error = tr("The APK changed during signing. Review it and try again.");
        return false;
    }
    if (QThread::currentThread()->isInterruptionRequested() || !output.commit()) return false;
    error.clear();
    return true;
}

bool ApkSignWorker::sign()
{
    emit started();
#ifdef QT_DEBUG
    qDebug() << "Signing" << m_Apk;
#endif
    const QString java = ProcessUtils::javaExe();
    const QString uas = ProcessUtils::uberApkSignerJar();
    if (java.isEmpty() || uas.isEmpty()) {
        emit signFailed(m_Apk);
        emit finished();
        return false;
    }
    QString heap("-Xmx%1m");
    heap = heap.arg(QString::number(ProcessUtils::javaHeapSize()));
    QStringList args;
    args << heap << "-jar" << uas;
    args << "-a" << m_Apk << "--allowResign" << "--overwrite";
    if (!m_Keystore.isEmpty() && !m_Alias.isEmpty()) {
        args << "--ks" << m_Keystore;
        args << "--ksPass" << m_KeystorePassword;
        args << "--ksAlias" << m_Alias;
        args << "--ksKeyPass" << m_AliasPassword;
    }
    if (!m_Zipalign) {
        args << "--skipZipAlign";
    }
    ProcessResult result = ProcessUtils::runCommand(java, args);
#ifdef QT_DEBUG
    qDebug() << "Uber APK Signer returned code" << result.code;
#endif
    const QFileInfo output(m_Apk);
    if (result.code != 0 || !output.isFile() || output.isSymLink() || output.size() <= 0) {
        emit signFailed(m_Apk);
        emit finished();
        return false;
    }
    emit signFinished(m_Apk);
    emit finished();
    return true;
}
