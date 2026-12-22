#include "devicemanager.h"
#include "deviceexplorer.h"
#include "processutils.h"
#include "studio.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTreeWidget>

namespace {
// Use the sync service via "adb ls". Device paths never pass through a shell.
class DeviceFiles final : public QDialog
{
public:
    DeviceFiles(QWidget *parent, const QString &adb, const QString &serial, const QStringList &files = {})
        : QDialog(parent), m_Adb(adb), m_Serial(serial), m_Push(!files.isEmpty())
    {
        setWindowTitle(m_Push ? tr("Push files") : tr("Pull files"));
        resize(510, 440);
        auto layout = Studio::dialogLayout(this);
        auto form = Studio::form();
        layout->addLayout(form);
        auto target = new QLabel(serial);
        target->setTextFormat(Qt::PlainText);
        form->addRow(tr("Device"), target);
        if (m_Push) {
            auto summary = new QLabel;
            summary->setTextFormat(Qt::PlainText);
            summary->setText(files.size() == 1 ? QFileInfo(files.first()).fileName() : tr("%1 files").arg(files.size()));
            summary->setToolTip(files.join('\n').toHtmlEscaped());
            form->addRow(tr("From computer"), summary);
        }
        auto address = new QHBoxLayout;
        address->setSpacing(5);
        auto up = new QPushButton(Studio::icon("arrow_back"), tr("Up"));
        up->setAutoDefault(false);
        up->setToolTip(tr("Parent folder"));
        address->addWidget(up);
        m_Path = new QLineEdit;
        m_Path->setAccessibleName(tr("Device path"));
        m_Path->setObjectName("DevicePath");
        m_Path->setToolTip(tr("Enter a folder and choose Go to browse it."));
        address->addWidget(m_Path);
        auto go = new QPushButton(tr("Go"));
        go->setAutoDefault(false);
        address->addWidget(go);
        layout->addLayout(address);
        connect(up, &QPushButton::clicked, this, [this] { browse(QDir::cleanPath(m_Folder + "/..")); });
        connect(go, &QPushButton::clicked, this, [this] { browse(m_Path->text()); });
        m_List = new QTreeWidget;
        m_List->setObjectName("DeviceFiles");
        m_List->setAccessibleName(tr("Device files"));
        m_List->setHeaderLabels({tr("Name"), tr("Size")});
        m_List->header()->setStretchLastSection(false);
        m_List->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_List->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_List->setRootIsDecorated(false);
        m_List->setUniformRowHeights(true);
        m_List->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        if (!m_Push) m_List->setSelectionMode(QAbstractItemView::ExtendedSelection);
        layout->addWidget(m_List, 1);
        m_Hint = new QLabel;
        m_Hint->setWordWrap(true);
        m_Hint->setProperty("secondary", true);
        layout->addWidget(m_Hint);
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
        m_Accept = buttons->addButton(m_Push ? tr("Push") : tr("Save as…"), QDialogButtonBox::AcceptRole);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, this, &DeviceFiles::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(m_List, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) {
            if (item->data(0, Qt::UserRole).toBool()) browse(m_Folder + item->text(0));
            else if (!m_Push) accept();
        });
        connect(m_List, &QTreeWidget::itemSelectionChanged, this, [this] {
            const auto selected = m_List->selectedItems();
            if (selected.size() == 1) {
                auto item = selected.first();
                m_Path->setText(m_Folder + item->text(0) + (item->data(0, Qt::UserRole).toBool() ? "/" : ""));
            } else {
                m_Path->setText(m_Folder);
            }
            validate();
        });
        connect(m_Path, &QLineEdit::textEdited, this, [this] {
            const QSignalBlocker block(m_List);
            m_List->clearSelection();
            validate();
        });
        connect(&m_Query, &QProcess::finished, this, [this](int code) {
            m_Timeout.stop();
            fill(code == 0 ? m_Query.readAllStandardOutput() : QByteArray());
        });
        connect(&m_Query, &QProcess::errorOccurred, this, [this] { fill({}); });
        m_Timeout.setSingleShot(true);
        connect(&m_Timeout, &QTimer::timeout, &m_Query, &QProcess::kill);
        browse("/sdcard/Download/");
    }

    ~DeviceFiles() override { stopQuery(); }

