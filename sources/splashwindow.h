#ifndef SPLASHWINDOW_H
#define SPLASHWINDOW_H

#include <QLabel>
#include <QMainWindow>
#include <QMap>

class MainWindow;

class SplashWindow : public QMainWindow
{
    Q_OBJECT
public:
    SplashWindow();
    ~SplashWindow();
signals:
    void ready(MainWindow *window);
private:
    QMap<QString, QString> m_Versions;
    QWidget *buildCentralWidget();
private slots:
    void handleVersionResolved(const QString &binary, const QString &version);
    void handleVersionResolveFinished();
};

#endif // SPLASHWINDOW_H
