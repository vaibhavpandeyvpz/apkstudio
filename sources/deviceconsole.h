#pragma once
#include <QWidget>
#include <functional>

class DeviceConsole final : public QWidget {
    class Session;
    Session *session;
public:
    DeviceConsole();
    void projectChanged();
    void follow(const QString &serial, const QString &package);
    static void details(QWidget *owner, const QString &serial, bool capture);
    static void record(QWidget *owner, const QString &serial);
    std::function<void(QString,QString,int)> navigate;
    std::function<QString()> projectFolder;
};
