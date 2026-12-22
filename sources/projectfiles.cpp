#include "mainwindow.h"
#include "sourcecodeedit.h"
#include "studio.h"
#include "hexedit.h"
#include "imageviewerwidget.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QInputDialog>
#include <QMenu>
#include <QPromise>
#include <QThreadPool>
#include <QMessageBox>
#include <QSettings>
#include <QStatusBar>

namespace {
QByteArray diskState(const QString &path)
{
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)) {
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) && file.error() == QFile::NoError ? hash.result() : QByteArray();
}

bool reloadWidget(QWidget *widget, const QString &path)
{
    if (auto editor = qobject_cast<SourceCodeEdit *>(widget)) {
        return editor->reload();
    }
    if (auto hex = qobject_cast<HexEdit *>(widget)) {
        return hex->open(path);
    }
    auto image = qobject_cast<ImageViewerWidget *>(widget);
    return image && image->open(path);
}
}

void MainWindow::watchFile(const QString &path)
{
    const auto directory = QFileInfo(path).absolutePath();
    if (!m_FileWatcher.directories().contains(directory)) {
        m_FileWatcher.addPath(directory);
    }
    if (!m_FileWatcher.files().contains(path) && QFileInfo(path).isFile()) {
        m_FileWatcher.addPath(path);
    }
    m_DiskState[path] = diskState(path);
    m_IgnoredState.remove(path);
}

void MainWindow::checkDisk()
{
    const auto paths = m_CheckAll || m_PendingPaths.isEmpty() ? m_DiskState.keys() : m_PendingPaths.values();
    m_PendingPaths.clear();
    m_CheckAll = false;
    bool resourcesChanged = false;
    for (const auto &path : paths) {
        auto widget = findTabWidget(path);
        if (!widget) {
            continue;
        }
        const auto state = diskState(path);
        if (!state.isEmpty() && !m_FileWatcher.files().contains(path)) {
            m_FileWatcher.addPath(path);
        }
        if (state == m_DiskState.value(path)) {
            m_IgnoredState.remove(path);
            continue;
        }
        if (m_IgnoredState.contains(path) && m_IgnoredState.value(path) == state) {
            continue;
        }
        resourcesChanged |= path.contains("/res/") && path.endsWith(".xml");
        const auto name = QFileInfo(path).fileName();
        if (!state.isEmpty() && !tabModified(widget) && reloadWidget(widget, path)) {
            watchFile(path);
            statusBar()->showMessage(tr("Reloaded %1 after an external change.").arg(name), 5000);
        } else {
            m_IgnoredState.insert(path, state);
            if (state.isEmpty()) {
                if (auto edit = qobject_cast<SourceCodeEdit *>(widget)) {
                    edit->document()->setModified(true);
                }
            }
            statusBar()->showMessage(!state.isEmpty() && !tabModified(widget)
                ? tr("Cannot reload %1 in this editor. The open copy is preserved. Reopen to inspect the new format.").arg(name)
                : state.isEmpty() ? tr("%1 is missing or unreadable. The open copy is preserved.").arg(name)
                : tr("%1 changed on disk. Your edits are preserved. Use File → Reload from disk to discard them.").arg(name));
        }
    }
    if (resourcesChanged) indexProjects();
}

bool MainWindow::canOverwrite(const QString &path, QString *error)
{
    const auto state = diskState(path);
    if (error) {
        if (!state.isEmpty() && state == m_DiskState.value(path)) return true;
        *error = tr("File changed on disk or could not be read. Review it in the editor.");
        return false;
    }
    if (QFileInfo(path).isDir() || !m_DiskState.contains(path) || m_DiskState.value(path) == state) {
        return true;
    }
    return QMessageBox::warning(this, tr("File changed on disk"),
        tr("%1 was changed or removed outside APK Studio. Save your open copy over the disk version?").arg(path),
        QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel) == QMessageBox::Save;
}