    QStringList paths() const
    {
        const auto selection = m_List->selectedItems();
        if (selection.size() <= 1) return {m_Path->text()};
        QStringList result;
        for (auto item : selection) {
            if (item->data(0, Qt::UserRole).toBool()) return {};
            result << m_Folder + item->text(0);
        }
        return result;
    }

private:
    void stopQuery()
    {
        m_Timeout.stop();
        if (m_Query.state() != QProcess::NotRunning) {
            const QSignalBlocker block(m_Query);
            m_Query.kill();
            m_Query.waitForFinished(1000);
        }
    }

    void browse(QString path)
    {
        if (!path.startsWith('/')) return;
        stopQuery();
        m_List->clear();
        m_Folder = QDir::cleanPath(path);
        if (!m_Folder.endsWith('/')) m_Folder += '/';
        m_Path->setText(m_Folder);
        m_Query.start(m_Adb, {"-s", m_Serial, "ls", m_Folder});
        m_Timeout.start(6000);
        m_Hint->setText(tr("Reading folder…"));
        m_Accept->setEnabled(false);
    }

    void fill(const QByteArray &listing)
    {
        // Each record contains three hexadecimal words (mode, size, mtime)
        // followed by the complete name, including any spaces.
        static const QRegularExpression entry(R"(^([\da-fA-F]{8}) ([\da-fA-F]{8}) [\da-fA-F]{8} (.+)$)");
        QList<QTreeWidgetItem *> folders, files;
        for (const auto &line : QString::fromUtf8(listing).split('\n')) {
            auto match = entry.match(line.endsWith('\r') ? line.chopped(1) : line);
            if (!match.hasMatch()) continue;
            const auto name = match.captured(3);
            if (name == "." || name == ".." || name.contains('/')) continue;
            const auto kind = match.captured(1).toUInt(nullptr, 16) & 0170000;
            const bool folder = kind == 0040000;
            if (!folder && (m_Push || kind != 0100000)) continue;
            auto item = new QTreeWidgetItem({name});
            item->setData(0, Qt::UserRole, folder);
            item->setIcon(0, Studio::icon(folder ? "folder" : "description"));
            if (!folder) item->setText(1, locale().formattedDataSize(match.captured(2).toUInt(nullptr, 16)));
            (folder ? folders : files).append(item);
        }
        auto less = [](const auto a, const auto b) { return a->text(0).compare(b->text(0), Qt::CaseInsensitive) < 0; };
        std::sort(folders.begin(), folders.end(), less);
        std::sort(files.begin(), files.end(), less);
        m_List->addTopLevelItems(folders + files);
        m_List->setColumnHidden(1, m_Push);
        validate();
        if (listing.isEmpty()) m_Hint->setText(tr("Folder unavailable or empty. Try another path or enter one manually."));
    }

    void validate()
    {
        const auto value = m_Path->text();
        const bool absolute = value.startsWith('/') && !value.contains(QChar::Null)
            && !value.contains('\n') && !value.contains('\r');
        const bool multiple = m_List->selectedItems().size() > 1;
        const bool valid = absolute && (m_Push || (multiple ? !paths().isEmpty() : !value.endsWith('/')));
        if (!m_Push) m_Accept->setText(multiple ? tr("Save to folder…") : tr("Save as…"));
        m_Accept->setEnabled(valid);
        m_Hint->setText(!absolute ? tr("Enter an absolute device path starting with /.")
            : m_Push ? tr("Choose an existing folder. Files with matching names will be replaced.")
                     : tr("Select one or more files, or enter the full path to a file."));
        Studio::fieldError(m_Path, absolute ? QString() : m_Hint->text());
    }

    QString m_Adb, m_Serial, m_Folder;
    bool m_Push;
    QLineEdit *m_Path;
    QTreeWidget *m_List;
    QLabel *m_Hint;
    QPushButton *m_Accept;
    QProcess m_Query;
    QTimer m_Timeout;
};

bool pullFile(const QString &adb, const QString &serial, const QString &remote, const QString &path)
{
    // Stage each file separately. A cancelled pull must not truncate an existing local file.
    const auto fail = [&](const QString &reason) {
        emit ProcessOutput::instance()->commandOutput(QThread::currentThread(), {QObject::tr("Could not save %1. %2").arg(path, reason)});
        return false;
    };
    QTemporaryDir staging;
    if (!staging.isValid()) return fail(staging.errorString());
    const auto temp = staging.filePath("transfer");
    if (ProcessUtils::runCommand(adb, {"-s", serial, "pull", remote, temp}).code != 0) return false;
    const QFileInfo info(temp);
    if (!info.isFile() || info.isSymLink()) return fail(QObject::tr("Select a regular file."));
    QFile input(temp);
    QSaveFile output(path);
    if (!input.open(QIODevice::ReadOnly)) return fail(input.errorString());
    if (!output.open(QIODevice::WriteOnly)) return fail(output.errorString());
    while (!input.atEnd()) {
        if (QThread::currentThread()->isInterruptionRequested()) return false;
        const auto bytes = input.read(1024 * 1024);
        if (bytes.isEmpty()) return fail(input.errorString());
        if (output.write(bytes) != bytes.size()) return fail(output.errorString());
    }
    if (QThread::currentThread()->isInterruptionRequested()) return false;
    if (input.error() != QFile::NoError || output.pos() != info.size())
        return fail(QObject::tr("Transfer incomplete. The destination was left unchanged."));
    if (!output.commit()) return fail(output.errorString());
    emit ProcessOutput::instance()->commandOutput(QThread::currentThread(), {QObject::tr("Saved %1").arg(path)});
    return true;
}
}

