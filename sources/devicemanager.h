#pragma once

#include "devicelistworker.h"
#include "tooltask.h"
#include <QProcess>
#include <QTimer>
#include <QWidget>

class DeviceExplorer;
class QLabel;
class QPushButton;
class QTreeWidget;

class DeviceManager : public QWidget
{
    Q_OBJECT
public:
    explicit DeviceManager(QWidget *parent = nullptr);
    ~DeviceManager() override;
    void setBusy(bool busy);
    void refresh();
    QAction *refreshAction() const { return m_Refresh; }
    QAction *settingsAction() const { return m_Settings; }

signals:
    void targetChanged();
    void logsRequested(const QString &serial);
    void applicationsRequested(const QString &serial);
    void installRequested(const QString &apk, const QString &serial);
    void taskFinished(const QString &serial, const QString &message, ToolTask::Result result);
    void taskRequested(const QString &title, const QString &serial, ToolTask::Job job);

private:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void stopMonitoring();
    void scanFastboot();
    void rebuildList();
    void updateActions();
    void loadDetails();
    DeviceInfo selected() const;
    bool stillAvailable(const DeviceInfo &device);
    void openShell();
    void install();
    friend class DeviceExplorer;
    void browseFiles();
    void push(const QString &destination = {});
    void pull(const QStringList &selection = {});
    void reboot(const QString &mode, const QString &label);

    QTreeWidget *m_List;
    QWidget *m_Empty;
    QLabel *m_EmptyTitle;
    QLabel *m_EmptyHint;
    QLabel *m_Details;
    QLabel *m_Hint;
    DeviceExplorer *m_Explorer = nullptr;
    QPushButton *m_Browse;
    QPushButton *m_Apps;
    QPushButton *m_Logs, *m_Capture, *m_Record, *m_Info;
    QPushButton *m_Install;
    QPushButton *m_Shell;
    QPushButton *m_Push;
    QPushButton *m_Pull;
    QPushButton *m_Reboot;
    QPushButton *m_Target;
    QAction *m_Refresh;
    QAction *m_Settings;
    QAction *m_Copy;
    QProcess m_Tracker;
    QProcess m_Fastboot;
    QProcess m_Properties;
    QTimer m_Scan;
    QTimer m_Retry;
    QTimer m_Timeout;
    QByteArray m_Buffer;
    QList<DeviceInfo> m_Devices;
    QList<DeviceInfo> m_Bootloaders;
    QString m_Adb;
    QString m_FastbootPath;
    QString m_Error;
    QString m_Selected;
    QString m_Version;
    bool m_Busy = false;
};
