#include "studiomcp.h"
#include "mcpschema.h"
#include "mainwindow.h"
#include "sourcecodeedit.h"
#include "manifest.h"
#include "processutils.h"
#include <QApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QMenu>
#include <QPushButton>
#include <QSaveFile>
#include <QTextBlock>
#include <QThread>

using namespace Mcp;

QString StudioMcp::project() const
{
    const auto root = w->activeProjectFolder();
    if (root.isEmpty()) throw tr("Open a project first.");
    return local(root, true);
}

SourceCodeEdit *StudioMcp::editor() const
{
    auto edit = w->activeEditor();
    if (!edit) throw tr("Select a text editor first.");
    return edit;
}

namespace
{
QString projectPath(const QString &root, const QString &relative)
{
    const auto name = QDir::fromNativeSeparators(relative);
    if (name.isEmpty() || name.contains(':') || name.startsWith('/') || QDir::isAbsolutePath(name))
        throw QString("Expected a project-relative path.");
    QString path = root;
    for (const auto &part : name.split('/')) {
        if (part.isEmpty() || part == "." || part == ".." || part.endsWith(' ') || part.endsWith('.')
            || part.compare(".git", Qt::CaseInsensitive) == 0)
            throw QString("Invalid path component.");
        path = QDir(path).filePath(part);
        QFileInfo file(path);
        if (file.isSymLink() || file.isJunction()) throw QString("Linked paths are not supported.");
    }
    return path;
}

// Qt's revision counter also changes when the highlighter formats blocks.
QString revision(SourceCodeEdit *edit)
{
    const auto text = edit->document()->toRawText().toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(text, QCryptographicHash::Sha256).toHex());
}

Obj position(SourceCodeEdit *edit)
{
    auto c = edit->textCursor();
    return { { "path", edit->filePath() }, { "revision", revision(edit) },
        { "modified", edit->document()->isModified() }, { "readOnly", edit->isReadOnly() },
        { "lines", edit->blockCount() }, { "line", c.blockNumber() + 1 }, { "column", c.positionInBlock() + 1 },
        { "selectionStart", c.selectionStart() }, { "selectionEnd", c.selectionEnd() } };
}

Obj location(const SearchMatch &match)
{
    return { { "path", match.filePath }, { "line", match.lineNumber }, { "column", match.matchStart + 1 },
        { "length", match.matchLength }, { "text", match.lineText.left(1000) } };
}
}