void DeviceManager::push(const QString &destination)
{
    const auto device = selected();
    if (!device.canTransfer()) return;
    QWidget *owner = destination.isEmpty() ? static_cast<QWidget *>(this) : m_Explorer;
    const auto files = QFileDialog::getOpenFileNames(owner, tr("Push files to %1").arg(device.serial));
    if (files.isEmpty() || !stillAvailable(device)) return;
    auto folder = destination;
    if (folder.isEmpty()) {
        DeviceFiles dialog(this, m_Adb, device.serial, files);
        if (dialog.exec() != QDialog::Accepted || !stillAvailable(device)) return;
        folder = dialog.paths().value(0);
    } else {
        QMessageBox confirm(QMessageBox::Question, tr("Push files"),
            tr("Send %1 file(s) to %2 on %3?").arg(files.size()).arg(folder, device.serial),
            QMessageBox::Yes | QMessageBox::Cancel, owner);
        confirm.setTextFormat(Qt::PlainText);
        confirm.setInformativeText(tr("Files with matching names will be replaced."));
        confirm.setDefaultButton(QMessageBox::Cancel);
        if (confirm.exec() != QMessageBox::Yes || !stillAvailable(device)) return;
    }
    if (folder.isEmpty()) return;
    if (!folder.endsWith('/')) folder += '/';
    const auto args = QStringList{"-s", device.serial, "push"} + files + QStringList{folder};
    emit taskRequested(tr("Push files"), device.serial, [adb = m_Adb, args](const ToolTask::Progress &) {
        return ProcessUtils::runCommand(adb, args).code == 0;
    });
}

void DeviceManager::pull(const QStringList &selection)
{
    const auto device = selected();
    if (!device.canTransfer()) return;
    QWidget *owner = selection.isEmpty() ? static_cast<QWidget *>(this) : m_Explorer;
    auto sources = selection;
    if (sources.isEmpty()) {
        DeviceFiles dialog(this, m_Adb, device.serial);
        if (dialog.exec() != QDialog::Accepted || !stillAvailable(device)) return;
        sources = dialog.paths();
    }
    if (sources.isEmpty()) return;
    QStringList targets;
    const auto downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (sources.size() == 1) {
        const auto path = QFileDialog::getSaveFileName(owner, tr("Save file from %1").arg(device.serial),
            QDir(downloads).filePath(QFileInfo(sources.first()).fileName()));
        if (path.isEmpty()) return;
        targets << path;
    } else {
        const auto folder = QFileDialog::getExistingDirectory(owner, tr("Save files from %1").arg(device.serial), downloads);
        if (folder.isEmpty()) return;
        for (const auto &source : sources) {
            const auto name = source.section('/', -1);
            const auto path = QDir(folder).filePath(name);
            if (name.contains('\\') || name.contains(':') || name == "." || name == ".." || name.isEmpty()
                    || QFileInfo::exists(path) || QFileInfo(path).isSymLink() || targets.contains(path, Qt::CaseInsensitive)) {
                QMessageBox::warning(owner, tr("Pull files"),
                    tr("A file name conflicts with the destination. Choose another folder or save files individually."));
                return;
            }
            targets << path;
        }
    }
    if (!stillAvailable(device)) return;
    emit taskRequested(tr("Pull files"), device.serial, [adb = m_Adb, sources, targets, serial = device.serial](const ToolTask::Progress &report) {
        for (int i = 0; i < sources.size(); ++i) {
            if (QThread::currentThread()->isInterruptionRequested()) return false;
            report(0, tr("File %1 of %2").arg(i + 1).arg(sources.size()));
            if (!pullFile(adb, serial, sources.at(i), targets.at(i))) return false;
        }
        return true;
    });
}
