#include <QApplication>
#include <QFileInfo>
#include <QTextStream>
#include <QDateTime>
#include "splashwindow.h"
#include "studio.h"

void myMessageOutput(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    QTextStream cout(stdout, QIODevice::WriteOnly);
    QString timestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss.zzz");
    QString typeStr;
    switch (type) {
    case QtDebugMsg:
        typeStr = "DEBUG";
        break;
    case QtInfoMsg:
        typeStr = "INFO";
        break;
    case QtWarningMsg:
        typeStr = "WARNING";
        break;
    case QtCriticalMsg:
        typeStr = "CRITICAL";
        break;
    case QtFatalMsg:
        typeStr = "FATAL";
        break;
    }
    cout << QString("[%1] [%2] %3").arg(timestamp, typeStr, msg) << Qt::endl;
    cout.flush();
}

int main(int argc, char *argv[])
{
    qInstallMessageHandler(myMessageOutput);
    
    QApplication::setApplicationName("APK Studio");
    QApplication::setOrganizationDomain("vaibhavpandey.com");
    QApplication::setOrganizationName("Vaibhav Pandey");
    QApplication app(argc, argv);
    app.setWindowIcon(QIcon(":/images/icon.png"));
    Studio::initialize();
    QString apkFilePath;
    if (argc > 1) {
        const QFileInfo info(app.arguments().at(1));
        if (info.isFile() && info.suffix().compare("apk", Qt::CaseInsensitive) == 0) {
            apkFilePath = info.absoluteFilePath();
        }
    }
    SplashWindow window(apkFilePath);
    window.show();
    return app.exec();
}
