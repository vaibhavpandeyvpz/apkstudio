#include <QHBoxLayout>
#include "studio.h"
#include "settingsdialog.h"

SettingsDialog::SettingsDialog(const int page, QWidget *parent)
    : QDialog(parent)
{
    auto layout = new QVBoxLayout(this);
    layout->addLayout(buildForm());
    layout->addWidget(buildButtonBox());
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);
    setAttribute(Qt::WA_DeleteOnClose);
    resize(760, 430);
    setWindowTitle(tr("Settings"));
    if (page != 0) {
        m_OptionsList->setCurrentRow(page);
    }
}

QWidget *SettingsDialog::buildButtonBox()
{
    m_ButtonBox = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(m_ButtonBox, &QDialogButtonBox::accepted, m_AppearanceSettingsWidget, &AppearanceSettingsWidget::save);
    connect(m_ButtonBox, &QDialogButtonBox::accepted, m_BinarySettingsWidget, &BinarySettingsWidget::save);
    connect(m_ButtonBox, &QDialogButtonBox::accepted, m_SigningConfigWidget, &SigningConfigWidget::save);
    connect(m_ButtonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_ButtonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    return m_ButtonBox;
}

QLayout *SettingsDialog::buildForm()
{
    auto layout = new QHBoxLayout;
    layout->addWidget(m_OptionsList = new QListWidget(this), 1);
    m_OptionsList->setObjectName("SettingsNav");
    m_OptionsList->setAccessibleName(tr("Settings categories"));
    m_OptionsList->setIconSize(QSize(18, 18));
    m_OptionsList->setMinimumWidth(160);
    m_OptionsList->addItem(new QListWidgetItem(Studio::icon("palette"), tr("Appearance")));
    m_OptionsList->addItem(new QListWidgetItem(Studio::icon("terminal"), tr("Binaries")));
    m_OptionsList->addItem(new QListWidgetItem(Studio::icon("signature"), tr("Signing")));
    m_OptionsList->setCurrentRow(0);
    layout->addWidget(m_WidgetStack = new QStackedWidget(this), 3);
    m_WidgetStack->addWidget(m_AppearanceSettingsWidget = new AppearanceSettingsWidget(this));
    m_WidgetStack->addWidget(m_BinarySettingsWidget = new BinarySettingsWidget(this));
    m_WidgetStack->addWidget(m_SigningConfigWidget = new SigningConfigWidget(this));
    connect(m_OptionsList, &QListWidget::currentRowChanged, m_WidgetStack, &QStackedWidget::setCurrentIndex);
    return layout;
}
