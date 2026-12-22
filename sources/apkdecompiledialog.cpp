#include <QDir>
#include <QScrollArea>
#include <QScreen>
#include <QLabel>
#include "studio.h"
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QPushButton>
#include <QToolButton>
#include <QProcess>
#include <QVBoxLayout>
#include "apkdecompiledialog.h"

namespace {
// Keep the actions accessible when both sets of advanced options are open.
class ImportOptions : public QScrollArea
{
public:
    using QScrollArea::QScrollArea;
    QSize sizeHint() const override
    {
        auto size = widget()->sizeHint();
        const int available = screen()->availableGeometry().height();
        size.setHeight(qMin(size.height(), qMax(170, available - 180)));
        return size;
    }
};
}

ApkDecompileDialog::ApkDecompileDialog(const QString &apk, QWidget *parent, int apktoolMajor)
    : QDialog(parent), m_Major(apktoolMajor)
{
    auto layout = Studio::dialogLayout(this);
    auto scroll = new ImportOptions(this);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    auto page = new QWidget;
    auto form = buildForm(apk);
    form->setContentsMargins(0, 0, 2, 0);
    page->setLayout(form);
    scroll->setWidget(page);
    layout->addWidget(scroll);
    layout->addWidget(buildButtonBox());
    const auto fitOptions = [this, page, scroll] {
        page->layout()->invalidate();
        scroll->updateGeometry();
        adjustSize();
    };
    connect(m_CheckJava, &QCheckBox::toggled, this, fitOptions);
    connect(page->findChild<QToolButton *>("DecodeOptions"), &QToolButton::toggled, this, fitOptions);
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
    auto note = new QLabel(this);
    note->setWordWrap(true);
    note->setProperty("error", true);
    layout()->addWidget(note);
    const auto validate = [this, note, decompile] {
        const auto path = folder().trimmed();
        const auto file = QFileInfo(path);
        const bool invalid = path.isEmpty() || file.isFile() || file.isSymLink() || file.isJunction();
        decompile->setEnabled(!invalid);
        note->setText(invalid ? tr("Choose a valid output folder.") :
            file.exists() ? tr("This folder already exists. Choose a new folder to avoid a conflict.") : QString());
        note->setVisible(!note->text().isEmpty());
        Studio::fieldError(m_EditFolder, invalid ? note->text() : QString());
    };
    connect(m_EditFolder, &QLineEdit::textChanged, this, validate);
    validate();
    auto inspect = m_ButtonBox->addButton(tr("Inspect APK…"), QDialogButtonBox::ActionRole);
    inspect->setIcon(Studio::icon("info"));
    connect(inspect, &QPushButton::clicked, this, &ApkDecompileDialog::inspectRequested);
    m_ButtonBox->addButton(QDialogButtonBox::Cancel);
    connect(m_ButtonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_ButtonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    return m_ButtonBox;
}

QLayout *ApkDecompileDialog::buildForm(const QString &apk)
{
    auto layout = Studio::form();
    layout->addRow(Studio::heading(tr("Project files")));
    layout->addRow(tr("APK"), m_EditApk = new QLineEdit(apk, this));
    m_EditApk->setReadOnly(true);
    m_EditApk->setObjectName("PackagePath");
    m_EditApk->addAction(Studio::icon("package_2"), QLineEdit::LeadingPosition);
    m_EditApk->setCursorPosition(m_EditApk->text().size());
    m_EditApk->setToolTip(apk.toHtmlEscaped());
    auto output = new QHBoxLayout();
    output->setSpacing(8);
    output->addWidget(m_EditFolder = new QLineEdit(apk + "-decompiled", this));
    auto button = new QPushButton(Studio::icon("folder_open"), tr("Browse…"), this);
    button->setAutoDefault(false);
    connect(button, &QPushButton::clicked, this, &ApkDecompileDialog::handleBrowseFolder);
    output->addWidget(button);
    m_EditFolder->setObjectName("OutputFolder");
    m_EditFolder->setAccessibleName(tr("Output folder"));
    layout->addRow(tr("Output folder"), output);

    auto decode = new QHBoxLayout();
    decode->setSpacing(16);
    decode->addWidget(m_CheckSmali = new QCheckBox(tr("Smali"), this));
    decode->addWidget(m_CheckResources = new QCheckBox(tr("Resources"), this));
    decode->addStretch();
    m_CheckSmali->setChecked(true);
    m_CheckResources->setChecked(true);
    layout->addRow(tr("Decode"), decode);
    auto advanced = new QToolButton(this);
    advanced->setObjectName("DecodeOptions");
    advanced->setText(tr("Decode options"));
    advanced->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    advanced->setCheckable(true);
    advanced->setAutoRaise(true);
    advanced->setArrowType(Qt::RightArrow);
    layout->addRow(QString(), advanced);
    auto panel = new QWidget(this);
    auto controls = Studio::form(panel);
    controls->setContentsMargins(0, 0, 0, 4);
    controls->setSpacing(8);
    m_NoDebug = new QCheckBox(tr("Omit debug information"), panel);
    m_NoAssets = new QCheckBox(tr("Skip assets"), panel);
    m_KeepBroken = new QCheckBox(tr("Keep broken resources"), panel);
    m_ManifestOnly = new QCheckBox(tr("Decode manifest without other resources"), panel);
    m_ManifestOnly->setToolTip(tr("Smali decoding is controlled separately."));
    m_KeepBroken->setToolTip(tr("Recovered resources may need manual repairs before building."));
    controls->addRow(m_NoDebug, m_NoAssets);
    controls->addRow(m_ManifestOnly);
    controls->addRow(m_KeepBroken);
    m_ResourceMode = new QComboBox(panel);
    m_ResourceMode->addItem(tr("Decoder default"), QString());
    if (m_Major == 2 || m_Major == 3) {
        m_DexScope = new QCheckBox(m_Major == 2 ? tr("Disassemble only main DEX files")
                                                 : tr("Include nonstandard DEX files"), panel);
        controls->insertRow(1, m_DexScope);
        connect(m_CheckSmali, &QCheckBox::toggled, m_DexScope, &QWidget::setEnabled);
        if (m_Major == 2) {
            m_ResourceMode->addItem(tr("Create dummy entries"), "dummy");
            m_ResourceMode->addItem(tr("Keep unresolved entries"), "keep");
        } else {
            m_ResourceMode->addItem(tr("Greedy"), "greedy");
            m_ResourceMode->addItem(tr("Lazy"), "lazy");
        }
        controls->addRow(tr("Resource resolution"), m_ResourceMode);
    } else {
        m_ResourceMode->hide();
    }
    m_Jobs = new QSpinBox(panel);
    m_Jobs->setRange(0, 64);
    m_Jobs->setSpecialValueText(tr("Automatic"));
    controls->addRow(tr("Parallel jobs"), m_Jobs);
    layout->addRow(QString(), panel);
    panel->hide();
    connect(advanced, &QToolButton::toggled, this, [panel, advanced](bool expanded) {
        advanced->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
        panel->setVisible(expanded);
    });
    connect(m_CheckSmali, &QCheckBox::toggled, m_NoDebug, &QWidget::setEnabled);
    const auto resourcesChanged = [this] {
        m_ManifestOnly->setEnabled(m_CheckResources->isChecked());
        const bool full = m_CheckResources->isChecked() && !m_ManifestOnly->isChecked();
        m_KeepBroken->setEnabled(full);
        m_ResourceMode->setEnabled(full);
    };
    connect(m_CheckResources, &QCheckBox::toggled, this, resourcesChanged);
    connect(m_ManifestOnly, &QCheckBox::toggled, this, resourcesChanged);
    layout->addRow(tr("Framework tag"), m_EditFrameworkTag = new QLineEdit(this));
    m_EditFrameworkTag->setPlaceholderText(tr("Optional"));
    m_EditFrameworkTag->setToolTip(tr("Specify a framework tag if you installed frameworks with a tag. Leave empty to use default framework."));
    layout->addRow(tr("Apktool arguments"), m_EditExtraArguments = new QLineEdit(this));
    m_EditExtraArguments->setPlaceholderText(tr("Optional additional arguments"));
    m_EditExtraArguments->setToolTip(tr("Additional apktool command-line arguments. Separate multiple arguments with spaces."));
    layout->addRow(tr("Java sources"), m_CheckJava = new QCheckBox(tr("Decompile with JADX"), this));
    auto options = new QHBoxLayout();
    options->setSpacing(16);
    options->addWidget(m_CheckDeobfuscate = new QCheckBox(tr("Deobfuscate"), this));
    options->addWidget(m_CheckShowBadCode = new QCheckBox(tr("Show inconsistent code"), this));
    m_CheckJava->setObjectName("JavaSources");
    m_CheckDeobfuscate->setObjectName("Deobfuscate");
    m_CheckShowBadCode->setObjectName("ShowBadCode");
    options->addStretch();
    layout->addRow(tr("JADX options"), options);
    layout->addRow(tr("JADX arguments"), m_EditJadxArguments = new QLineEdit(this));
    m_EditJadxArguments->setPlaceholderText(tr("e.g., --no-inline-methods"));
    for (QWidget *field : QList<QWidget *>{m_CheckDeobfuscate, m_CheckShowBadCode, m_EditJadxArguments}) {
        field->setEnabled(false);
        connect(m_CheckJava, &QCheckBox::toggled, field, &QWidget::setEnabled);
    }
    layout->addRow(tr("Version control"), m_CheckSnapshot = new QCheckBox(tr("Create a Git repository with an initial commit"), this));
    m_EditJadxArguments->setObjectName("JadxArguments");
    m_CheckSnapshot->setObjectName("Snapshot");
    m_CheckSnapshot->setToolTip(tr("Requires Git and a new output folder. Excludes build and dist."));
    layout->setRowVisible(options, false);
    layout->setRowVisible(m_EditJadxArguments, false);
    connect(m_CheckJava, &QCheckBox::toggled, this, [this, layout, options](bool on) {
        layout->setRowVisible(options, on);
        layout->setRowVisible(m_EditJadxArguments, on);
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
    const auto extra = QProcess::splitCommand(result.extraArguments);
    const auto has = [&extra](const QString &name, const QString &alias = {}) {
        for (const auto &arg : extra) {
            if (arg == name || arg.startsWith(name + '=') || (!alias.isEmpty() && arg == alias)) {
                return true;
            }
        }
        return false;
    };
    const auto flag = [&](QCheckBox *box, const QString &name, const QString &alias = {}) {
        if (box && box->isEnabled() && box->isChecked() && !has(name, alias)) {
            result.decodeArguments << name;
        }
    };
    flag(m_NoDebug, "--no-debug-info", "-b");
    flag(m_NoAssets, "--no-assets");
    flag(m_DexScope, m_Major == 2 ? "--only-main-classes" : "--all-src", "-a");
    flag(m_ManifestOnly, "--only-manifest");
    if (!has("--only-manifest") && !has("--no-res", "-r")) {
        flag(m_KeepBroken, "--keep-broken-res", "-k");
        if (m_ResourceMode->isEnabled() && m_ResourceMode->currentIndex() > 0 && !has("--res-resolve-mode", "-resm")) {
            result.decodeArguments << "--res-resolve-mode" << m_ResourceMode->currentData().toString();
        }
    }
    if (m_Jobs->value() && !has("--jobs", "-j")) {
        result.decodeArguments << "--jobs" << QString::number(m_Jobs->value());
    }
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
