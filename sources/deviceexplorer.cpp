#include "deviceexplorer.h"
#include "devicemanager.h"
#include "processutils.h"
#include "studio.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QShortcut>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>

QString DeviceFs::quote(QString value)
{
    // adb shell joins its arguments before passing the command to Android's shell.
    return "'" + value.replace("'", "'\\''") + "'";
}

bool DeviceFs::validName(const QString &name)
{
    return !name.isEmpty() && name != "." && name != ".." && !name.contains('/')
        && !name.contains('\n') && !name.contains('\r') && !name.contains(QChar::Null)
        && !name.contains(QChar::ReplacementCharacter);
}

QList<DeviceFs::Entry> DeviceFs::parse(const QByteArray &data)
{
    static const QRegularExpression record(R"(^(\S{10}) (\d+) (-?\d+) (\S+) (\S+) \./(.+)$)");
    QList<Entry> result;
    for (const auto &line : QString::fromUtf8(data).split('\n')) {
        const auto match = record.match(line.endsWith('\r') ? line.chopped(1) : line);
        if (!match.hasMatch() || !validName(match.captured(6))) continue;
        result.append({match.captured(6), match.captured(1), match.captured(4), match.captured(5),
                       match.captured(2).toLongLong(), match.captured(3).toLongLong()});
    }
    return result;
}

namespace {
enum Role { Path = Qt::UserRole, Type, Loaded, Numeric };

QString parentPath(const QString &path)
{
    return path.lastIndexOf('/') <= 0 ? "/" : path.left(path.lastIndexOf('/'));
}

class FileItem : public QTreeWidgetItem
{
    bool operator<(const QTreeWidgetItem &other) const override
    {
        const auto column = treeWidget()->sortColumn();
        const bool folder = data(0, Type) == "d";
        if (folder != (other.data(0, Type) == "d"))
            return folder == (treeWidget()->header()->sortIndicatorOrder() == Qt::AscendingOrder);
        if (column == 1 || column == 2)
            return data(column, Numeric).toLongLong() < other.data(column, Numeric).toLongLong();
        return text(column).compare(other.text(column), Qt::CaseInsensitive) < 0;
    }
};
}

