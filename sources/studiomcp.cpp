#include "studiomcp.h"
#include "mainwindow.h"
#include "mcpschema.h"
#include "studio.h"
#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDialog>
#include <QHeaderView>
#include <QJsonDocument>
#include <QStyle>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStatusBar>
#include <QUuid>

using namespace Mcp;

StudioMcp::StudioMcp(MainWindow *window)
    : QObject(window)
    , w(window)
    , server(this)
{
    workspaceTools();
    sourceTools();
    packageTools();
    deviceTools();
    auto action = new QAction(Studio::icon("code"), "MCP", this);
    auto button = Studio::button(action, w->statusBar(), true);
    button->setObjectName("McpStatus");
    button->setCheckable(true);
    button->setAccessibleName(tr("Manage local MCP server"));
    w->statusBar()->addPermanentWidget(button);
    const auto update = [this, button] {
        button->setChecked(server.running());
        button->setText(server.running() ? tr("MCP on") : tr("MCP"));
        button->setToolTip(server.running() ? tr("MCP running at %1. Click to manage.").arg(server.endpoint())
                                            : tr("MCP server stopped. Click to configure."));
    };
    update();
    connect(action, &QAction::triggered, this, [this, update] {
        update();
        show();
    });
    connect(&server, &McpServer::stateChanged, this, [this, update] {
        ++generation;
        jobs.clear();
        current.clear();
        order.clear();
        activity.clear();
        update();
    });
    connect(&server, &McpServer::invoked, this, [this](const QString &name, bool success) {
        const auto message = QTime::currentTime().toString("HH:mm:ss") + "   " + name
            + (success ? QString() : tr("   ·   Failed"));
        activity.prepend(message);
        if (activity.size() > 50) activity.removeLast();
        if (name != "task_status") w->statusBar()->showMessage("MCP   ·   " + name, 1800);
    });
}

void StudioMcp::stop()
{
    server.stop();
}

void StudioMcp::show()
{
    if (panel) {
        panel->showNormal();
        panel->raise();
        panel->activateWindow();
        return;
    }
    auto dialog = new QDialog(w);
    panel = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("MCP server"));
    dialog->resize(740, 540);
    auto layout = Studio::dialogLayout(dialog);
    auto status = Studio::heading({ });
    auto port = new QSpinBox;
    port->setObjectName("McpPort");
    port->setRange(1024, 65535);
    port->setValue(QSettings().value("mcp_port", 8765).toInt());
    auto label = new QLabel(tr("Port"));
    label->setBuddy(port);
    auto toggle = new QPushButton;
    toggle->setObjectName("McpToggle");
    toggle->setAutoDefault(false);
    auto controls = new QHBoxLayout;
    controls->addWidget(status, 1);
    controls->addWidget(label);
    controls->addWidget(port);
    controls->addWidget(toggle);
    layout->addLayout(controls);
    auto warning = new QLabel(
        tr("Local only · No authentication. Any process on this computer can control the IDE, "
           "read and change files, use configured signing keys and manage devices while the server is on. "
           "Start it only on a trusted computer."));
    warning->setWordWrap(true);
    layout->addWidget(warning);
    auto address = new QLineEdit;
    address->setAccessibleName(tr("Streamable HTTP endpoint"));
    address->setReadOnly(true);
    auto copy = new QPushButton(Studio::icon("content_copy"), tr("Copy URL"));
    auto config = new QPushButton(tr("Copy configuration"));
    copy->setAutoDefault(false);
    config->setAutoDefault(false);
    auto row = new QHBoxLayout;
    row->addWidget(address, 1);
    row->addWidget(copy);
    row->addWidget(config);
    layout->addLayout(row);
    auto note = new QLabel;
    note->setWordWrap(true);
    note->setTextFormat(Qt::PlainText);
    note->setProperty("secondary", true);
    layout->addWidget(note);

    auto tabs = new QTabWidget;
    tabs->setObjectName("InspectorTabs");
    auto tools = new QTreeWidget;
    tools->setHeaderLabels({ tr("Tool"), tr("Description") });
    tools->setRootIsDecorated(false);
    tools->setTextElideMode(Qt::ElideRight);
    tools->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    for (const auto &value : server.catalog()) {
        const auto spec = value.toObject();
        const auto description = spec.value("description").toString();
        auto item = new QTreeWidgetItem(tools, { spec.value("name").toString(), description });
        item->setToolTip(1, description);
    }
    auto calls = new QListWidget;
    calls->addItems(activity);
    tabs->addTab(tools, tr("Tools (%1)").arg(tools->topLevelItemCount()));
    tabs->addTab(calls, tr("Recent calls"));
    layout->addWidget(tabs, 1);
    const auto update = [=] {
        const auto on = server.running();
        status->setText(on ? tr("Running on this computer") : tr("Server stopped"));
        toggle->setText(on ? tr("Stop server") : tr("Start server"));
        toggle->setIcon(Studio::icon(on ? "stop" : "play_arrow"));
        toggle->setProperty("primary", !on);
        toggle->style()->unpolish(toggle);
        toggle->style()->polish(toggle);
        port->setEnabled(!on);
        copy->setEnabled(on);
        config->setEnabled(on);
        address->setText(on ? server.endpoint() : QString("http://127.0.0.1:%1/mcp").arg(port->value()));
        note->setText(on ? tr("Streamable HTTP · Closing this panel keeps the server running.")
                         : tr("The server starts only when you turn it on. Closing APK Studio stops it."));
        calls->clear();
        calls->addItems(activity);
    };
    update();
    connect(&server, &McpServer::stateChanged, dialog, update);
    connect(&server, &McpServer::invoked, dialog, [this, calls] {
        calls->clear();
        calls->addItems(activity);
    });
    connect(port, &QSpinBox::valueChanged, dialog, update);
    connect(toggle, &QPushButton::clicked, dialog, [=] {
        if (server.running()) return stop();
        QString error;
        if (server.start(quint16(port->value()), error))
            QSettings().setValue("mcp_port", port->value());
        else
            note->setText(tr("Cannot start server. %1 Try another port.").arg(error));
    });
    connect(copy, &QPushButton::clicked, dialog, [=] {
        QApplication::clipboard()->setText(server.endpoint());
        note->setText(tr("Endpoint copied. Choose Streamable HTTP in your client."));
    });
    connect(config, &QPushButton::clicked, dialog, [=] {
        QApplication::clipboard()->setText(server.configuration());
        note->setText(tr("Client configuration copied."));
    });
    dialog->show();
}

