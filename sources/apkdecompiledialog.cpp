#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QPushButton>
#include <QProcess>
#include <QVBoxLayout>
#include "apkdecompiledialog.h"

ApkDecompileDialog::ApkDecompileDialog(const QString &apk, QWidget *parent)
    : QDialog(parent)
{
    auto layout = new QVBoxLayout(this);
    layout->addLayout(buildForm(apk));
    layout->addWidget(buildButtonBox());
    layout->setContentsMargins(18, 18, 18, 18);
    setMinimumWidth(610);
    setWindowTitle(tr("Open APK"));
}

QString ApkDecompileDialog::apk() const
{
    return m_EditApk->text();
}

QWidget *ApkDecompileDialog::buildButtonBox()
{
    m_ButtonBox = new QDialogButtonBox(this);
    auto decompile = m_ButtonBox->addButton(tr("Decompile"), QDialogButtonBox::AcceptRole);
    decompile->setDefault(true);
    connect(m_EditFolder, &QLineEdit::textChanged, this, [decompile](const QString &text) {
        decompile->setEnabled(!text.trimmed().isEmpty());
    });
    m_ButtonBox->addButton(QDialogButtonBox::Cancel);
    connect(m_ButtonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_ButtonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    return m_ButtonBox;
}

QLayout *ApkDecompileDialog::buildForm(const QString &apk)
{
    auto layout = new QFormLayout();
    layout->setSpacing(10);
    layout->addRow(tr("APK"), m_EditApk = new QLineEdit(apk, this));
    m_EditApk->setReadOnly(true);
    auto output = new QHBoxLayout();
    output->addWidget(m_EditFolder = new QLineEdit(apk + "-decompiled", this));
    auto button = new QPushButton(tr("Browse"), this);
    connect(button, &QPushButton::clicked, this, &ApkDecompileDialog::handleBrowseFolder);
    output->addWidget(button);
    m_EditFolder->setAccessibleName(tr("Output folder"));
    layout->addRow(tr("Output folder"), output);

    auto decode = new QHBoxLayout();
    decode->addWidget(m_CheckSmali = new QCheckBox(tr("Smali"), this));
    decode->addWidget(m_CheckResources = new QCheckBox(tr("Resources"), this));
    decode->addStretch();
    m_CheckSmali->setChecked(true);
    m_CheckResources->setChecked(true);
    layout->addRow(tr("Decode"), decode);
    layout->addRow(tr("Framework tag"), m_EditFrameworkTag = new QLineEdit(this));
    m_EditFrameworkTag->setPlaceholderText(tr("Optional"));
    m_EditFrameworkTag->setToolTip(tr("Specify a framework tag if you installed frameworks with a tag. Leave empty to use default framework."));
    layout->addRow(tr("Apktool arguments"), m_EditExtraArguments = new QLineEdit(this));
    m_EditExtraArguments->setPlaceholderText(tr("e.g., --no-debug-info --no-assets"));
    m_EditExtraArguments->setToolTip(tr("Additional apktool command-line arguments. Separate multiple arguments with spaces."));
    layout->addRow(tr("Java sources"), m_CheckJava = new QCheckBox(tr("Decompile with JADX"), this));
    auto options = new QHBoxLayout();
    options->addWidget(m_CheckDeobfuscate = new QCheckBox(tr("Deobfuscate"), this));
    options->addWidget(m_CheckShowBadCode = new QCheckBox(tr("Show inconsistent code"), this));
    options->addStretch();
    layout->addRow(tr("JADX options"), options);
    layout->addRow(tr("JADX arguments"), m_EditJadxArguments = new QLineEdit(this));
    m_EditJadxArguments->setPlaceholderText(tr("e.g., --no-inline-methods"));
    for (QWidget *field : QList<QWidget *>{m_CheckDeobfuscate, m_CheckShowBadCode, m_EditJadxArguments}) {
        field->setEnabled(false);
        connect(m_CheckJava, &QCheckBox::toggled, field, &QWidget::setEnabled);
    }
    layout->addRow(tr("Version control"), m_CheckSnapshot = new QCheckBox(tr("Create a Git repository with an initial commit"), this));
    m_CheckSnapshot->setToolTip(tr("Requires Git and a new output folder. Excludes build and dist."));
    layout->setRowVisible(options, false);
    layout->setRowVisible(m_EditJadxArguments, false);
    connect(m_CheckJava, &QCheckBox::toggled, this, [this, layout, options](bool on) {
        layout->setRowVisible(options, on);
        layout->setRowVisible(m_EditJadxArguments, on);
        adjustSize();
    });
    const auto checkOutput = [this] {
        const bool available = !folder().trimmed().isEmpty() && !QFileInfo::exists(folder());
        m_CheckSnapshot->setEnabled(available);
        if (!available) {
            m_CheckSnapshot->setChecked(false);
        }
    };
    connect(m_EditFolder, &QLineEdit::textChanged, this, checkOutput);
    checkOutput();
    return layout;
}

QString ApkDecompileDialog::folder() const
{
    return m_EditFolder->text();
}

void ApkDecompileDialog::handleBrowseFolder()
{
    QFileInfo info(m_EditApk->text());
    const QString path = QFileDialog::getExistingDirectory(this,
                                                           tr("Browse output folder"),
                                                           info.dir().absolutePath(),
                                                           QFileDialog::DontResolveSymlinks | QFileDialog::ShowDirsOnly);
    if (!path.isEmpty()) {
        m_EditFolder->setText(QDir::toNativeSeparators(path));
    }
}

DecompileOptions ApkDecompileDialog::options() const
{
    DecompileOptions result;
    result.smali = m_CheckSmali->isChecked();
    result.resources = m_CheckResources->isChecked();
    result.java = m_CheckJava->isChecked();
    result.snapshot = m_CheckSnapshot->isChecked();
    result.frameworkTag = m_EditFrameworkTag->text().trimmed();
    result.extraArguments = m_EditExtraArguments->text().trimmed();
    if (result.java) {
        result.jadxArguments = QProcess::splitCommand(m_EditJadxArguments->text());
        if (m_CheckDeobfuscate->isChecked() && !result.jadxArguments.contains("--deobf")) {
            result.jadxArguments << "--deobf";
        }
        if (m_CheckShowBadCode->isChecked() && !result.jadxArguments.contains("--show-bad-code")) {
            result.jadxArguments << "--show-bad-code";
        }
    }
    return result;
}