DeviceExplorer::DeviceExplorer(DeviceManager *manager) : QDialog(manager), m_Manager(manager)
{
    setObjectName("DeviceExplorer");
    setWindowFlag(Qt::WindowMaximizeButtonHint);
    resize(900, 560);
    auto layout = Studio::dialogLayout(this);
    auto location = new QHBoxLayout;
    layout->addLayout(location);
    auto actions = new QHBoxLayout;
    layout->addLayout(actions);
    const auto button = [this](QHBoxLayout *row, const QString &icon, const QString &title,
                               QKeySequence key = {}, bool label = true) {
        auto action = new QAction(Studio::icon(icon), title, this);
        if (!key.isEmpty()) {
            action->setShortcut(key);
            action->setToolTip(title + " (" + key.toString(QKeySequence::NativeText) + ")");
        }
        addAction(action);
        row->addWidget(Studio::button(action, this, label));
        return action;
    };
    m_Up = button(location, "arrow_back", tr("Parent folder"), Qt::ALT | Qt::Key_Up, false);
    connect(m_Up, &QAction::triggered, this, [this] { navigate(parentPath(m_Folder)); });
    m_Path = new QLineEdit;
    m_Path->setObjectName("RemotePath");
    m_Path->setAccessibleName(tr("Device folder"));
    m_Path->setPlaceholderText(tr("Enter an absolute device path"));
    m_Path->setToolTip(tr("Enter a folder path and press Enter (Ctrl+L)"));
    location->addWidget(m_Path, 1);
    connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_L), this), &QShortcut::activated,
            this, [this] { m_Path->setFocus(); m_Path->selectAll(); });
    connect(m_Path, &QLineEdit::returnPressed, this, [this] { navigate(m_Path->text()); });
    connect(button(location, "refresh", tr("Refresh"), Qt::Key_F5, false), &QAction::triggered,
            this, [this] { navigate(m_Folder, true); });
    connect(button(location, "folder", tr("Root")), &QAction::triggered, this, [this] { navigate("/"); });
    connect(button(location, "android", tr("Shared storage")), &QAction::triggered, this, [this] { navigate("/sdcard"); });

    m_Push = button(actions, "upload", tr("Push files…"));
    m_Pull = button(actions, "download", tr("Pull files…"));
    m_New = button(actions, "folder", tr("New folder…"));
    m_Rename = button(actions, "draft", tr("Rename…"), Qt::Key_F2);
    m_Delete = button(actions, "delete_sweep", tr("Delete…"));
    actions->addStretch();
    m_Copy = button(actions, "content_copy", tr("Copy path"));
    m_Tree = new QTreeWidget;
    m_Tree->setObjectName("ExplorerTree");
    m_Tree->setAccessibleName(tr("Device files and folders"));
    m_Tree->setHeaderLabels({tr("Name"), tr("Size"), tr("Modified"), tr("Permissions"), tr("Owner"), tr("Group")});
    m_Tree->setUniformRowHeights(true);
    m_Tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_Tree->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_Tree->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_Tree->setSortingEnabled(true);
    m_Tree->sortByColumn(0, Qt::AscendingOrder);
    m_Tree->setColumnWidth(0, 270);
    m_Tree->setColumnWidth(2, 155);
    m_Tree->setColumnWidth(3, 110);
    m_Tree->setIndentation(18);
    layout->addWidget(m_Tree, 1);
    m_Status = new QLabel;
    m_Status->setTextFormat(Qt::PlainText);
    m_Status->setWordWrap(true);
    m_Status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_Status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_Status);
    m_Outcome = new QLabel;
    m_Outcome->setTextFormat(Qt::PlainText);
    m_Outcome->setWordWrap(true);
    m_Outcome->hide();
    layout->addWidget(m_Outcome);
    connect(manager, &DeviceManager::taskRequested, this, [this](const QString &title, const QString &serial) {
        if (!isVisible() || serial != m_Device.serial) return;
        m_Outcome->setText(tr("%1 in progress…").arg(title));
        m_Outcome->show();
    });
    connect(manager, &DeviceManager::taskFinished, this,
            [this](const QString &serial, const QString &message, ToolTask::Result result) {
        if (!isVisible() || serial != m_Device.serial) return;
        m_Outcome->setText(message);
        m_Outcome->show();
        if (m_Device.canTransfer() && result != ToolTask::Failed) navigate(m_Folder, true);
    });
    m_Copy->setShortcut(QKeySequence::Copy);
    m_Delete->setShortcut(QKeySequence::Delete);
    for (auto action : {m_Copy, m_Delete}) {
        removeAction(action);
        action->setShortcutContext(Qt::WidgetShortcut);
        m_Tree->addAction(action);
    }
    connect(m_Tree, &QTreeWidget::itemSelectionChanged, this, &DeviceExplorer::updateActions);
    connect(m_Tree, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem *item) {
        if (!item->data(0, Loaded).toBool()) readFolder(item->data(0, Path).toString(), item);
    });
    m_Tree->setExpandsOnDoubleClick(false);
    connect(m_Tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item) {
        const auto kind = item->data(0, Type).toString();
        if (kind == "d" || kind == "l") navigate(item->data(0, Path).toString());
        else if (m_Pull->isEnabled()) m_Pull->trigger();
    });
    m_Tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_Tree, &QWidget::customContextMenuRequested, this, [this](const QPoint &point) {
        QMenu menu(this);
        menu.addActions({m_Push, m_Pull, m_Copy});
        menu.addSeparator();
        menu.addActions({m_New, m_Rename, m_Delete});
        menu.exec(m_Tree->viewport()->mapToGlobal(point));
    });
    connect(m_Copy, &QAction::triggered, this, [this] {
        const auto selected = paths();
        QApplication::clipboard()->setText(selected.isEmpty() ? m_Folder : selected.join('\n'));
    });
    connect(m_Push, &QAction::triggered, this, [this] { m_Manager->push(destination()); });
    connect(m_Pull, &QAction::triggered, this, [this] { m_Manager->pull(paths()); });
    for (auto action : {m_New, m_Rename, m_Delete}) {
        connect(action, &QAction::triggered, this, [this, action] { changeEntry(action); });
    }
}

void DeviceExplorer::hideEvent(QHideEvent *event)
{
    resetTree();
    m_Device.transport.clear();
    m_Device.status.clear();
    QDialog::hideEvent(event);
}

void DeviceExplorer::sync()
{
    const auto next = m_Manager->selected();
    const bool switched = m_Device.serial != next.serial || m_Device.transport != next.transport
        || m_Device.status != next.status || m_Device.fastboot != next.fastboot;
    if (switched) {
        resetTree();
        m_Outcome->hide();
        if (!next.serial.isEmpty() && next.serial != m_Device.serial) m_Folder.clear();
        m_Device = next;
        setWindowTitle(next.serial.isEmpty() ? tr("Device files") : tr("Device files · %1").arg(next.serial));
        m_Path->setEnabled(next.canTransfer());
        if (next.canTransfer()) {
            navigate(m_Folder.isEmpty() ? (next.online() ? "/sdcard" : "/") : m_Folder);
        } else {
            m_Path->clear();
            m_Status->setText(tr("Device unavailable. Select a connected device in Device manager."));
        }

    }
    updateActions();
}

