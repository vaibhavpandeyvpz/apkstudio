#include "studio.h"
#include "builddialog.h"
#include "apkrecompileworker.h"
#include <QCheckBox>
#include <QApplication>
#include <QToolButton>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSettings>

BuildDialog::BuildDialog(const QString &folder, int apktoolMajor, QWidget *parent, BuildMode mode)
    : QDialog(parent), m_Major(apktoolMajor)
{
    const bool deploy = mode == BuildMode::Deploy || mode == BuildMode::Run;
    const bool sign = mode == BuildMode::Sign;
    const bool configure = mode == BuildMode::Configure;
    setWindowTitle(tr("Build %1").arg(QDir(folder).dirName()));
    setMinimumWidth(540);
    auto layout = Studio::dialogLayout(this);
    auto form = Studio::form();
    layout->addLayout(form);
    form->addRow(Studio::heading(tr("Build configuration")));
    auto row = new QHBoxLayout;
    row->setSpacing(8);
    m_Presets = new QComboBox(this);
    m_Presets->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_Presets->setAccessibleName(tr("Build preset"));
    m_Presets->addItem(tr("Default"));
    m_Presets->addItem(tr("Clean rebuild"), QVariantMap{{"force", true}});
    const auto saved = QSettings().value("build_presets").toMap();
    for (auto it = saved.cbegin(); it != saved.cend(); ++it) {
        m_Presets->addItem(it.key(), it.value());
    }
    row->addWidget(m_Presets, 1);
    auto save = new QPushButton(tr("Save as..."), this);
    m_Remove = new QPushButton(tr("Delete"), this);
    m_Remove->setProperty("destructive", true);
    save->setAutoDefault(false);
    m_Remove->setAutoDefault(false);
    row->addWidget(save);
    row->addWidget(m_Remove);
    form->addRow(tr("Preset"), row);
    form->addRow(tr("Options"), m_Force = new QCheckBox(tr("Rebuild all sources and resources"), this));
    form->addRow(QString(), m_Debug = new QCheckBox(tr("Make application debuggable"), this));
    form->addRow(QString(), m_NoCrunch = new QCheckBox(tr("Skip bitmap optimization"), this));
    form->addRow(tr("Extra arguments"), m_Extra = new QLineEdit(this));
    m_Extra->setPlaceholderText(tr("Optional, e.g. --jobs 4"));
    m_Debug->setEnabled(m_Major >= 2);
    if (!m_Debug->isEnabled()) {
        m_Debug->setToolTip(tr("Detect the Apktool version in Settings before using this option."));
    }
    if (deploy || sign) {
        setWindowTitle(mode == BuildMode::Run ? tr("Build and run") : deploy ? tr("Build, sign and install") : tr("Build and sign"));
        const auto key = QSettings().value("signing_keystore").toString();
        auto signing = new QLabel(key.isEmpty() ? tr("Default debug key") : QDir::toNativeSeparators(key), this);
        signing->setTextFormat(Qt::PlainText);
        signing->setWordWrap(true);
        form->addRow(tr("Signing key"), signing);
    }
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto build = buttons->addButton(configure ? tr("Save settings") : deploy ? tr("Choose device...") :
                                    sign ? tr("Build and sign") : tr("Build"), QDialogButtonBox::AcceptRole);
    build->setDefault(true);
    if (configure) setWindowTitle(tr("Build settings"));
    {
        auto path = new QLabel(this);
        path->setTextFormat(Qt::PlainText);
        path->setTextInteractionFlags(Qt::TextSelectableByMouse);
        path->setWordWrap(true);
        path->setObjectName("OutputPath");
        auto outputPanel = new QWidget;
        outputPanel->setObjectName("BuildOutput");
        auto outputRow = new QHBoxLayout(outputPanel);
        outputRow->setContentsMargins(10, 6, 6, 6);
        auto icon = new QLabel;
        icon->setPixmap(Studio::icon("package_2").pixmap(18));
        outputRow->addWidget(icon);
        outputRow->addWidget(path, 1);
        auto copy = new QToolButton;
        copy->setObjectName("CopyOutput");
        copy->setIcon(Studio::icon("content_copy"));
        copy->setToolTip(tr("Copy output path"));
        copy->setAccessibleName(copy->toolTip());
        outputRow->addWidget(copy);
        connect(copy, &QToolButton::clicked, path, [path] { Studio::copyText(path, path->text()); });
        form->addRow(tr("Output APK"), outputPanel);
        const auto refresh = [this, path, copy, build, folder, signedBuild = deploy || sign] {
            QString error;
            const auto output = signedBuild ? ApkRecompileWorker::signedOutputPath(folder, arguments(), error)
                                            : ApkRecompileWorker::outputPath(folder, arguments(), error);
            path->setText(error.isEmpty() ? QDir::toNativeSeparators(output) : error);
            Studio::fieldError(path, error);
            copy->setEnabled(error.isEmpty());
            Studio::fieldError(m_Extra, error);
            build->setEnabled(error.isEmpty());
        };
        connect(m_Extra, &QLineEdit::textChanged, this, refresh);
        refresh();
    }
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, [this, folder] {
        auto last = QSettings().value("project_build_presets").toMap();
        last.insert(folder, m_Presets->currentText());
        auto configs = QSettings().value("build_choices").toMap();
        configs.insert(folder, QVariantMap{{"force", m_Force->isChecked()}, {"debug", m_Debug->isChecked()},
                       {"no_crunch", m_NoCrunch->isChecked()}, {"extra", m_Extra->text()}});
        QSettings().setValue("build_choices", configs);
        QSettings().setValue("project_build_presets", last);
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(save, &QPushButton::clicked, this, &BuildDialog::savePreset);
    connect(m_Remove, &QPushButton::clicked, this, &BuildDialog::removePreset);
    const auto name = QSettings().value("project_build_presets").toMap().value(folder).toString();
    m_Presets->setCurrentIndex(qMax(0, m_Presets->findText(name)));
    loadPreset(m_Presets->currentIndex());
    const auto choices = QSettings().value("build_choices").toMap().value(folder).toMap();
    if (!choices.isEmpty() && m_Presets->findText(name) >= 0) {
        m_Force->setChecked(choices.value("force").toBool());
        m_Debug->setChecked(choices.value("debug").toBool());
        m_NoCrunch->setChecked(choices.value("no_crunch").toBool());
        m_Extra->setText(choices.value("extra").toString());
    }
    connect(m_Presets, &QComboBox::currentIndexChanged, this, &BuildDialog::loadPreset);
    if (mode == BuildMode::Clean) {
        setWindowTitle(tr("Clean and rebuild"));
        m_Presets->setCurrentIndex(1);
        m_Force->setChecked(true);
    }
}

void BuildDialog::loadPreset(int index)
{
    const auto data = m_Presets->itemData(index).toMap();
    m_Force->setChecked(data.value("force").toBool());
    m_Debug->setChecked(data.value("debug").toBool());
    m_NoCrunch->setChecked(data.value("no_crunch").toBool());
    m_Extra->setText(data.value("extra").toString());
    m_Remove->setEnabled(index >= 2);
}

void BuildDialog::savePreset()
{
    const auto name = QInputDialog::getText(this, tr("Save build preset"), tr("Name"),
        QLineEdit::Normal, m_Remove->isEnabled() ? m_Presets->currentText() : QString()).trimmed();
    if (name.isEmpty()) {
        return;
    }
    const int index = m_Presets->findText(name, Qt::MatchFixedString);
    if (index == 0 || index == 1) {
        QMessageBox::information(this, tr("Build preset"), tr("Choose a different name for a custom preset."));
        return;
    }
    if (index >= 0 && QMessageBox::question(this, tr("Replace preset"), tr("Replace %1?").arg(name),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    const QVariantMap data{{"force", m_Force->isChecked()}, {"debug", m_Debug->isChecked()},
                           {"no_crunch", m_NoCrunch->isChecked()}, {"extra", m_Extra->text()}};
    auto saved = QSettings().value("build_presets").toMap();
    if (index >= 0) {
        saved.insert(m_Presets->itemText(index), data);
        m_Presets->setItemData(index, data);
        m_Presets->setCurrentIndex(index);
    } else {
        saved.insert(name, data);
        m_Presets->addItem(name, data);
        m_Presets->setCurrentIndex(m_Presets->count() - 1);
    }
    QSettings().setValue("build_presets", saved);
}

void BuildDialog::removePreset()
{
    const auto name = m_Presets->currentText();
    if (QMessageBox::question(this, tr("Delete preset"), tr("Delete %1 from your presets?").arg(name),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    auto saved = QSettings().value("build_presets").toMap();
    saved.remove(name);
    QSettings().setValue("build_presets", saved);
    auto last = QSettings().value("project_build_presets").toMap();
    last.removeIf([&name](const auto &it) { return it.value().toString() == name; });
    QSettings().setValue("project_build_presets", last);
    const int index = m_Presets->currentIndex();
    m_Presets->setCurrentIndex(0);
    m_Presets->removeItem(index);
}

QStringList BuildDialog::arguments() const
{
    auto args = QProcess::splitCommand(m_Extra->text());
    if (m_Force->isChecked() && !args.contains("-f") && !args.contains("--force") && !args.contains("--force-all")) {
        args << "-f";
    }
    if (m_Debug->isEnabled() && m_Debug->isChecked() && !args.contains("--debug") && !args.contains("--debuggable")) {
        args << (m_Major >= 3 ? "--debuggable" : "--debug");
    }
    if (m_NoCrunch->isChecked() && !args.contains("--no-crunch")) {
        args << "--no-crunch";
    }
    if (m_Major == 2 && !QSettings().value("use_aapt2", true).toBool()
            && !args.contains("--use-aapt1") && !args.contains("--use-aapt2")) {
        args << "--use-aapt1";
    }
    return args;
}
