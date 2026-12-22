#include <QDir>
#include <QLabel>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QDesktopServices>
#include <QToolButton>
#include "studio.h"
#include <QSettings>
#include "binarysettingswidget.h"
#include "processutils.h"

BinarySettingsWidget::BinarySettingsWidget(QWidget *parent)
    : QWidget(parent)
{
    setLayout(buildForm());
}

QLayout *BinarySettingsWidget::buildForm()
{
    auto layout = Studio::form();
    layout->addRow(Studio::heading(tr("Tool paths")));
    const auto tool = [this, layout](const QString &name, QLineEdit *&field, auto browse, const QString &link) {
        auto row = new QHBoxLayout;
        row->setSpacing(2);
        field = new QLineEdit(this);
        field->setAccessibleName(name);
        row->addWidget(field, 1);
        auto choose = new QAction(Studio::icon("folder_open"), tr("Browse for %1").arg(name), this);
        connect(choose, &QAction::triggered, this, browse);
        row->addWidget(Studio::button(choose, this));
        auto download = new QAction(Studio::icon("open_in_new"), tr("Open %1 downloads in browser").arg(name), this);
        connect(download, &QAction::triggered, this, [link] { QDesktopServices::openUrl(QUrl(link)); });
        row->addWidget(Studio::button(download, this));
        layout->addRow(name, row);
        auto warning = new QLabel(tr("File not found. Choose a file or clear the path."), this);
        warning->setProperty("error", true);
        warning->setWordWrap(true);
        warning->hide();
        layout->addRow(QString(), warning);
        connect(field, &QLineEdit::textChanged, this, [field, warning](const QString &value) {
            const bool invalid = !value.trimmed().isEmpty() && !QFileInfo(value).isFile()
                && (value.contains('/') || value.contains('\\') || ProcessUtils::findInPath(value).isEmpty());
            field->setToolTip(value.toHtmlEscaped());
            warning->setVisible(invalid);
            Studio::fieldError(field, invalid ? warning->text() : QString());
        });
    };
    tool(tr("Java"), m_EditJavaExe, &BinarySettingsWidget::handleBrowseJava,
         "https://www.oracle.com/technetwork/java/javase/downloads/index.html");
    layout->addRow(tr("Java heap"), m_SpinJavaHeap = new QSpinBox(this));
    m_SpinJavaHeap->setRange(10, 65535);
    m_SpinJavaHeap->setSuffix(tr(" MB"));
    tool(tr("Apktool"), m_EditApktoolJar, &BinarySettingsWidget::handleBrowseApktool,
         "https://github.com/iBotPeaches/Apktool/releases");
    layout->addRow(QString(), m_CheckAapt2 = new QCheckBox(tr("Use AAPT2 with Apktool 2"), this));
    tool(tr("JADX"), m_EditJadxExe, &BinarySettingsWidget::handleBrowseJadx,
         "https://github.com/skylot/jadx/releases");
    tool(tr("ADB"), m_EditAdbExe, &BinarySettingsWidget::handleBrowseAdb,
         "https://developer.android.com/studio/releases/platform-tools");
    tool(tr("Uber APK Signer"), m_EditUberApkSignerJar, &BinarySettingsWidget::handleBrowseUberApkSigner,
         "https://github.com/patrickfav/uber-apk-signer/releases");
    QSettings settings;
    layout->addRow(tr("Updates"), m_Updates = new QCheckBox(tr("Check daily for tool updates"), this));
    m_Updates->setChecked(settings.value("check_tool_updates", true).toBool());
    m_Updates->setToolTip(tr("Fetch public release information without downloading or replacing tools."));
    auto adb = settings.value("adb_exe").toString();
    if (adb.isEmpty()) {
        m_EditAdbExe->setText(ProcessUtils::adbExe());
    } else {
        m_EditAdbExe->setText(adb);
    }
    m_EditApktoolJar->setText(settings.value("apktool_jar").toString());
    m_CheckAapt2->setChecked(settings.value("use_aapt2", true).toBool());
    m_EditJadxExe->setText(settings.value("jadx_exe").toString());
    // Keep automatic discovery dynamic when saving unrelated settings.
    m_EditJavaExe->setText(settings.value("java_exe").toString());
    m_EditJavaExe->setPlaceholderText(QDir::toNativeSeparators(ProcessUtils::javaExe()));
    m_EditJavaExe->setToolTip(tr("Choose a Java executable (Java 11 or newer for JADX), or leave blank to use JAVA_HOME or PATH."));
    m_EditJadxExe->setPlaceholderText(QDir::toNativeSeparators(ProcessUtils::jadxExe()));
    m_EditUberApkSignerJar->setText(settings.value("uas_jar").toString());
    m_SpinJavaHeap->setValue(ProcessUtils::javaHeapSize());
    return layout;
}