void DeviceExplorer::resetTree()
{
    for (auto reader : std::as_const(m_Readers)) {
        reader->disconnect(this);
        reader->kill();
    }
    m_Readers.clear();
    m_Pending.clear();
    m_Ready = false;
    m_Tree->clear();
}

void DeviceExplorer::navigate(QString path, bool refresh)
{
    if (!m_Device.canTransfer()) return;
    if (!path.startsWith('/') || path.contains('\n') || path.contains('\r') || path.contains(QChar::Null)) {
        m_Status->setText(tr("Enter an absolute device folder starting with /."));
        return;
    }
    m_Expanded.clear();
    if (refresh) {
        for (QTreeWidgetItemIterator it(m_Tree); *it; ++it)
            if ((*it)->isExpanded()) m_Expanded.insert((*it)->data(0, Path).toString());
    }
    resetTree();
    while (path.size() > 1 && path.endsWith('/')) path.chop(1);
    m_Folder = path;
    m_Path->setText(path);
    m_Path->setCursorPosition(path.size());
    updateActions();
    readFolder(path, nullptr);
}

void DeviceExplorer::readFolder(const QString &folder, QTreeWidgetItem *parent)
{
    if (parent) {
        parent->setData(0, Loaded, true);
        // Expanding many folders at once must not start an unbounded number of clients.
        if (m_Readers.size() >= 4) {
            m_Pending.enqueue(parent);
            return;
        }
    }
    m_Status->setText(tr("Reading %1…").arg(folder));
    auto reader = new QProcess(this);
    m_Readers.insert(reader);
    const auto finish = [this, reader, folder, parent](int code) {
        reader->deleteLater();
        if (!m_Readers.remove(reader)) return;
        while (!m_Pending.isEmpty()) {
            auto item = m_Pending.dequeue();
            if (item->isExpanded()) {
                readFolder(item->data(0, Path).toString(), item);
                break;
            }
            item->setData(0, Loaded, false);
        }
        const auto data = reader->readAllStandardOutput();
        const auto entries = DeviceFs::parse(data);
        const auto error = QString::fromUtf8(reader->readAllStandardError()).trimmed();
        if (code != 0 || reader->exitStatus() != QProcess::NormalExit || reader->property("timeout").toBool()
            || (entries.isEmpty() && (!error.isEmpty() || !data.isEmpty()))) {
            if (parent) {
                parent->setExpanded(false);
                parent->setData(0, Loaded, false);
            }
            const auto reason = reader->property("timeout").toBool() ? tr("Request timed out.")
                : error.isEmpty() ? tr("Check the device connection and shell tools.") : error.section('\n', 0, 0);
            m_Status->setText(tr("Cannot read %1. %2").arg(folder, reason));
            return;
        }
        if (!parent) m_Ready = true;
        QList<QTreeWidgetItem *> items, expand;
        for (const auto &entry : entries) {
            auto item = new FileItem;
            const auto kind = entry.permissions.left(1);
            const auto path = (folder == "/" ? folder : folder + "/") + entry.name;
            item->setData(0, Path, path);
            item->setData(0, Type, kind);
            item->setText(0, entry.name);
            item->setToolTip(0, path.toHtmlEscaped());
            item->setIcon(0, Studio::icon(kind == "d" ? "folder" : kind == "l" ? "open_in_new"
                : entry.name.endsWith(".apk", Qt::CaseInsensitive) ? "package_2" : "description"));
            if (kind == "d") {
                item->setChildIndicatorPolicy(QTreeWidgetItem::ShowIndicator);
                if (m_Expanded.remove(path)) expand << item;
            } else if (kind == "-") {
                item->setText(1, locale().formattedDataSize(entry.size));
                item->setData(1, Numeric, entry.size);
            } else if (kind == "l") {
                item->setText(1, tr("Link"));
            }
            item->setText(2, QDateTime::fromSecsSinceEpoch(entry.modified).toString("yyyy-MM-dd HH:mm"));
            item->setData(2, Numeric, entry.modified);
            item->setText(3, entry.permissions);
            item->setText(4, entry.owner);
            item->setText(5, entry.group);
            items.append(item);
        }
        if (parent) {
            parent->addChildren(items);
            if (items.isEmpty()) parent->setChildIndicatorPolicy(QTreeWidgetItem::DontShowIndicatorWhenChildless);
        } else {
            m_Tree->addTopLevelItems(items);
        }
        auto status = items.isEmpty() ? tr("Empty folder")
            : items.size() == 1 ? tr("1 entry") : tr("%1 entries").arg(items.size());
        if (!error.isEmpty() || code != 0) status += tr(" · Some entries are unavailable to the device shell.");
        m_Status->setText(folder + "   ·   " + status);
        updateActions();
        for (auto item : expand) item->setExpanded(true);
    };
    connect(reader, &QProcess::finished, this, finish);
    connect(reader, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(-1);
    });
    connect(reader, &QProcess::finished, reader, &QObject::deleteLater);
    QTimer::singleShot(12000, reader, [reader] {
        if (reader->state() == QProcess::NotRunning) return;
        reader->setProperty("timeout", true);
        reader->kill();
    });
    // Batch stat calls and exclude line breaks before building line-oriented records.
    // The positional path is the only variable input to the Android shell.
    const auto command = "cd " + DeviceFs::quote(folder)
        + " && find . -mindepth 1 -maxdepth 1 ! -name '*\n*' ! -name '*\r*'"
          " -exec stat -c '%A %s %Y %U %G %n' {} +";
    reader->start(m_Manager->m_Adb, {"-s", m_Device.serial, "shell", "-T", command});
}

