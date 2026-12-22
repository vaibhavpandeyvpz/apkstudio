#pragma once

#include "mcpserver.h"
#include "tooltask.h"
#include <QPointer>

class MainWindow;
class QDialog;
class SourceCodeEdit;

// The desktop owns the listener and all calls into the live workspace.
// Workers receive value snapshots only and report back through the IDE task runner.
class StudioMcp final : public QObject
{
public:
    explicit StudioMcp(MainWindow *window);
    void show();
    void stop();

private:
    using Work = std::function<QJsonObject(const ToolTask::Progress &)>;
    QJsonObject submit(const QString &title, const QString &root, Work work, bool writes = false);
    QString project() const;
    SourceCodeEdit *editor() const;
    void workspaceTools();
    void packageTools();
    void deviceTools();
    void sourceTools();
    MainWindow *w;
    McpServer server;
    QPointer<QDialog> panel;
    QString current;
    QMap<QString, QJsonObject> jobs;
    QStringList order;
    QStringList activity;
    int generation = 0;
};
