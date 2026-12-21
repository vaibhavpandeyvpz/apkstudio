#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include "keystoregeneratedialog.h"
#include "tooltask.h"
#include "keystoregenerateworker.h"
#include "signingconfigwidget.h"

SigningConfigWidget::SigningConfigWidget(QWidget *parent)
    : QWidget(parent)
{
    setLayout(buildLayout());
    m_EditKeystore->selectAll();
    m_EditKeystore->setFocus();
}

QString SigningConfigWidget::alias() const
{
    return m_EditAlias->text();
}

QString SigningConfigWidget::aliasPassword() const
{
    return m_EditAliasPassword->text();
}

QLayout *SigningConfigWidget::buildLayout()
{
    auto layout = new QFormLayout(this);
    layout->setSpacing(10);
    layout->addRow(tr("Keystore"), m_EditKeystore = new QLineEdit(this));
    QPushButton* browseButton;
    QPushButton* generateButton;
    QHBoxLayout* child = new QHBoxLayout();
    child->addWidget(browseButton = new QPushButton(tr("Browse"), this));
    connect(browseButton, &QPushButton::pressed, this, &SigningConfigWidget::handleBrowseKeystore);
    child->addWidget(generateButton = new QPushButton(tr("Generate"), this));
    connect(generateButton, &QPushButton::pressed, this, &SigningConfigWidget::handleGenerateKeystore);
    auto empty = new QWidget(this);
    empty->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    child->addWidget(empty);
    layout->addRow("", child);
    layout->addRow(tr("Keystore password"), m_EditKeystorePassword = new QLineEdit(this));
    m_EditKeystorePassword->setEchoMode(QLineEdit::Password);
    layout->addRow(tr("Alias"), m_EditAlias = new QLineEdit(this));
    layout->addRow(tr("Alias password"), m_EditAliasPassword = new QLineEdit(this));
    m_EditAliasPassword->setEchoMode(QLineEdit::Password);
    layout->addRow(QString(), m_CheckZipalign = new QCheckBox(tr("Align APK before signing"), this));
    QSettings settings;
    m_EditKeystore->setText(settings.value("signing_keystore").toString());
    m_EditKeystorePassword->setText(settings.value("signing_keystore_password").toString());
    m_EditAlias->setText(settings.value("signing_alias").toString());
    m_EditAliasPassword->setText(settings.value("signing_alias_password").toString());
    m_CheckZipalign->setChecked(settings.value("signing_zipalign", true).toBool());
    return layout;
}

void SigningConfigWidget::handleBrowseKeystore()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Browse Java Keystore"));
    if (!path.isEmpty()) {
        m_EditKeystore->setText(QDir::toNativeSeparators(path));
    }
}

void SigningConfigWidget::save()
{
    QSettings settings;
    settings.setValue("signing_keystore", m_EditKeystore->text());
    settings.setValue("signing_keystore_password", m_EditKeystorePassword->text());
    settings.setValue("signing_alias", m_EditAlias->text());
    settings.setValue("signing_alias_password", m_EditAliasPassword->text());
    settings.setValue("signing_zipalign", m_CheckZipalign->isChecked());
    settings.sync();
}

QString SigningConfigWidget::keystore() const
{
    return m_EditKeystore->text();
}

QString SigningConfigWidget::keystorePassword() const
{
    return m_EditKeystorePassword->text();
}

bool SigningConfigWidget::zipalign() const
{
    return m_CheckZipalign->isChecked();
}

void SigningConfigWidget::handleGenerateKeystore()
{
    KeystoreGenerateDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    
    const auto path = dialog.keystorePath();
    const auto password = dialog.keystorePassword();
    const auto alias = dialog.alias();
    const auto keyPassword = dialog.aliasPassword();
    const auto validity = dialog.validity();
    const auto algorithm = dialog.keyAlgorithm();
    const auto size = dialog.keySize();
    QString error;
    const auto result = ToolTask::run(this, tr("Generating keystore"), [&](const ToolTask::Progress &report) {
        KeystoreGenerateWorker worker(path, password, alias, keyPassword, validity, algorithm, size);
        connect(&worker, &KeystoreGenerateWorker::generateProgress, &worker, report);
        connect(&worker, &KeystoreGenerateWorker::generateFailed, &worker, [&](const QString &message) { error = message; });
        worker.generate();
        return error.isEmpty();
    });
    if (result == ToolTask::Failed) {
        QMessageBox::critical(this, tr("Keystore generation failed"), error);
    } else if (result == ToolTask::Succeeded) {
        m_EditKeystore->setText(QDir::toNativeSeparators(path));
        m_EditKeystorePassword->setText(password);
        m_EditAlias->setText(alias);
        m_EditAliasPassword->setText(keyPassword);
        QMessageBox::information(this, tr("Keystore generated"), tr("Keystore generated successfully."));
    }
}