void BinarySettingsWidget::handleBrowseAdb()
{
    const QString path = QFileDialog::getOpenFileName(this,
#ifdef Q_OS_WIN
                                                      tr("Browse ADB (adb.exe)"),
#else
                                                      tr("Browse ADB"),
#endif
                                                      m_EditAdbExe->text()
#ifdef Q_OS_WIN
                                                      , tr("Executable File(s) (*.exe)")
#endif
                                                      );
    if (!path.isEmpty()) {
        m_EditAdbExe->setText(QDir::toNativeSeparators(path));
    }
}

void BinarySettingsWidget::handleBrowseApktool()
{
    const QString path = QFileDialog::getOpenFileName(this,
                                                      tr("Browse Apktool (apktool.jar)"),
                                                      m_EditApktoolJar->text(),
                                                      tr("JAR File(s) (*.jar)"));
    if (!path.isEmpty()) {
        m_EditApktoolJar->setText(QDir::toNativeSeparators(path));
    }
}

void BinarySettingsWidget::handleBrowseJadx()
{
    const QString path = QFileDialog::getOpenFileName(this,
#ifdef Q_OS_WIN
                                                      tr("Browse Jadx (jadx.bat)"),
#else
                                                      tr("Browse Jadx"),
#endif
                                                      m_EditJadxExe->text()
#ifdef Q_OS_WIN
                                                      , tr("Windows launchers (*.bat *.cmd *.exe)")
#endif
                                                      );
    if (!path.isEmpty()) {
        m_EditJadxExe->setText(QDir::toNativeSeparators(path));
    }
}

void BinarySettingsWidget::handleBrowseJava()
{
    const QString path = QFileDialog::getOpenFileName(this,
#ifdef Q_OS_WIN
                                                      tr("Browse Java (java.exe)"),
#else
                                                      tr("Browse Java"),
#endif
                                                      m_EditJavaExe->text()
#ifdef Q_OS_WIN
                                                      , tr("Executable File(s) (*.exe)")
#endif
                                                      );
    if (!path.isEmpty()) {
        m_EditJavaExe->setText(QDir::toNativeSeparators(path));
    }
}

void BinarySettingsWidget::handleBrowseUberApkSigner()
{
    const QString path = QFileDialog::getOpenFileName(this,
                                                      tr("Browse Uber APK Signer (uber-apk-signer.jar)"),
                                                      m_EditUberApkSignerJar->text(),
                                                      tr("JAR File(s) (*.jar)"));
    if (!path.isEmpty()) {
        m_EditUberApkSignerJar->setText(QDir::toNativeSeparators(path));
    }
}

void BinarySettingsWidget::save()
{
    QSettings settings;
    settings.setValue("adb_exe", m_EditAdbExe->text());
    settings.setValue("apktool_jar", m_EditApktoolJar->text());
    settings.setValue("jadx_exe", m_EditJadxExe->text());
    settings.setValue("java_exe", m_EditJavaExe->text());
    settings.setValue("check_tool_updates", m_Updates->isChecked());
    settings.setValue("use_aapt2", m_CheckAapt2->isChecked());
    settings.setValue("java_heap", m_SpinJavaHeap->value());
    settings.setValue("uas_jar", m_EditUberApkSignerJar->text());
    settings.sync();
}
