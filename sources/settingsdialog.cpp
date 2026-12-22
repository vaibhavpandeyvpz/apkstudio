#include <QHBoxLayout>
#include <QScrollArea>
#include "studio.h"
#include "settingsdialog.h"

SettingsDialog::SettingsDialog(const int page, QWidget *parent)
    : QDialog(parent)
{
    auto layout = Studio::dialogLayout(this);
    layout->addLayout(buildForm());
    layout->addWidget(buildButtonBox());
    setAttribute(Qt::WA_DeleteOnClose);
    resize(800, 500);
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
    layout->setSpacing(14);
    layout->addWidget(m_OptionsList = new QListWidget(this), 1);
    m_OptionsList->setObjectName("SettingsNav");
    m_OptionsList->setAccessibleName(tr("Settings categories"));
    m_OptionsList->setIconSize(QSize(18, 18));
    m_OptionsList->setFixedWidth(qMax(180, fontMetrics().horizontalAdvance(tr("Appearance")) + 56));
    m_OptionsList->addItem(new QListWidgetItem(Studio::icon("palette"), tr("Appearance")));
    m_OptionsList->addItem(new QListWidgetItem(Studio::icon("terminal"), tr("Binaries")));
    m_OptionsList->addItem(new QListWidgetItem(Studio::icon("signature"), tr("Signing")));
    m_OptionsList->setCurrentRow(0);
    layout->addWidget(m_WidgetStack = new QStackedWidget(this), 3);
    auto addPage = [this](QWidget *page) {
        auto area = new QScrollArea;
        area->setFrameShape(QFrame::NoFrame);
        area->setWidgetResizable(true);
        page->layout()->setContentsMargins(4, 4, 4, 4);
        area->setWidget(page);
        m_WidgetStack->addWidget(area);
    };
    addPage(m_AppearanceSettingsWidget = new AppearanceSettingsWidget);
    addPage(m_BinarySettingsWidget = new BinarySettingsWidget);
    addPage(m_SigningConfigWidget = new SigningConfigWidget);
    connect(m_OptionsList, &QListWidget::currentRowChanged, m_WidgetStack, &QStackedWidget::setCurrentIndex);
    return layout;
}
