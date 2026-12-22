#include <QLabel>
#include "studio.h"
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
    auto layout = Studio::form();
    layout->addRow(Studio::heading(tr("Signing credentials")));
    auto child = new QHBoxLayout;
    child->setSpacing(8);
    m_EditKeystore = new QLineEdit(this);
    m_EditKeystore->setAccessibleName(tr("Keystore"));
    m_EditKeystore->setPlaceholderText(tr("Default debug key"));
    child->addWidget(m_EditKeystore, 1);
    auto browse = new QPushButton(Studio::icon("folder_open"), tr("Browse…"), this);
    auto generate = new QPushButton(tr("Generate…"), this);
    for (auto button : {browse, generate}) {
        button->setAutoDefault(false);
        child->addWidget(button);
    }
    connect(browse, &QPushButton::clicked, this, &SigningConfigWidget::handleBrowseKeystore);
    connect(generate, &QPushButton::clicked, this, &SigningConfigWidget::handleGenerateKeystore);
    layout->addRow(tr("Keystore"), child);
    layout->addRow(tr("Keystore password"), m_EditKeystorePassword = new QLineEdit(this));
    m_EditKeystorePassword->setEchoMode(QLineEdit::Password);
    layout->addRow(tr("Alias"), m_EditAlias = new QLineEdit(this));
    layout->addRow(tr("Alias password"), m_EditAliasPassword = new QLineEdit(this));
    m_EditAliasPassword->setEchoMode(QLineEdit::Password);
    layout->addRow(Studio::heading(tr("APK alignment")));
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
