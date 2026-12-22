#pragma once

#include "devicelistworker.h"
#include <QDialog>
#include <QSet>
#include <QQueue>

class DeviceManager;
class QLabel;
class QLineEdit;
class QProcess;
class QTreeWidget;
class QTreeWidgetItem;

namespace DeviceFs {
QString quote(QString value);
bool validName(const QString &name);
struct Entry {
    QString name, permissions, owner, group;
    qint64 size, modified;
};
QList<Entry> parse(const QByteArray &data);
}

class DeviceExplorer final : public QDialog
{
    Q_OBJECT
public:
    explicit DeviceExplorer(DeviceManager *manager);
    void sync();

private:
    void hideEvent(QHideEvent *event) override;
    void resetTree();
    void navigate(QString path, bool refresh = false);
    void readFolder(const QString &folder, QTreeWidgetItem *parent);
    void updateActions();
    void changeEntry(QAction *action);
    QStringList paths() const;
    QString destination() const;

    DeviceManager *m_Manager;
    DeviceInfo m_Device;
    QString m_Folder;
    QLineEdit *m_Path;
    QTreeWidget *m_Tree;
    QLabel *m_Status;
    QLabel *m_Outcome;
    QAction *m_Up, *m_Push, *m_Pull, *m_Copy, *m_New, *m_Rename, *m_Delete;
    QSet<QProcess *> m_Readers;
    QSet<QString> m_Expanded;
    QQueue<QTreeWidgetItem *> m_Pending;
    bool m_Ready = false;
};
