#include "tooltask.h"
#include <QDialog>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QThread>
#include <QVBoxLayout>

namespace {
class TaskDialog final : public QDialog
{
public:
    TaskDialog(QWidget *parent, const QString &title) : QDialog(parent)
    {
        setWindowTitle(title);
        setMinimumWidth(400);
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(18, 18, 18, 18);
        label = new QLabel(title, this);
        label->setTextFormat(Qt::PlainText);
        layout->addWidget(label);
        bar = new QProgressBar(this);
        bar->setRange(0, 0);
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