void StudioMcp::workspaceTools()
{
    server.add("workspace_state", "List open projects, tabs, active selection and task.", { }, { }, true,
        [this](const Obj &) {
            Array roots, tabs;
            for (int i = 0; i < w->m_ProjectsTree->topLevelItemCount(); ++i)
                roots.append(w->m_ProjectsTree->topLevelItem(i)->data(0, Qt::UserRole + 2).toString());
            for (int i = 0; i < w->m_TabEditors->count(); ++i)
                tabs.append(Obj {
                    { "id", w->tabId(i) }, { "modified", MainWindow::tabModified(w->m_TabEditors->widget(i)) } });
            Obj state { { "projects", roots }, { "activeProject", w->activeProjectFolder() }, { "tabs", tabs },
                { "activeTab", w->tabId(w->m_TabEditors->currentIndex()) }, { "busy", bool(w->m_Task) },
                { "indexing", w->m_FileIndexJob.isRunning() },
                { "modal", bool(QApplication::activeModalWidget()) } };
            if (auto edit = w->activeEditor()) state.insert("editor", position(edit));
            return state;
        });
    server.add("project_open", "Open a local decoded project or folder and select it.",
        { { "path", str("Absolute directory.") } }, { "path" }, false, [this](const Obj &a) {
            const auto root = local(a["path"].toString(), true);
            w->openProject(root);
            return Obj { { "project", root }, { "buildable", QFileInfo::exists(root + "/apktool.yml") } };
        });
    server.add("project_files", "List indexed files under the active project, optionally filtered by path.",
        paged({ { "query", str("Path fragment.") } }), { }, true, [this](const Obj &a) {
            const auto root = project() + "/";
            Page page(a);
            for (const auto &path : std::as_const(w->m_Index.files)) {
                if (!path.startsWith(root)) continue;
                const auto name = path.mid(root.size());
                if (name.contains(a["query"].toString(), Qt::CaseInsensitive) && !page.add(name)) break;
            }
            auto result = page.result();
            result["indexing"] = w->m_FileIndexJob.isRunning();
            return result;
        });
    server.add("project_create", "Create a new file or directory in the active project. Never overwrites.",
        { { "path", str("Relative path.") }, { "directory", flag("Create a folder.") },
            { "text", str("Initial UTF-8 text.", true) } },
        { "path" }, false, [this](const Obj &a) {
            if (w->m_Task) throw tr("Wait for the current task.");
            const auto path = projectPath(project(), a["path"].toString());
            if (a["directory"].toBool()) {
                if (!QDir().mkdir(path)) throw tr("Could not create directory.");
            } else {
                QFile file(path);
                if (!file.open(QIODevice::NewOnly | QIODevice::WriteOnly)) throw file.errorString();
                const auto bytes = a["text"].toString().toUtf8();
                if (file.write(bytes) != bytes.size() || !file.flush()) {
                    file.remove();
                    throw tr("Could not write new file.");
                }
            }
            w->refreshProjectFiles(path);
            return Obj { { "path", path } };
        });
    server.add("project_manage",
        "Rename or move a closed file within the project, or move it to trash. Confirm by repeating its relative "
        "path.",
        { { "path", str("Relative file path.") }, { "confirm", str("Repeat the path.") },
            { "destination", str("New relative path.") }, { "operation", choice({ "rename", "trash" }) } },
        { "path", "confirm", "operation" }, false, [this](const Obj &a) {
            if (w->m_Task || a["path"] != a["confirm"]) throw tr("Task in progress or confirmation mismatch.");
            const auto root = project();
            const auto path = local(projectPath(root, a["path"].toString()));
            if (w->findTabWidget(path)) throw tr("Close the file first.");
            const bool rename = a["operation"] == "rename";
            const auto dest = rename ? projectPath(root, a["destination"].toString()) : QString();
            if (!(rename ? QFile::rename(path, dest) : QFile::moveToTrash(path)))
                throw tr("File operation failed.");
            w->refreshProjectFiles(path);
            if (rename) w->refreshProjectFiles(dest);
            return Obj { { "path", path }, { "destination", dest } };
        });
    server.add("editor_open",
        "Open an existing project-relative or absolute file. Optionally jump to a one-based line.",
        { { "path", str("File path.") }, { "line", number("Line number.", 1) } }, { "path" }, false,
        [this](const Obj &a) {
            auto path = a["path"].toString();
            if (QDir::isRelativePath(path)) path = projectPath(project(), path);
            path = local(path);
            if (QFileInfo(path).size() > 32 * 1024 * 1024) throw tr("Open files larger than 32 MiB manually.");
            w->openFile(path);
            if (!w->findTabWidget(path)) throw tr("Could not open file.");
            if (auto edit = w->activeEditor()) {
                if (a.contains("line")) {
                    if (a["line"].toInt() > edit->blockCount()) throw tr("Line is outside the document.");
                    edit->gotoLine(a["line"].toInt());
                }
                return position(edit);
            }
            return Obj { { "path", path }, { "textEditor", false } };
        });
    server.add("editor_read", "Read the active in-memory text including unsaved changes and selection offsets.",
        { { "line", number("First line, one based.", 1) }, { "count", number("Lines, default 200.", 1, 2000) } },
        { }, true, [this](const Obj &a) {
            auto edit = editor();
            auto out = position(edit);
            const int start = a["line"].toInt(1);
            auto block = edit->document()->findBlockByNumber(start - 1);
            if (!block.isValid()) throw tr("Line is outside the document.");
            QStringList lines;
            int size = 0;
            while (block.isValid() && lines.size() < a["count"].toInt(200)) {
                if ((size += block.length()) > 300000) throw tr("Choose a smaller text range.");
                lines << block.text();
                block = block.next();
            }
            out["firstLine"] = start;
            out["text"] = lines.join('\n');
            return out;
        });
    server.add("editor_select", "Set the active editor cursor or selection using zero-based UTF-16 offsets.",
        { { "path", str("Exact active path.") }, { "start", number("Anchor offset.", 0, 100000000) },
            { "end", number("Cursor offset. Defaults to start.", 0, 100000000) } },
        { "path", "start" }, false, [this](const Obj &a) {
            auto edit = editor();
            const int start = a["start"].toInt(), end = a["end"].toInt(start);
            if (a["path"] != edit->filePath() || qMax(start, end) >= edit->document()->characterCount()
                || edit->document()->characterAt(start).isLowSurrogate()
                || edit->document()->characterAt(end).isLowSurrogate())
                throw tr("Invalid selection or active file changed.");
            auto cursor = edit->textCursor();
            cursor.setPosition(start);
            cursor.setPosition(end, QTextCursor::KeepAnchor);
            edit->setTextCursor(cursor);
            edit->ensureCursorVisible();
            edit->setFocus();
            return position(edit);
        });
    server.add("editor_replace",
        "Replace a zero-based UTF-16 range in the active buffer as one undoable edit. Use editor_read first. Does "
        "not save.",
        { { "path", str("Exact path from editor_read.") }, { "revision", str("Revision from editor_read.") },
            { "start", number("Start offset.", 0, 100000000) },
            { "end", number("Exclusive end offset.", 0, 100000000) }, { "text", str("Replacement.", true) } },
        { "path", "revision", "start", "end", "text" }, false, [this](const Obj &a) {
            auto edit = editor();
            if (edit->isReadOnly() || a["path"] != edit->filePath() || revision(edit) != a["revision"].toString())
                throw tr("Read-only or stale document. Read the active editor again.");
            const int start = a["start"].toInt(), end = a["end"].toInt();
            const auto valid = [edit](int i) {
                return i < edit->document()->characterCount() && !edit->document()->characterAt(i).isLowSurrogate();
            };
            if (!valid(start) || !valid(end) || end < start) throw tr("Invalid text range.");
            QTextCursor cursor(edit->document());
            cursor.setPosition(start);
            cursor.setPosition(end, QTextCursor::KeepAnchor);
            cursor.beginEditBlock();
            cursor.insertText(a["text"].toString());
            cursor.endEditBlock();
            edit->setTextCursor(cursor);
            return position(edit);
        });
    server.add("editor_save", "Save an active text buffer only if its revision and disk contents still match.",
        { { "path", str("Exact active path.") }, { "revision", str("Current text revision.") } },
        { "path", "revision" }, false, [this](const Obj &a) {
            auto edit = editor()->source();
            const auto path = edit->filePath();
            if (w->m_Task || edit->isReadOnly() || a["path"] != path || a["revision"].toString() != revision(edit))
                throw tr("Task in progress, read-only or stale document.");
            QFile file(path);
            QCryptographicHash hash(QCryptographicHash::Sha256);
            if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file) || file.error() != QFile::NoError
                || hash.result() != w->m_DiskState.value(path))
                throw tr("File changed on disk. Review it in the editor.");
            file.close();
            if (!w->saveTab(w->m_TabEditors->indexOf(edit))) throw tr("Save failed.");
            return position(edit);
        });
    server.add("tab_select", "Activate or close an open tab. Close refuses unsaved changes.",
        { { "id", str("Exact tab id from workspace_state.") }, { "close", flag("Close instead of activating.") } },
        { "id" }, false, [this](const Obj &a) {
            for (int i = 0; i < w->m_TabEditors->count(); ++i) {
                if (w->tabId(i) != a["id"].toString()) continue;
                if (a["close"].toBool()) {
                    if (MainWindow::tabModified(w->m_TabEditors->widget(i))) throw tr("Unsaved edits.");
                    w->removeTab(i);
                } else {
                    w->m_TabEditors->setCurrentIndex(i);
                    w->m_TabEditors->widget(i)->setFocus();
                }
                return Obj { { "active", w->tabId(w->m_TabEditors->currentIndex()) } };
            }
            throw tr("Tab not found.");
        });
    server.add("command_list",
        "Discover menu, editor, navigation, panel, settings and build commands with live availability.",
        paged({ { "query", str("Command or menu fragment.") } }), { }, true, [this](const Obj &a) {
            Page page(a);
            for (auto it = w->m_Commands.cbegin(); it != w->m_Commands.cend(); ++it) {
                auto action = it.value();
                if (!it.key().contains(a["query"].toString(), Qt::CaseInsensitive)) continue;
                if (!page.add(Obj { { "id", it.key() }, { "enabled", action->isEnabled() && action->isVisible() },
                        { "checked", action->isChecked() }, { "shortcut", action->shortcut().toString() } }))
                    break;
            }
            return page.result();
        });
    server.add("command_run",
        "Queue an enabled native action by command_list ID. Dialogs and confirmations require the desktop user. "
        "Returns queued, not completion.",
        { { "id", choice(w->m_Commands.keys()) } }, { "id" }, false, [this](const Obj &a) {
            QPointer<QAction> action = w->m_Commands.value(a["id"].toString());
            if (!action || !action->isEnabled() || !action->isVisible() || QApplication::activeModalWidget())
                throw tr("Command unavailable or dialog already active.");
            QTimer::singleShot(0, this, [this, action, epoch = generation] {
                if (epoch == generation && action && action->isEnabled() && action->isVisible()
                    && !QApplication::activeModalWidget())
                    action->trigger();
            });
            return Obj { { "queued", true } };
        });
    server.add("task_status",
        "Get current IDE progress or poll an MCP job for its final result. The last 12 jobs are retained until "
        "stop.",
        { { "jobId", str("Job ID from a background tool.") } }, { }, true, [this](const Obj &a) {
            const auto id = a["jobId"].toString(current);
            if (!id.isEmpty() && !jobs.contains(id)) throw tr("Unknown or expired job ID.");
            if (!id.isEmpty() && id != current) return jobs.value(id);
            if (!w->m_Task) return Obj { { "status", "idle" } };
            return Obj { { "status", "running" }, { "title", w->m_TaskTitle }, { "stage", w->m_TaskStage },
                { "elapsedMs", w->m_TaskClock.elapsed() }, { "jobId", id } };
        });
    server.add("task_cancel", "Request cancellation of the identified MCP job. Poll task_status for completion.",
        { { "jobId", str("Running job ID.") } }, { "jobId" }, false, [this](const Obj &a) {
            if (!w->m_Task || current.isEmpty() || a["jobId"] != current) throw tr("No matching running job.");
            w->m_Stop->click();
            return Obj { { "requested", true } };
        });
    server.add("console_read", "Read recent IDE tool output.",
        { { "lines", number("Last N lines, default 50.", 1, 300) } }, { }, true, [this](const Obj &a) {
            QStringList lines;
            auto b = w->m_EditConsole->document()->lastBlock();
            while (b.isValid() && lines.size() < a["lines"].toInt(50)) {
                lines.prepend(b.text().left(2000));
                b = b.previous();
            }
            return Obj { { "lines", Array::fromStringList(lines) } };
        });
}

