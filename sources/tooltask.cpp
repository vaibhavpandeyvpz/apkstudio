#include "studio.h"
#include "tooltask.h"
#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QThread>
#include <QSettings>
#include <QVBoxLayout>

namespace {
class TaskDialog final : public QDialog
{
public:
    TaskDialog(QWidget *parent, const QString &title) : QDialog(parent)
    {
        setWindowTitle(title);
        setMinimumWidth(400);
        auto layout = Studio::dialogLayout(this);
        label = new QLabel(title, this);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        layout->addWidget(label);
        bar = new QProgressBar(this);
        bar->setTextVisible(false);
        bar->setAccessibleName(title);
        const bool still = QSettings().value("reduce_motion", false).toBool();
        bar->setRange(0, still ? 1 : 0);
        if (still) bar->setValue(1);
        layout->addWidget(bar);
        cancel = new QPushButton(tr("Cancel"), this);
        layout->addWidget(cancel, 0, Qt::AlignRight);
        connect(cancel, &QPushButton::clicked, this, &TaskDialog::reject);
    }

    void reject() override
    {
        // Keep the dialog modal until the child process has actually stopped.
        if (!cancel->isHidden() && thread && thread->isRunning()) {
            thread->requestInterruption();
            cancel->setEnabled(false);
            label->setText(tr("Cancelling..."));
        }
    }

    QThread *thread = nullptr;
    QLabel *label;
    QProgressBar *bar;
    QPushButton *cancel;
};
}

ToolTask::Result ToolTask::run(QWidget *parent, const QString &title, const Job &job, bool cancellable)
{
    TaskDialog dialog(parent, title);
    if (!cancellable) {
        dialog.cancel->hide();
        dialog.setWindowFlag(Qt::WindowCloseButtonHint, false);
    }
    Result result = Failed;
    const Progress report = [&dialog](int value, const QString &message) {
        QMetaObject::invokeMethod(&dialog, [&dialog, value, message] {
            if (dialog.cancel->isEnabled()) {
                dialog.label->setText(message);
                dialog.bar->setRange(0, 100);
                dialog.bar->setValue(value);
            }
        }, Qt::QueuedConnection);
    };
    QScopedPointer<QThread> thread(QThread::create([&] {
        const bool ok = job(report);
        result = QThread::currentThread()->isInterruptionRequested() ? Cancelled : ok ? Succeeded : Failed;
    }));
    dialog.thread = thread.data();
    QObject::connect(thread.data(), &QThread::finished, &dialog, &QDialog::accept);
    thread->start();
    dialog.exec();
    thread->wait();
    return result;
}
