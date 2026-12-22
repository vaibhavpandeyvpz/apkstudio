#pragma once

#include <functional>
#include <QObject>
#include <QPointer>
#include <QStringList>

class MainWindow;
class QSettings;
class QWidget;

namespace FileAssociations
{
struct Type {
    QString suffix, label, mime;
};

const QList<Type> &types();
bool isPackage(const QString &path);
QWidget *page();
void offer(QWidget *parent);

#ifdef Q_OS_WIN
bool registerWindows(QSettings &software, const QString &executable);
#elif defined(Q_OS_MACOS)
void setMacDefaults(QStringList suffixes, std::function<void(QString)> finished);
#elif defined(Q_OS_LINUX)
QString installDesktopFiles(const QString &data, const QString &executable);
#endif
}

// Finder sends file events both during launch and to an already running app.
class FileOpenHandler : public QObject
{
public:
    explicit FileOpenHandler(const QStringList &arguments);
    void attach(MainWindow *window);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    bool enqueue(const QString &file);
    void dispatch();
    QPointer<MainWindow> window;
    QStringList pending;
    bool scheduled = false;
    bool firstLaunch = true;
};
