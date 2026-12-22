#include "terminal.h"
#include "studio.h"
#include <QDir>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QVBoxLayout>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <signal.h>
#endif

Terminal::Terminal(std::function<QString()> directory) : m_Directory(std::move(directory))
{
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 2, 8, 6);
    m_Output = new QPlainTextEdit(this);
    m_Output->setAccessibleName(tr("Shell output"));
    m_Output->setReadOnly(true);
    m_Output->setMaximumBlockCount(10000);
    m_Output->setFont(Studio::editorFont());
    m_Output->setFrameShape(QFrame::NoFrame);
    layout->addWidget(m_Output, 1);
    auto row = new QHBoxLayout;
    m_Input = new QLineEdit(this);
    m_Input->setAccessibleName(tr("Shell command"));
    m_Input->setPlaceholderText(tr("Enter a command   ·   Up and Down for history"));
    m_Input->setFont(Studio::editorFont());
    m_Input->installEventFilter(this);
    row->addWidget(m_Input, 1);
    auto clear = new QPushButton(tr("Clear"), this);
    auto restart = new QPushButton(tr("Restart"), this);
    restart->setToolTip(tr("Stop the shell and start in the selected project folder"));
    row->addWidget(clear);
    row->addWidget(restart);
    layout->addLayout(row);
    connect(clear, &QPushButton::clicked, m_Output, &QPlainTextEdit::clear);
    connect(restart, &QPushButton::clicked, this, [this] {
        stop();
        focusInput();
    });
    m_Shell.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_Shell, &QProcess::readyReadStandardOutput, this, [this] {
        QString text = QString::fromLocal8Bit(m_Shell.readAllStandardOutput());
        static const QRegularExpression ansi(R"(\x1b\[[0-9;?]*[a-zA-Z])");
        writeOutput(text.remove(ansi));
    });
    connect(&m_Shell, &QProcess::finished, this, [this] { writeOutput(tr("\nShell stopped.\n")); });
    connect(m_Input, &QLineEdit::returnPressed, this, [this] {
        if (m_Shell.state() == QProcess::NotRunning) {
            start();
        }
        if (m_Shell.state() == QProcess::NotRunning) {
            return;
        }
        const auto command = m_Input->text();
        const auto bytes = command.toLocal8Bit() + '\n';
        if (m_Shell.write(bytes) != bytes.size()) {
            writeOutput(tr("Could not send the command. Restart the shell and try again.\n"));
            return;
        }
        if (!command.isEmpty() && (m_History.isEmpty() || m_History.last() != command)) {
            m_History << command;
        }
        m_Index = m_History.size();
        m_Input->clear();
        writeOutput("> " + command + '\n');
    });
}

Terminal::~Terminal()
{
    stop();
}

void Terminal::writeOutput(const QString &text)
{
    auto cursor = m_Output->textCursor();
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(text);
    m_Output->verticalScrollBar()->setValue(m_Output->verticalScrollBar()->maximum());
}

void Terminal::focusInput()
{
    if (m_Shell.state() == QProcess::NotRunning) {
        start();
    }
    m_Input->setFocus();
}

void Terminal::start()
{
    auto folder = m_Directory();
    if (folder.isEmpty() || !QDir(folder).exists()) {
        folder = QDir::homePath();
    }
    m_Shell.setWorkingDirectory(folder);
#ifdef Q_OS_WIN
    const auto shell = qEnvironmentVariable("COMSPEC", "cmd.exe");
    const QStringList args{"/D", "/Q", "/K", "prompt $S"};
#else
    const auto shell = qEnvironmentVariable("SHELL", "/bin/sh");
    const QStringList args;
    m_Shell.setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
#endif
    writeOutput(QDir::toNativeSeparators(folder) + "   ·   " + shell + '\n');
    m_Shell.start(shell, args);
    if (!m_Shell.waitForStarted(3000)) {
        writeOutput(m_Shell.errorString() + '\n');
        return;
    }
#ifdef Q_OS_WIN
    if (m_Job) {
        CloseHandle(m_Job);
    }
    m_Job = CreateJobObjectW(nullptr, nullptr);
    auto child = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(m_Shell.processId()));
    if (child) {
        if (m_Job) {
            AssignProcessToJobObject(m_Job, child);
        }
        CloseHandle(child);
    }
#endif
}

void Terminal::stop()
{
#ifdef Q_OS_WIN
    if (m_Job) {
        TerminateJobObject(m_Job, 1);
        CloseHandle(m_Job);
        m_Job = nullptr;
    }
#else
    if (m_Shell.processId() > 0) {
        ::kill(-pid_t(m_Shell.processId()), SIGKILL);
    }
#endif
    if (m_Shell.state() != QProcess::NotRunning) {
        m_Shell.kill();
        m_Shell.waitForFinished(3000);
    }
}

bool Terminal::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_Input && (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride)) {
        const auto key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_C && key->modifiers() == Qt::ControlModifier && !m_Input->hasSelectedText()) {
            event->accept();
            if (event->type() == QEvent::KeyPress) {
                stop();
                m_Input->clear();
            }
            return true;
        }
        if (event->type() == QEvent::KeyPress && (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down)) {
            m_Index = qBound(0, m_Index + (key->key() == Qt::Key_Up ? -1 : 1), int(m_History.size()));
            m_Input->setText(m_History.value(m_Index));
            return true;
        }
    }
    return QWidget::eventFilter(object, event);
}
