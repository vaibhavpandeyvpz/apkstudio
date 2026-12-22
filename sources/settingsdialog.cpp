#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QScreen>
#include "studio.h"
#include "settingsdialog.h"
#include "fileassociations.h"

SettingsDialog::SettingsDialog(const int page, QWidget *parent)
    : QDialog(parent)
{
    auto layout = Studio::dialogLayout(this);
    auto search = new QLineEdit;
    search->setPlaceholderText(tr("Search settings…"));
    search->addAction(Studio::icon("search"),QLineEdit::LeadingPosition);
    search->setClearButtonEnabled(true);
    layout->addWidget(search);
    layout->addLayout(buildForm());
    auto empty = new QLabel(tr("No settings match. Try another term or clear the search."));
    empty->hide();
    layout->addWidget(empty);
    connect(search,&QLineEdit::textChanged,this,[this,empty](const QString &query) {
        const auto term = query.trimmed();
        int first = -1;
        for (int i=0; i<m_OptionsList->count(); ++i) {
            auto item = m_OptionsList->item(i);
            auto page = m_WidgetStack->widget(i);
            bool match = item->text().contains(term,Qt::CaseInsensitive);
            for (auto label : page->findChildren<QLabel *>())
                match |= label->text().contains(term,Qt::CaseInsensitive);
            for (auto button : page->findChildren<QAbstractButton *>())
                match |= button->text().contains(term,Qt::CaseInsensitive);
            for (auto combo : page->findChildren<QComboBox *>()) {
                if (combo->objectName()!="Accent") continue;
                for (int j=0; j<combo->count(); ++j) match |= combo->itemText(j).contains(term,Qt::CaseInsensitive);
            }
            for (auto box : page->findChildren<QLineEdit *>())
                match |= box->placeholderText().contains(term,Qt::CaseInsensitive);
            item->setHidden(!match);
            if (match && first<0) first=i;
        }
        empty->setVisible(first<0);
        m_WidgetStack->setVisible(first>=0);
        if (first>=0 && (!m_OptionsList->currentItem() || m_OptionsList->currentItem()->isHidden()))
            m_OptionsList->setCurrentRow(first);
    });
    layout->addWidget(buildButtonBox());
    setAttribute(Qt::WA_DeleteOnClose);
    // Fit the appearance preview on desktop displays. Pages still scroll on smaller screens.
    const auto available = screen()->availableGeometry().size() - QSize(40, 64);
    const int height = qMax(500, m_AppearanceSettingsWidget->sizeHint().height() + 138);
    resize(QSize(800, height).boundedTo(available));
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
    m_OptionsList->setFixedWidth(qMax(180, fontMetrics().horizontalAdvance(tr("File associations")) + 56));
    m_OptionsList->addItem(new QListWidgetItem(Studio::icon("palette"), tr("Appearance")));
    m_OptionsList->addItem(new QListWidgetItem(Studio::icon("terminal"), tr("Binaries")));
    m_OptionsList->addItem(new QListWidgetItem(Studio::icon("signature"), tr("Signing")));
    m_OptionsList->addItem(new QListWidgetItem(Studio::icon("file_open"), tr("File associations")));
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
    addPage(FileAssociations::page());
    connect(m_OptionsList, &QListWidget::currentRowChanged, m_WidgetStack, &QStackedWidget::setCurrentIndex);
    return layout;
}