void StudioMcp::sourceTools()
{
    server.add("tools_status", "Check availability of configured tool paths without returning credentials.", { },
        { }, true, [](const Obj &) {
            return Obj { { "java", !ProcessUtils::javaExe().isEmpty() },
                { "apktool", !ProcessUtils::apktoolJar().isEmpty() },
                { "signer", !ProcessUtils::uberApkSignerJar().isEmpty() },
                { "adb", !ProcessUtils::adbExe().isEmpty() }, { "jadx", !ProcessUtils::jadxExe().isEmpty() } };
        });
    server.add("manifest_launchers", "Read launcher activities and their target classes from the active project.",
        { }, { }, true, [this](const Obj &) {
            const auto text = w->manifestText(project());
            if (text.isEmpty()) throw tr("Cannot read AndroidManifest.xml.");
            Array items;
            for (const auto &entry : Manifest::launchers(text))
                items.append(Obj { { "name", entry.name }, { "target", entry.target }, { "line", entry.line } });
            return Obj { { "items", items } };
        });
    server.add("project_resources", "Browse the indexed Android resource table, qualifiers and source locations.",
        paged({ { "query", str("Resource name, ID or value fragment.") } }), { }, true, [this](const Obj &a) {
            const auto catalog = w->m_Index.resources.value(project());
            if (w->m_FileIndexJob.isRunning()) throw tr("File index is updating. Retry shortly.");
            const auto query = a["query"].toString();
            Page page(a);
            auto keys = catalog.entries.keys();
            keys.sort();
            for (const auto &key : keys) {
                const auto id = catalog.numbers.value(key);
                for (const auto &item : catalog.entries.value(key)) {
                    if (!key.contains(query, Qt::CaseInsensitive) && !id.contains(query, Qt::CaseInsensitive)
                        && !item.value.contains(query, Qt::CaseInsensitive))
                        continue;
                    if (!page.add(Obj { { "key", key }, { "id", id }, { "value", item.value },
                            { "config", item.config }, { "path", item.path }, { "line", item.line } }))
                        break;
                }
                if (page.more) break;
            }
            return page.result();
        });
    server.add("resource_uses", "Find references to a decoded resource including unsaved edits. Poll task_status.",
        paged({ { "key", str("Resource key from project_resources, e.g. @string/app_name.") } }), { "key" }, true,
        [this](const Obj &a) {
            const auto root = project(), key = a["key"].toString();
            const auto catalog = w->m_Index.resources.value(root);
            if (!catalog.entries.contains(key) || w->m_FileIndexJob.isRunning())
                throw tr("Resource unavailable or index updating.");
            auto buffers = w->smaliBuffers();
            for (int i = 0; i < w->m_TabEditors->count(); ++i) {
                auto edit = qobject_cast<SourceCodeEdit *>(w->m_TabEditors->widget(i));
                if (edit && edit->document()->isModified()) buffers[edit->filePath()] = edit->toPlainText();
            }
            return submit(
                tr("Find resource uses"), root, [=, files = w->m_Index.files](const ToolTask::Progress &) {
                    const auto hits = Insight::uses(catalog, key, files, buffers);
                    Page page(a);
                    for (const auto &hit : hits.rows)
                        if (!page.add(location(hit))) break;
                    auto result = page.result();
                    result["incomplete"] = hits.incomplete;
                    return result;
                });
        });
    server.add(
        "editor_outline", "Return symbols in the active document.", paged(), { }, true, [this](const Obj &a) {
            Page page(a);
            const auto &outline = editor()->source()->outline();
            for (auto it = outline.cbegin(); it != outline.cend(); ++it)
                if (!page.add(Obj { { "line", it.key() + 1 }, { "symbol", it.value() } })) break;
            return page.result();
        });
    server.add("problems_list",
        "Read cached project diagnostics including unsaved edits. Retry while checking is true.",
        paged({ { "query", str("File or message fragment.") } }), { }, true, [this](const Obj &a) {
            Page page(a);
            const auto filter = a["query"].toString();
            auto paths = w->m_ProblemCache.keys();
            paths.sort();
            for (const auto &path : paths) {
                if (page.more) break;
                const auto &diagnostics = w->m_ProblemCache.constFind(path)->diagnostics;
                for (const auto &issue : diagnostics) {
                    if (!issue.message.contains(filter, Qt::CaseInsensitive)
                        && !path.contains(filter, Qt::CaseInsensitive))
                        continue;
                    auto row = location(issue.location);
                    row["message"] = issue.message;
                    if (!page.add(row)) break;
                }
            }
            auto result = page.result();
            result["checking"]
                = w->m_ProblemDelay.isActive() || w->m_ProblemJob.isRunning() || w->m_FileIndexJob.isRunning();
            return result;
        });
    server.add("project_search", "Start a literal project search including open buffers. Poll task_status.",
        paged({ { "query", str("Literal text on a single line.") }, { "caseSensitive", flag("Match case.") } }),
        { "query" }, true, [this](const Obj &a) {
            const auto root = project();
            if (w->m_FileIndexJob.isRunning()) throw tr("File index is updating. Retry shortly.");
            const auto paths = w->m_Index.files;
            QHash<QString, QString> buffers;
            for (int i = 0; i < w->m_TabEditors->count(); ++i) {
                auto e = qobject_cast<SourceCodeEdit *>(w->m_TabEditors->widget(i));
                if (e && e->document()->isModified()) buffers.insert(e->filePath(), e->toPlainText());
            }
            return submit(tr("Search project"), root, [=](const ToolTask::Progress &) {
                Page page(a);
                const auto needle = a["query"].toString();
                const auto cs = a["caseSensitive"].toBool() ? Qt::CaseSensitive : Qt::CaseInsensitive;
                for (const auto &path : paths) {
                    if (page.more || QThread::currentThread()->isInterruptionRequested()) break;
                    if (!path.startsWith(root + '/') || !SourceCodeEdit::isTextFile(path)) continue;
                    QString text = buffers.value(path);
                    if (!buffers.contains(path)) {
                        QFile file(path);
                        if (!file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024 * 1024) continue;
                        const auto bytes = file.readAll();
                        if (!bytes.isValidUtf8() || bytes.contains('\0')) continue;
                        text = QString::fromUtf8(bytes);
                    }
                    int line = 0;
                    for (const auto row : QStringView(text).tokenize(u'\n')) {
                        ++line;
                        const int pos = row.indexOf(needle, 0, cs);
                        if (pos >= 0
                            && !page.add(Obj { { "path", path }, { "line", line }, { "column", pos + 1 },
                                { "text", row.left(1000).toString() } }))
                            break;
                    }
                }
                return page.result();
            });
        });
    server.add("smali_lookup", "Start a symbol, definition, reference, hierarchy or call lookup. Poll task_status.",
        paged({ { "mode",
                    choice({ "symbols", "definition", "references", "parents", "children", "implementations",
                        "callers", "callees" }) },
            { "symbol", str("Smali descriptor, or name fragment for symbols.") } }),
        { "mode" }, true, [this](const Obj &a) {
            const auto root = project();
            const auto buffers = w->smaliBuffers();
            const auto mode = a["mode"].toString(), symbol = a["symbol"].toString();
            if (symbol.isEmpty() && mode != "symbols") throw tr("Specify a Smali descriptor.");
            return submit(tr("Find Smali symbols"), root, [=](const ToolTask::Progress &) {
                Page page(a);
                const auto data = Smali::overview(root, buffers).result();
                if (mode == "symbols") {
                    auto keys = data.definitions.keys();
                    keys.sort();
                    for (const auto &key : keys) {
                        if (!key.contains(symbol, Qt::CaseInsensitive)) continue;
                        auto row = location(data.definitions.value(key));
                        row["symbol"] = key;
                        row["references"] = data.counts.value(key);
                        if (!page.add(row)) break;
                    }
                } else if (mode == "definition" || mode == "references") {
                    const auto matches = Smali::search(root, buffers, symbol,
                        mode == "definition" ? Smali::Lookup::Definition : Smali::Lookup::References, data)
                                             .result();
                    for (const auto &hit : matches)
                        if (!page.add(location(hit))) break;
                } else if (mode == "callers" || mode == "callees") {
                    const auto graph = Smali::callGraph(root, buffers, data).result();
                    for (const auto &edge : graph.edges(symbol, mode == "callers")) {
                        auto row = location(graph.sites.at(edge.site).site);
                        row["method"] = edge.method;
                        row["possible"] = edge.possible;
                        if (!page.add(row)) break;
                    }
                } else {
                    const QStringList names = mode == "implementations" ? data.implementations(symbol)
                        : mode == "parents"                             ? data.parents.values(symbol)
                                                                        : data.children.values(symbol);
                    for (const auto &name : names)
                        if (!page.add(name)) break;
                }
                return page.result();
            });
        });
}
