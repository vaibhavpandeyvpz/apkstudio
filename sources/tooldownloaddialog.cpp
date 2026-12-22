#include "studio.h"
#include <QApplication>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QPushButton>
#include <QThread>
#include <QTimer>
#include "tooldownloaddialog.h"
#include "tooldownloadworker.h"

ToolDownloadDialog::ToolDownloadDialog(const QList<ToolDownloadWorker::ToolType> &tools, QWidget *parent,
        const QMap<ToolDownloadWorker::ToolType, ToolDownloadWorker::Release> &releases)
    : QDialog(parent), m_Releases(releases), m_Tools(tools), m_CurrentToolIndex(0), m_Success(false), m_Cancelled(false), m_CurrentWorker(nullptr), m_CurrentThread(nullptr)
{
    setWindowTitle(m_Releases.isEmpty() ? tr("Downloading binaries") : tr("Installing tool updates"));
    setModal(true);
    setMinimumWidth(500);
    setMinimumHeight(200);
    
    auto layout = Studio::dialogLayout(this);
    
    m_ToolLabel = new QLabel("", this);
    m_ToolLabel->setWordWrap(true);
    m_ToolLabel->setTextFormat(Qt::PlainText);
    QFont toolFont = m_ToolLabel->font();
    toolFont.setBold(true);
    toolFont.setPointSize(toolFont.pointSize() + 1);
    m_ToolLabel->setFont(toolFont);
    layout->addWidget(m_ToolLabel);
    
    m_StatusLabel = new QLabel("", this);
    m_StatusLabel->setWordWrap(true);
    m_StatusLabel->setTextFormat(Qt::PlainText);
    layout->addWidget(m_StatusLabel);
    
    m_ProgressBar = new QProgressBar(this);
    m_ProgressBar->setAccessibleName(tr("Overall download progress"));
    m_ProgressBar->setRange(0, 100);
    m_ProgressBar->setValue(0);
    m_ProgressBar->setTextVisible(false);
    layout->addWidget(m_ProgressBar);
    
    m_DetailLabel = new QLabel("", this);
    m_DetailLabel->setWordWrap(true);
    m_DetailLabel->setTextFormat(Qt::PlainText);
    m_DetailLabel->setProperty("secondary", true);
    layout->addWidget(m_DetailLabel);
    
    auto buttonLayout = new QHBoxLayout;
    buttonLayout->addStretch();
    m_CancelButton = new QPushButton(tr("Cancel"), this);
    connect(m_CancelButton, &QPushButton::clicked, this, &ToolDownloadDialog::handleCancel);
    m_Retry = new QPushButton(tr("Retry"), this);
    m_Skip = new QPushButton(tr("Skip and continue"), this);
    m_Retry->hide();
    m_Skip->hide();
    connect(m_Retry, &QPushButton::clicked, this, &ToolDownloadDialog::startNextDownload);
    connect(m_Skip, &QPushButton::clicked, this, [this] {
        if (m_CurrentThread || m_CurrentToolIndex >= m_Tools.size()) return;
        m_Skipped << getToolName(m_Tools.at(m_CurrentToolIndex));
        ++m_CurrentToolIndex;
        startNextDownload();
    });
    buttonLayout->addWidget(m_Skip);
    buttonLayout->addWidget(m_Retry);
    buttonLayout->addWidget(m_CancelButton);
    layout->addLayout(buttonLayout);
    
    if (m_Tools.isEmpty()) {
        setMinimumHeight(0);
        m_ProgressBar->hide();
        m_ToolLabel->hide();
        m_DetailLabel->hide();
        m_StatusLabel->setText(tr("No tools to download."));
        m_CancelButton->setText(tr("Close"));
        return;
    }
    
    // Start first download
    startNextDownload();
}

ToolDownloadDialog::~ToolDownloadDialog()
{
    // A parent closing during an update can bypass the normal reject handler.
    if (m_CurrentThread && m_CurrentThread->isRunning()) {
        m_CurrentThread->requestInterruption();
        emit cancelRequested();
        m_CurrentThread->quit();
        m_CurrentThread->wait();
    }
}

