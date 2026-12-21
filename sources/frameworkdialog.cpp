#include "frameworkdialog.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPromise>
#include <QPushButton>
#include <QThreadPool>
#include <QVBoxLayout>

FrameworkDialog::FrameworkDialog(int major, QWidget *parent)
    : QDialog(parent), m_Major(major)
{
    setWindowTitle(tr("Framework cache"));
    resize(540, 360);
    auto layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(tr("Default Apktool cache shared by all projects"), this));
    auto row = new QHBoxLayout;
    m_Scope = new QComboBox(this);
    if (major >= 3) {
        m_Scope->addItems({tr("Untagged"), tr("Specific tag"), tr("All frameworks")});
    } else {
        m_Scope->addItem(tr("All frameworks"));
    }
    row->addWidget(m_Scope);
    row->addWidget(m_Tag = new QLineEdit(this), 1);
    m_Tag->setPlaceholderText(tr("Framework tag"));
    row->addWidget(m_List = new QPushButton(tr("Refresh"), this));
    layout->addLayout(row);
    layout->addWidget(m_Output = new QPlainTextEdit(this), 1);
    m_Output->setReadOnly(true);
    layout->addWidget(m_Status = new QLabel(this));
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_Clear = buttons->addButton(tr("Clear cache..."), QDialogButtonBox::DestructiveRole);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_List, &QPushButton::clicked, this, [this] { run(false); });
    connect(m_Clear, &QPushButton::clicked, this, [this] {
        const QString scope = m_Scope->currentIndex() == 1 ? tr("Tag %1").arg(m_Tag->text().trimmed()) : m_Scope->currentText();
        if (QMessageBox::warning(this, tr("Clear framework cache"),
                tr("Remove cached frameworks for all projects?\n\n%1\n\nCustom frameworks may need to be reinstalled.").arg(scope),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Yes) {
            run(true);
        }
    });
    const auto reset = [this] {
        m_Output->clear();
        m_Clear->setEnabled(false);
        m_Status->setText(tr("Refresh to preview this selection before clearing."));
        updateControls();
    };
    connect(m_Scope, &QComboBox::currentIndexChanged, this, reset);
    connect(m_Tag, &QLineEdit::textChanged, this, reset);
    connect(&m_Work, &QFutureWatcherBase::finished, this, [this] {
        const auto result = m_Work.result();
        const bool cleared = m_Clearing;
        m_Clearing = false;
        if (cleared && result.code == 0) {
            run(false);
            return;
        }
        m_Output->setPlainText((result.output + result.error).join('\n'));
        if (result.code != 0) {
            m_Status->setText(tr("Apktool command failed. Check the console."));
        } else {
            m_Status->setText(result.output.isEmpty() ? tr("No cached frameworks in this selection.") : tr("Cache listing complete."));
        }
        m_Clear->setEnabled(result.code == 0 && !result.output.isEmpty());
        updateControls();
    });
    updateControls();
    if (m_List->isEnabled()) {
        run(false);
    } else {
        m_Status->setText(tr("Configure Java and Apktool in Settings and wait for version detection."));
    }
}

QStringList FrameworkDialog::arguments(int major, bool clear, bool all, const QString &tag)
{
    if (major == 2) {
        return clear ? QStringList{"empty-framework-dir", "--force"} : QStringList{"list-frameworks"};
    }
    if (major < 3) {
        return {};
    }
    QStringList args{clear ? "clean-frameworks" : "list-frameworks"};
    if (all) {
        args << "--all";
    } else if (!tag.isEmpty()) {
        args << "--frame-tag" << tag;
    }
    return args;
}

void FrameworkDialog::updateControls()
{
    const bool ready = !m_Work.isRunning() && m_Major >= 2
        && !ProcessUtils::javaExe().isEmpty() && !ProcessUtils::apktoolJar().isEmpty();
    const bool tagged = m_Scope->currentIndex() == 1;
    m_Tag->setVisible(tagged);
    m_Tag->setEnabled(ready);
    m_Scope->setEnabled(ready && m_Major >= 3);
    m_List->setEnabled(ready && (!tagged || (!m_Tag->text().trimmed().isEmpty()
                                          && !m_Tag->text().trimmed().startsWith('-'))));
    if (!m_List->isEnabled()) {
        m_Clear->setEnabled(false);
    }
}

void FrameworkDialog::run(bool clear)
{
    const auto java = ProcessUtils::javaExe();
    const auto jar = ProcessUtils::apktoolJar();
    const auto tag = m_Scope->currentIndex() == 1 ? m_Tag->text().trimmed() : QString();
    QStringList args{QString("-Xmx%1m").arg(ProcessUtils::javaHeapSize()), "-jar", jar};
    args << arguments(m_Major, clear, m_Scope->currentIndex() == 2, tag);
    m_Clearing = clear;
    m_Clear->setEnabled(false);
    m_Status->setText(clear ? tr("Clearing cache...") : tr("Listing frameworks..."));
    QPromise<ProcessResult> task;
    task.start();
    m_Work.setFuture(task.future());
    updateControls();
    QThreadPool::globalInstance()->start([java, args, task = std::move(task)]() mutable {
        task.addResult(ProcessUtils::runCommand(java, args, 60));
        task.finish();
    });
}

void FrameworkDialog::reject()
{
    if (!m_Clearing) {
        QDialog::reject();
    }
}