void MainWindow::reloadCurrent()
{
    const int index = m_SplitActive && m_Split ? findTabIndex(m_Split->filePath()) : m_TabEditors->currentIndex();
    auto widget = m_TabEditors->widget(index);
    if (!widget) {
        return;
    }
    const auto path = m_TabEditors->tabToolTip(index);
    if (tabModified(widget) && QMessageBox::question(this, tr("Reload from disk"),
            tr("Discard unsaved edits to %1 and reload it?").arg(path),
            QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Discard) {
        return;
    }
    if (reloadWidget(widget, path)) {
        watchFile(path);
        if (path.contains("/res/") && path.endsWith(".xml")) indexProjects();
        statusBar()->clearMessage();
    } else {
        QMessageBox::warning(this, tr("Reload from disk"), tr("Could not read %1.").arg(path));
    }
}

void MainWindow::projectFileActions(QMenu &menu, const QString &path, int type)
{
    const auto directory = type == File ? QFileInfo(path).absolutePath() : path;
    menu.addAction(Studio::icon("draft"), tr("New file..."), this, [this, directory] {
        changeFile(directory, false, false);
    });
    if (type == File) {
        menu.addAction(tr("Rename file..."), this, [this, path] { changeFile(path, true, false); });
        menu.addAction(Studio::icon("delete_sweep"), tr("Move file to trash..."), this, [this, path] {
            changeFile(path, false, true);
        });
    }
    menu.addSeparator();
}

void MainWindow::changeFile(const QString &path, bool rename, bool remove)
{
    if (!m_TaskFolder.isEmpty() && (path == m_TaskFolder || path.startsWith(m_TaskFolder + '/'))) {
        statusBar()->showMessage(tr("Wait for the active task before changing project files."), 5000);
        return;
    }
    const QFileInfo info(path);
    const QDir directory = rename || remove ? info.dir() : QDir(path);
    if (!directory.exists()) {
        return;
    }
    if (info.isSymLink() || info.isJunction() || ((rename || remove) && !info.isFile())) {
        QMessageBox::warning(this, tr("Project files"), tr("Choose a regular file or folder."));
        return;
    }
    QString target;
    if (!remove) {
        const auto name = QInputDialog::getText(this, rename ? tr("Rename file") : tr("New file"),
            tr("File name"), QLineEdit::Normal, rename ? info.fileName() : QString()).trimmed();
        if (name.isEmpty() || (rename && name == info.fileName())) {
            return;
        }
        target = directory.absoluteFilePath(name);
        if (name.contains('/') || name.contains('\\') || name.contains(':') || name == "." || name == ".."
                || name.compare(".git", Qt::CaseInsensitive) == 0 || QFileInfo::exists(target) || QFileInfo(target).isSymLink()) {
            QMessageBox::warning(this, tr("Project files"), tr("Choose an unused file name without a path."));
            return;
        }
    }
    const int index = rename || remove ? findTabIndex(path) : -1;
    if (index >= 0 && !confirmClose(index)) {
        return;
    }
    if (remove && QMessageBox::question(this, tr("Move file to trash"),
            tr("Move %1 to the trash?").arg(path), QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }
    QFile file(path);
    if (!rename && !remove) {
        file.setFileName(target);
    }
    const bool ok = remove ? file.moveToTrash() : rename ? file.rename(target) : file.open(QIODevice::NewOnly | QIODevice::WriteOnly);
    file.close();
    if (!ok) {
        QMessageBox::warning(this, tr("Project files"), file.errorString());
        return;
    }
    if (index >= 0) {
        removeTab(index);
    }
    if (rename || remove) {
        QSettings settings;
        for (const auto key : {"editor_bookmarks", "editor_notes"}) {
            auto entries = settings.value(key).toMap();
            const auto marks = entries.take(path);
            if (rename && marks.isValid()) entries.insert(target, marks);
            settings.setValue(key, entries);
        }
    }
    refreshProjectFiles(remove ? path : target);
    if (!remove && (!rename || index >= 0)) {
        openFile(target);
    }
}

void MainWindow::indexProjects()
{
    m_FileIndexJob.cancel();
    QStringList roots;
    for (int i = 0; i < m_ProjectsTree->topLevelItemCount(); ++i) {
        roots << m_ProjectsTree->topLevelItem(i)->data(0, Qt::UserRole + 2).toString();
    }
    QPromise<ProjectIndex> task;
    task.start();
    m_FileIndexJob.setFuture(task.future());
    QThreadPool::globalInstance()->start([task = std::move(task), roots]() mutable {
        ProjectIndex index;
        auto pending = roots;
        while (!pending.isEmpty() && !task.isCanceled()) {
            const auto folder = pending.takeLast();
            index.folders << folder;
            const auto entries = QDir(folder).entryInfoList(
                QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
            for (const auto &entry : entries) {
                if (task.isCanceled()) break;
                if (entry.isSymLink() || entry.isJunction() || entry.fileName() == ".git") continue;
                if (entry.isDir()) pending << entry.absoluteFilePath();
                else if (entry.isFile()) index.files << entry.absoluteFilePath();
            }
        }
        index.files.removeDuplicates();
        index.folders.removeDuplicates();
        for (const auto &root : roots) {
            if (task.isCanceled()) break;
            index.resources[root] = Insight::catalog(root, index.files, [&] { return task.isCanceled(); });
        }
        if (!task.isCanceled()) task.addResult(std::move(index));
        task.finish();
    });
}

QTreeWidgetItem *MainWindow::treeItem(const QString &path)
{
    if (path.isEmpty()) return nullptr;
    const auto root = projectForFile(path);
    for (int i = 0; i < m_ProjectsTree->topLevelItemCount(); ++i) {
        auto node = m_ProjectsTree->topLevelItem(i);
        if (node->data(0, Qt::UserRole + 2).toString() != root) continue;
        if (root == path) return node;
        const auto parts = QDir(root).relativeFilePath(path).split('/');
        for (const auto &part : parts) {
            if (!node->data(0, Qt::UserRole + 4).toBool()) reloadChildren(node);
            QTreeWidgetItem *next = nullptr;
            for (int j = 0; j < node->childCount(); ++j) {
                if (node->child(j)->text(0) == part) {
                    next = node->child(j);
                    break;
                }
            }
            if (!next) return nullptr;
            node = next;
        }
        return node;
    }
    return nullptr;
}

void MainWindow::refreshProjectFiles(const QString &path)
{
    const auto root = projectForFile(path);
    if (root.isEmpty()) return;
    auto dir = QFileInfo(path).dir();
    auto parent = treeItem(dir.absolutePath());
    while (!parent && dir.absolutePath() != root && dir.cdUp()) parent = treeItem(dir.absolutePath());
    if (!parent) return;
    QStringList expanded;
    for (QTreeWidgetItemIterator it(parent); *it && (*it == parent || (*it)->parent()); ++it) {
        if ((*it)->isExpanded()) expanded << (*it)->data(0, Qt::UserRole + 2).toString();
    }
    reloadChildren(parent);
    for (const auto &folder : expanded) {
        if (auto node = treeItem(folder)) node->setExpanded(true);
    }
    auto selected = treeItem(path);
    m_ProjectsTree->setCurrentItem(selected ? selected : parent);
    if (selected) m_ProjectsTree->scrollToItem(selected);
    indexProjects();
    if (path.endsWith(".smali", Qt::CaseInsensitive)) invalidateOverview();
    updateBuildActions();
}