Obj StudioMcp::submit(const QString &title, const QString &root, Work work, bool writes)
{
    if (w->m_Task) throw tr("A task is running. Check task_status before retrying.");
    if (writes) {
        for (int i = 0; i < w->m_TabEditors->count(); ++i) {
            if (MainWindow::tabModified(w->m_TabEditors->widget(i)) && w->tabId(i).startsWith(root + '/'))
                throw tr("Save or discard project edits before starting this task.");
        }
    }
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    current = id;
    order.append(id);
    if (order.size() > 12) jobs.remove(order.takeFirst());
    jobs[id] = { { "jobId", id }, { "status", "running" }, { "title", title } };
    auto result = std::make_shared<Obj>();
    w->startTask(
        "MCP · " + title, root,
        [work, result](const ToolTask::Progress &progress) {
            try {
                *result = work(progress);
                if (QJsonDocument(*result).toJson(QJsonDocument::Compact).size() > 1500000)
                    throw QString("Output too large. Request a smaller page.");
                return true;
            } catch (const QString &message) {
                *result = { { "error", message } };
            } catch (...) {
                *result = { { "error", "Unexpected task failure." } };
            }
            return false;
        },
        [this, id, title, result](ToolTask::Result state) {
            const auto status = state == ToolTask::Succeeded ? "succeeded"
                : state == ToolTask::Cancelled               ? "cancelled"
                                                             : "failed";
            if (jobs.contains(id)) {
                current.clear();
                jobs[id].insert("status", status);
                jobs[id].insert("result", *result);
            }
            if (state == ToolTask::Succeeded) {
                const auto path = result->value("output").toString();
                if (path.endsWith(".apk", Qt::CaseInsensitive)) w->m_OutputPath = path;
                if (result->value("refresh").toBool()) {
                    w->indexProjects();
                    w->scheduleProblems();
                }
            }
            return title + " · "
                + (result->contains("error") ? result->value("error").toString() : QString(status));
        });
    return jobs[id];
}