QStringList DeviceExplorer::paths() const
{
    QStringList result;
    for (auto item : m_Tree->selectedItems()) result << item->data(0, Path).toString();
    return result;
}

QString DeviceExplorer::destination() const
{
    const auto selection = m_Tree->selectedItems();
    if (selection.size() != 1) return m_Folder;
    auto item = selection.first();
    const auto path = item->data(0, Path).toString();
    return item->data(0, Type) == "d" ? path : parentPath(path);
}

void DeviceExplorer::updateActions()
{
    const auto items = m_Tree->selectedItems();
    const bool available = m_Device.canTransfer() && m_Ready && !m_Manager->m_Busy;
    m_Up->setEnabled(m_Device.canTransfer() && m_Folder != "/");
    m_Copy->setEnabled(m_Device.canTransfer());
    m_Push->setEnabled(available && items.size() <= 1);
    m_New->setEnabled(available && items.size() <= 1);
    m_Pull->setEnabled(available && !items.isEmpty() && std::all_of(items.begin(), items.end(),
        [](auto item) { return item->data(0, Type) == "-"; }));
    const bool single = available && items.size() == 1 && (items.first()->data(0, Type) == "-"
        || items.first()->data(0, Type) == "d" || items.first()->data(0, Type) == "l");
    m_Rename->setEnabled(single);
    m_Delete->setEnabled(single);
}

void DeviceExplorer::changeEntry(QAction *action)
{
    const auto device = m_Device;
    const bool create = action == m_New;
    if (!create && m_Tree->selectedItems().size() != 1) return;
    const auto source = create ? destination() : paths().value(0);
    if (source.isEmpty()) return;
    QString command, title;
    if (action == m_Delete) {
        const bool folder = m_Tree->selectedItems().first()->data(0, Type) == "d";
        QMessageBox confirm(QMessageBox::Warning, tr("Delete on device"),
            tr("Delete %1 from %2?").arg(source, device.serial), QMessageBox::Cancel, this);
        confirm.setTextFormat(Qt::PlainText);
        confirm.setInformativeText(folder ? tr("Only empty folders can be removed.") : tr("This action cannot be undone."));
        auto remove = confirm.addButton(tr("Delete"), QMessageBox::DestructiveRole);
        confirm.setDefaultButton(QMessageBox::Cancel);
        confirm.exec();
        if (confirm.clickedButton() != remove) return;
        title = tr("Delete on device");
        command = (folder ? "rmdir " : "rm ") + DeviceFs::quote(source);
    } else {
        title = create ? tr("New folder") : tr("Rename");
        const auto oldName = source.section('/', -1);
        bool ok = false;
        auto name = QInputDialog::getText(this, title, tr("Name"), QLineEdit::Normal, create ? QString() : oldName, &ok);
        if (!ok || (!create && name == oldName)) return;
        if (!DeviceFs::validName(name)) {
            QMessageBox::warning(this, title, tr("Enter one name without slashes or line breaks."));
            return;
        }
        const auto base = create ? source : parentPath(source);
        const auto path = DeviceFs::quote((base == "/" ? base : base + "/") + name);
        if (create) {
            command = "mkdir " + path;
        } else {
            // Refuse collisions, including dangling symlinks and existing folders.
            command = "if [ -e " + path + " ] || [ -L " + path
                + " ]; then echo 'Name already exists' >&2; exit 1; fi; mv -nT " + DeviceFs::quote(source) + " " + path;
        }
    }
    if (!m_Manager->stillAvailable(device)) return;
    emit m_Manager->taskRequested(title, device.serial, [adb = m_Manager->m_Adb, device, command](const ToolTask::Progress &) {
        return ProcessUtils::runCommand(adb, {"-s", device.serial, "shell", "-T", command}, 30).code == 0;
    });
}
