#include <QLabel>
#include <QFontComboBox>
#include "studio.h"
#include <QFormLayout>
#include <QHBoxLayout>
#include <QSettings>
#include <QApplication>
#include <QStyleHints>
#include <QPainter>
#include "appearancesettingswidget.h"

namespace {
// Preview pending choices without changing the application palette or saved editor font.
class EditorSample final : public QWidget
{
public:
    EditorSample()
    {
        setObjectName("EditorSample");
        setAccessibleName(tr("Editor preview"));
        setMinimumHeight(100);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void display(const QMap<QString, QString> &colors, const QFont &editor, bool compact, bool spaces)
    {
        theme = colors;
        code = editor;
        showSpaces = spaces;
        header = fontMetrics().height() + (compact ? 8 : 14);
        setFixedHeight(header + 3 * qMin(40, QFontMetrics(code).height()) + 16);
        update();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto color = [this](const QString &key) { return QColor(theme.value(key)); };
        const QRectF bounds = QRectF(rect()).adjusted(.5, .5, -.5, -.5);
        p.setPen(color("@border"));
        p.setBrush(color("@chrome"));
        p.drawRoundedRect(bounds, 6, 6);
        p.setClipRect(rect().adjusted(1, 1, -1, -1));
        const auto title = QStringLiteral("MainActivity.smali");
        const int tabWidth = fontMetrics().horizontalAdvance(title) + 28;
        p.fillRect(1, 1, tabWidth, header, color("@base"));
        p.fillRect(1, header - 2, tabWidth, 2, color("@accent"));
        p.setPen(color("@text"));
        p.drawText(QRect(1, 0, tabWidth, header), Qt::AlignCenter, title);
        p.setPen(color("@muted"));
        p.drawText(QRect(tabWidth + 10, 0, width() - tabWidth - 22, header),
                   Qt::AlignRight | Qt::AlignVCenter, tr("Preview"));
        p.fillRect(1, header, width()-2, height()-header-1, color("@base"));
        p.setFont(code);
        const int h = QFontMetrics(code).height();
        const int gutter = QFontMetrics(code).horizontalAdvance("0") + 24;
        const QStringList lines {".method public onStart()V", showSpaces ? "····return-void" : "    return-void", ".end method"};
        for (int row = 0; row < lines.size(); ++row) {
            const int y = header + 8 + row * h;
            if (row == 1) {
                p.fillRect(1, y, width()-2, h, color("@selection"));
                p.fillRect(1, y, 2, h, color("@accent"));
            }
            p.setPen(color(row == 1 ? "@accent" : "@muted"));
            p.drawText(QRect(0, y, gutter, h), Qt::AlignCenter, QString::number(row + 1));
            p.setPen(color("@text"));
            p.drawText(QRect(gutter + 6, y, width(), h), Qt::AlignLeft | Qt::AlignVCenter, lines[row]);
        }
    }

private:
    QMap<QString, QString> theme;
    QFont code;
    bool showSpaces = false;
    int header = 0;
};
}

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
    auto sample = new EditorSample;
    layout->addRow(sample);
    const auto preview = [this, sample, system, accent] {
        const bool dark = system->isChecked() ? qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark
                                               : m_RadioThemeDark->isChecked();
        auto font = m_ComboEditorFont->currentFont();
        font.setPointSize(m_SpinEditorFontSize->value());
        sample->display(Studio::themeColors(dark, accent->currentIndex()), font, m_Density->currentIndex() == 1,
                        m_CheckShowWhitespaces->isChecked());
    };
    for (auto theme : {system, light, m_RadioThemeDark})
        connect(theme, &QRadioButton::toggled, this, preview);
    connect(m_Density, &QComboBox::currentIndexChanged, this, preview);
    connect(accent, &QComboBox::currentIndexChanged, this, preview);
    connect(m_ComboEditorFont, &QFontComboBox::currentFontChanged, this, preview);
    connect(m_SpinEditorFontSize, &QSpinBox::valueChanged, this, preview);
    connect(m_CheckShowWhitespaces, &QCheckBox::toggled, this, preview);
    preview();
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