void ToolDownloadDialog::startNextDownload()
{
    if (m_CurrentThread) return;
    if (m_Cancelled || m_CurrentToolIndex >= m_Tools.size()) {
        if (!m_Cancelled && m_Success) {
            m_StatusLabel->setText(tr("All tools downloaded successfully!"));
            m_DetailLabel->setText(tr("Downloaded %1 tool(s)").arg(m_DownloadedPaths.size()));
        }
        m_CancelButton->setText(tr("Close"));
        m_ProgressBar->setValue(100);
        return;
    }
    
    ToolDownloadWorker::ToolType tool = m_Tools[m_CurrentToolIndex];
    m_CancelButton->setText(tr("Cancel"));
    m_Retry->hide();
    m_Skip->hide();
    QString toolName = getToolName(tool);
    if (m_Releases.contains(tool)) {
        toolName += ' ' + m_Releases.value(tool).version;
    }
    
    m_ToolLabel->setText(tr("%1 (%2 of %3)...")
                         .arg(toolName)
                         .arg(m_CurrentToolIndex + 1)
                         .arg(m_Tools.size()));
    m_StatusLabel->setText(tr("Preparing to download %1...").arg(toolName));
    m_ProgressBar->setValue(0);
    m_DetailLabel->setText("");
    
    // Start download in background thread
    m_CurrentThread = new QThread(this);
    m_CurrentWorker = new ToolDownloadWorker(tool, nullptr);
    m_CurrentWorker->setUpgrade(m_Releases.value(tool));
    m_CurrentWorker->moveToThread(m_CurrentThread);
    
    connect(m_CurrentThread, &QThread::started, m_CurrentWorker, &ToolDownloadWorker::download);
    connect(m_CurrentWorker, &ToolDownloadWorker::progress, this, &ToolDownloadDialog::handleProgress);
    connect(m_CurrentWorker, &ToolDownloadWorker::finished, this, &ToolDownloadDialog::handleFinished);
    connect(m_CurrentWorker, &ToolDownloadWorker::failed, this, &ToolDownloadDialog::handleFailed);
    connect(m_CurrentWorker, &ToolDownloadWorker::finished, m_CurrentThread, &QThread::quit);
    connect(m_CurrentWorker, &ToolDownloadWorker::failed, m_CurrentThread, &QThread::quit);
    connect(m_CurrentThread, &QThread::finished, m_CurrentWorker, &QObject::deleteLater);
    connect(m_CurrentThread, &QThread::finished, m_CurrentThread, &QObject::deleteLater);
    connect(m_CurrentThread, &QThread::finished, this, [this]() {
        m_CurrentWorker = nullptr;
        m_CurrentThread = nullptr;
        m_CancelButton->setEnabled(true);
        if (m_Cancelled) {
            QDialog::reject();
        } else if (m_Advance) {
            m_Advance = false;
            startNextDownload();
        } else if (m_CurrentToolIndex < m_Tools.size() && !m_Releases.isEmpty()) {
            // Only offer another operation after the failed worker has stopped.
            m_Retry->show();
            m_Skip->setVisible(m_CurrentToolIndex + 1 < m_Tools.size());
        }
    });
    
    connect(this, &ToolDownloadDialog::cancelRequested, m_CurrentWorker, &ToolDownloadWorker::abort, Qt::QueuedConnection);
    m_CurrentThread->start();
}

void ToolDownloadDialog::handleProgress(int percentage, const QString &message)
{
    if (m_Cancelled || m_CurrentToolIndex >= m_Tools.size()) return;
    
    // Calculate overall progress across all tools
    int toolProgress = (m_CurrentToolIndex * 100) + percentage;
    int overallProgress = toolProgress / m_Tools.size();
    m_ProgressBar->setValue(overallProgress);
    m_StatusLabel->setText(message);
    m_DetailLabel->setText(tr("Overall progress: %1% (%2 of %3 tools)")
                          .arg(overallProgress)
                          .arg(m_CurrentToolIndex + 1)
                          .arg(m_Tools.size()));
}

void ToolDownloadDialog::handleFinished(const QString &path)
{
    if (m_Cancelled || m_CurrentToolIndex >= m_Tools.size()) return;
    
    m_DownloadedPaths.append(path);
    m_CurrentToolIndex++;
    
    if (m_CurrentToolIndex < m_Tools.size()) {
        m_Advance = true;
    } else {
        // All downloads complete
        m_CancelButton->setEnabled(false);
        m_Success = m_Skipped.isEmpty();
        m_ProgressBar->setValue(100);
        m_StatusLabel->setText(m_Success ? tr("Installation complete.") : tr("Installation finished with skipped updates."));
        m_DetailLabel->setText(m_Success ? tr("Installed %1 tool(s)").arg(m_DownloadedPaths.size())
                                          : tr("Skipped %1. Previous versions are still selected.").arg(m_Skipped.join(", ")));
        m_ToolLabel->setText("");
        m_CancelButton->setText(tr("Close"));
    }
}

void ToolDownloadDialog::handleFailed(const QString &error)
{
    if (m_Cancelled || m_CurrentToolIndex >= m_Tools.size()) return;
    
    QString toolName = getToolName(m_Tools[m_CurrentToolIndex]);
    m_StatusLabel->setText(tr("Failed to download %1: %2").arg(toolName, error));
    m_DetailLabel->setText(m_Releases.isEmpty() ? tr("Please download %1 manually from the settings page.").arg(toolName)
        : tr("The previous version of %1 is still selected.").arg(toolName));
    m_ProgressBar->setValue(m_CurrentToolIndex * 100 / m_Tools.size());
    m_CancelButton->setText(tr("Close"));
    // Do not allow the dialog (which owns the QThread) to be destroyed until
    // the worker's failure has also stopped that thread.
    m_CancelButton->setEnabled(false);
    m_Success = false;
}

void ToolDownloadDialog::reject()
{
    handleCancel();
}

void ToolDownloadDialog::handleCancel()
{
    if (!m_CurrentThread) {
        if (m_Success) {
            accept();
        } else {
            QDialog::reject();
        }
        return;
    }
    if (!m_Cancelled) {
        m_Cancelled = true;
        m_CancelButton->setEnabled(false);
        m_StatusLabel->setText(tr("Cancelling..."));
        m_CurrentThread->requestInterruption();
        emit cancelRequested();
    }
}

QString ToolDownloadDialog::getToolName(ToolDownloadWorker::ToolType tool) const
{
    switch (tool) {
    case ToolDownloadWorker::Java:
        return tr("Java");
    case ToolDownloadWorker::Apktool:
        return tr("Apktool");
    case ToolDownloadWorker::Jadx:
        return tr("JADX");
    case ToolDownloadWorker::Adb:
        return tr("ADB");
    case ToolDownloadWorker::UberApkSigner:
        return tr("Uber APK Signer");
    }
    return tr("Tool");
}
