#include <QLabel>
#include <QFontComboBox>
#include "studio.h"
#include <QFormLayout>
#include <QHBoxLayout>
#include <QSettings>
#include "appearancesettingswidget.h"

AppearanceSettingsWidget::AppearanceSettingsWidget(QWidget *parent)
    : QWidget(parent)
{
    setLayout(buildForm());
}

QLayout *AppearanceSettingsWidget::buildForm()
{
    auto layout = Studio::form();
    layout->addRow(Studio::heading(tr("Interface")));
    auto themes = new QHBoxLayout();
    themes->setSpacing(16);
    QRadioButton *light = new QRadioButton(tr("Light"), this);
    auto system = new QRadioButton(tr("System"),this);
    system->setObjectName("SystemTheme");
    themes->addWidget(system);
    themes->addWidget(light);
    themes->addWidget(m_RadioThemeDark = new QRadioButton(tr("Dark"), this));
    light->setIcon(Studio::icon("light_mode"));
    m_RadioThemeDark->setIcon(Studio::icon("dark_mode"));
    themes->addStretch();
    layout->addRow(tr("Theme"), themes);
    auto accent = new QComboBox;
    accent->setObjectName("Accent");
    accent->addItems({tr("Android green"),tr("Indigo"),tr("Teal"),tr("Amber")});
    accent->setCurrentIndex(QSettings().value("accent",0).toInt());
    layout->addRow(tr("Accent"),accent);
    layout->addRow(tr("Interface density"), m_Density = new QComboBox(this));
    m_Density->addItems({tr("Comfortable"), tr("Compact")});
    layout->addRow(QString(), m_ReduceMotion = new QCheckBox(tr("Reduce motion"), this));
    layout->addRow(Studio::heading(tr("Code editor")));
    layout->addRow(tr("Editor font"), m_ComboEditorFont = new QFontComboBox(this));
    layout->addRow(tr("Font size"), m_SpinEditorFontSize = new QSpinBox(this));
    m_SpinEditorFontSize->setMinimum(8);
    m_SpinEditorFontSize->setSingleStep(1);
    m_SpinEditorFontSize->setSuffix(tr(" pt"));
    layout->addRow(QString(), m_CheckShowWhitespaces = new QCheckBox(tr("Show spaces and tabs"), this));
    QSettings settings;
    m_Density->setCurrentIndex(settings.value("compact", false).toBool() ? 1 : 0);
    m_ReduceMotion->setChecked(settings.value("reduce_motion", false).toBool());
    const bool dark = settings.value("dark_theme", Studio::dark()).toBool();
    if (!settings.contains("dark_theme")) system->setChecked(true);
    else if (dark) {
        m_RadioThemeDark->setChecked(true);
    } else {
        light->setChecked(true);
    }
    m_ComboEditorFont->setCurrentText(Studio::editorFont().family());
    m_SpinEditorFontSize->setValue(Studio::editorFont().pointSize());
    m_CheckShowWhitespaces->setChecked(settings.value("editor_whitespaces", false).toBool());
    return layout;
}

void AppearanceSettingsWidget::save()
{
    QSettings settings;
    settings.setValue("compact", m_Density->currentIndex() == 1);
    settings.setValue("reduce_motion", m_ReduceMotion->isChecked());
    if (findChild<QRadioButton *>("SystemTheme")->isChecked()) settings.remove("dark_theme");
    else settings.setValue("dark_theme", m_RadioThemeDark->isChecked());
    settings.setValue("accent",findChild<QComboBox *>("Accent")->currentIndex());
    settings.setValue("editor_font", m_ComboEditorFont->currentText());
    settings.setValue("editor_font_size", m_SpinEditorFontSize->value());
    settings.setValue("editor_whitespaces", m_CheckShowWhitespaces->isChecked());
    settings.sync();
}
