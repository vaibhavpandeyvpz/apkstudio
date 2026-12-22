#include "fileassociations.h"
#include "mainwindow.h"
#include "studio.h"
#include <QApplication>
#include <QCheckBox>
#include <QDesktopServices>
#include <QDialog>
#include <QFileOpenEvent>
#include <QFutureWatcher>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QtConcurrent/QtConcurrentRun>
#include <QDir>
#include <QProcess>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shlobj.h>
#endif

namespace FileAssociations
{

const QList<Type> &types()
{
    static const QList<Type> list { { "apk", QObject::tr("Android package"),
                                        "application/vnd.android.package-archive" },
        { "apks", QObject::tr("APK set"), "application/x-android-apks" },
        { "apkm", QObject::tr("APKM archive"), "application/x-android-apkm" },
        { "xapk", QObject::tr("XAPK archive"), "application/x-android-xapk" },
        { "aab", QObject::tr("Android App Bundle"), "application/x-android-aab" },
        { "dex", QObject::tr("Dalvik bytecode"), "application/x-android-dex" },
        { "smali", QObject::tr("Smali source"), "text/x-smali" } };
    return list;
}

bool isPackage(const QString &path)
{
    const auto suffix = QFileInfo(path).suffix().toLower();
    for (const auto &type : types())
        if (type.suffix == suffix) return suffix != "smali";
    return false;
}

#ifdef Q_OS_WIN
// Register choices under HKCU. Only Windows can change the user's default.
bool registerWindows(QSettings &software, const QString &executable)
{
    const auto path = QDir::toNativeSeparators(executable);
    const QString capabilities = "APKStudio/Capabilities/";
    software.setValue(capabilities + "ApplicationName", "APK Studio");
    software.setValue(
        capabilities + "ApplicationDescription", QObject::tr("Inspect Android packages and edit Smali files."));
    software.setValue(capabilities + "ApplicationIcon", '"' + path + "\",0");
    for (const auto &type : types()) {
        const auto id = "APKStudio." + type.suffix;
        const auto prefix = "Classes/" + id + '/';
        software.setValue(prefix + "Default", type.label);
        software.setValue(prefix + "DefaultIcon/Default", '"' + path + "\",0");
        software.setValue(prefix + "shell/open/command/Default", '"' + path + "\" \"%1\"");
        software.setValue("Classes/." + type.suffix + "/OpenWithProgids/" + id, QString());
        software.setValue(capabilities + "FileAssociations/." + type.suffix, id);
    }
    software.setValue("RegisteredApplications/APK Studio", "Software\\APKStudio\\Capabilities");
    software.sync();
    return software.status() == QSettings::NoError;
}
#elif defined(Q_OS_LINUX)
static bool save(const QString &file, const QByteArray &data)
{
    QSaveFile output(file);
    return QDir().mkpath(QFileInfo(file).absolutePath()) && output.open(QIODevice::WriteOnly)
        && output.write(data) == data.size() && output.commit();
}

QString installDesktopFiles(const QString &data, const QString &executable)
{
    if (data.isEmpty() || !QDir::isAbsolutePath(executable) || executable.contains('\n')
        || executable.contains('\r'))
        return QObject::tr("Cannot determine the application or user data path.");
    QFile icon(":/images/icon.png");
    if (!icon.open(QIODevice::ReadOnly) || !save(data + "/icons/apkstudio.png", icon.readAll()))
        return QObject::tr("Could not install the application icon.");
    QString xml = "<mime-info xmlns=\"http://www.freedesktop.org/standards/shared-mime-info\">\n";
    QStringList mime;
    for (const auto &type : types()) {
        mime << type.mime;
        const auto parent = type.suffix == "smali" ? "text/plain"
            : type.suffix == "dex"                 ? "application/octet-stream"
                                                   : "application/zip";
        xml += QString("<mime-type type=\"%1\"><comment>%2</comment><sub-class-of type=\"%3\"/>"
                       "<glob pattern=\"*.%4\"/></mime-type>\n")
                   .arg(type.mime, type.label.toHtmlEscaped(), parent, type.suffix);
    }
    xml += "</mime-info>\n";
    if (!save(data + "/mime/packages/apkstudio.xml", xml.toUtf8()))
        return QObject::tr("Could not write the Android file type definitions.");

    // Exec is unescaped once as a desktop string, then parsed as a quoted argument.
    auto command = executable;
    command.replace("\\", "\\\\").replace("\"", "\\\"").replace("$", "\\$").replace("\x60", "\\\x60");
    command.replace("\\", "\\\\").replace("%", "%%");
    const auto desktop = QString("[Desktop Entry]\nType=Application\nName=APK Studio\n"
                                 "Icon=apkstudio\nTerminal=false\nCategories=Development;Utility;\n"
                                 "MimeType=%1;\nExec=\"%2\" %F\n")
                             .arg(mime.join(';'), command);
    if (!save(data + "/applications/apkstudio.desktop", desktop.toUtf8()))
        return QObject::tr("Could not install the desktop launcher.");
    return { };
}

static QString linuxDefaults(const QStringList &selected)
{
    const auto data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const auto image = qEnvironmentVariable("APPIMAGE");
    auto error = installDesktopFiles(data, image.isEmpty() ? QCoreApplication::applicationFilePath() : image);
    if (!error.isEmpty()) return error;
    const auto run = [](const QString &program, const QStringList &args, QString *result = nullptr) {
        QProcess process;
        process.start(program, args);
        if (!process.waitForFinished(15000) || process.exitStatus() != QProcess::NormalExit
            || process.exitCode() != 0)
            return QObject::tr("Could not run %1. Check the desktop utilities and try again.").arg(program);
        if (result) *result = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
        return QString();
    };
    error = run("update-mime-database", { data + "/mime" });
    if (error.isEmpty()) error = run("update-desktop-database", { data + "/applications" });
    if (!error.isEmpty() || selected.isEmpty()) return error;
    QStringList args { "default", "apkstudio.desktop" };
    for (const auto &type : types())
        if (selected.contains(type.suffix)) args << type.mime;
    error = run("xdg-mime", args);
    if (!error.isEmpty()) return error;
    for (const auto &name : args.mid(2)) {
        QString current;
        error = run("xdg-mime", { "query", "default", name }, &current);
        if (!error.isEmpty()) return error;
        if (current != "apkstudio.desktop")
            return QObject::tr("Your desktop did not confirm all defaults. Choose APK Studio in the file manager’s "
                               "Open With menu.");
    }
    return { };
}
#endif

static QWidget *buildPage(QDialog *prompt)
{
    auto page = new QWidget;
    page->setObjectName("FileAssociations");
    auto layout = new QVBoxLayout(page);
    layout->setSpacing(10);
    layout->addWidget(Studio::heading(QObject::tr("Open files with APK Studio")));
    auto message = [layout](const QString &text) {
        auto label = new QLabel(text);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        layout->addWidget(label);
        return label;
    };
#ifdef Q_OS_WIN
    message(QObject::tr(
        "Add APK Studio to the “Open with” menu. Choose your default app for each file type in Windows Settings."));
    const auto action = QObject::tr("Choose defaults in Windows…");
#else
#ifdef Q_OS_LINUX
    message(QObject::tr("Install the APK Studio launcher for your account. Select the file types you want APK "
                        "Studio to open by default."));
    const auto action = QObject::tr("Install launcher");
#else
    message(
        QObject::tr("Choose which files open in APK Studio by default. macOS may ask you to confirm each change."));
    const auto action = QObject::tr("Set defaults…");
#endif
#endif
    auto rows = new QGridLayout;
    rows->setVerticalSpacing(6);
    rows->setHorizontalSpacing(12);
    rows->setColumnStretch(1, 1);
    layout->addLayout(rows);
    QList<QCheckBox *> boxes;
    int row = 0;
    for (const auto &type : types()) {
#ifdef Q_OS_WIN
        auto icon = new QLabel;
        icon->setPixmap(Studio::fileIcon(QFileInfo("file." + type.suffix)).pixmap(18));
        rows->addWidget(icon, row, 0);
        rows->addWidget(new QLabel(type.label), row, 1);
#else
        auto box = new QCheckBox(type.label);
        box->setAccessibleName(type.label + " (." + type.suffix + ")");
        box->setProperty("suffix", type.suffix);
        boxes << box;
        rows->addWidget(box, row, 0, 1, 2);
#endif
        rows->addWidget(new QLabel("." + type.suffix), row++, 2, Qt::AlignRight);
    }
    auto feedback = message(prompt
            ? QObject::tr("Optional. You can return to Settings → File associations at any time.")
            : QObject::tr(
                  "Changes apply immediately to your account. Use your system settings to switch to another app."));
    feedback->setAccessibleName(QObject::tr("File association status"));
    auto buttons = new QHBoxLayout;
    layout->addLayout(buttons);
    if (prompt) buttons->addStretch();
    auto apply = new QPushButton(Studio::icon("file_open"), action);
    apply->setObjectName("ChooseDefaults");
    apply->setAutoDefault(false);
    buttons->addWidget(apply);
    QPushButton *skip = nullptr;
    if (prompt) {
        skip = new QPushButton(QObject::tr("Not now"));
        skip->setObjectName("SkipAssociations");
        skip->setDefault(true);
        buttons->addWidget(skip);
        QObject::connect(skip, &QPushButton::clicked, prompt, &QDialog::reject);
    } else {
        buttons->addStretch();
        layout->addStretch();
    }
    const auto update = [=] {
        bool any = false;
        for (auto box : boxes)
            any |= box->isChecked();
#ifdef Q_OS_MACOS
        apply->setEnabled(any);
#elif defined(Q_OS_LINUX)
        apply->setText(any ? QObject::tr("Install and set defaults") : action);
#endif
    };
    for (auto box : boxes)
        QObject::connect(box, &QCheckBox::toggled, page, update);
    update();
    QObject::connect(apply, &QPushButton::clicked, page, [=] {
        QSettings().setValue("file_associations_offered", true);
        QStringList suffixes;
        for (auto box : boxes)
            if (box->isChecked()) suffixes << box->property("suffix").toString();
        auto done = [=, guard = QPointer<QWidget>(page)](const QString &error) {
            if (!guard) return;
            apply->setEnabled(true);
            for (auto box : boxes)
                box->setEnabled(true);
            if (!error.isEmpty()) {
                feedback->setText(error);
                return;
            }
#ifdef Q_OS_WIN
            feedback->setText(QObject::tr(
                "Registered for Open with. In Default Apps, search for APK Studio or a file extension."));
#else
            feedback->setText(suffixes.isEmpty() ? QObject::tr("Launcher installed.") : QObject::tr("Selected file associations updated."));
#endif
            if (prompt) prompt->accept();
        };
        apply->setEnabled(false);
        if (skip) skip->setText(QObject::tr("Close"));
        for (auto box : boxes)
            box->setEnabled(false);
        feedback->setText(QObject::tr("Updating file associations…"));
#ifdef Q_OS_WIN
        QSettings software("HKEY_CURRENT_USER\\Software", QSettings::NativeFormat);
        if (!registerWindows(software, QCoreApplication::applicationFilePath()))
            return done(QObject::tr("Windows could not register APK Studio for this account."));
        SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
        if (!QDesktopServices::openUrl(QUrl("ms-settings:defaultapps?registeredAppUser=APK%20Studio")))
            return done(QObject::tr(
                "Registered for Open with. Open Windows Settings → Apps → Default apps to choose your defaults."));
        done({ });
#elif defined(Q_OS_LINUX)
        auto watcher = new QFutureWatcher<QString>(page);
        QObject::connect(watcher, &QFutureWatcherBase::finished, page, [=] {
            watcher->deleteLater();
            done(watcher->result());
        });
        watcher->setFuture(QtConcurrent::run([suffixes] { return linuxDefaults(suffixes); }));
#elif defined(Q_OS_MACOS)
        setMacDefaults(suffixes, done);
#endif
    });
    return page;
}

QWidget *page()
{
    return buildPage(nullptr);
}

void offer(QWidget *parent)
{
    QSettings settings;
    if (settings.value("file_associations_offered").toBool()) return;
    settings.setValue("file_associations_offered", true);
    settings.sync();
    QDialog dialog(parent);
    dialog.setWindowTitle(QObject::tr("File associations"));
    dialog.setObjectName("FileAssociationOffer");
    auto layout = Studio::dialogLayout(&dialog);
    auto page = buildPage(&dialog);
    page->layout()->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(page);
    dialog.resize(480, dialog.sizeHint().height());
    dialog.exec();
}
}

FileOpenHandler::FileOpenHandler(const QStringList &arguments)
{
    for (const auto &file : arguments)
        enqueue(file);
    qApp->installEventFilter(this);
}

bool FileOpenHandler::enqueue(const QString &file)
{
    const QFileInfo info(file);
    if (info.suffix().compare("smali", Qt::CaseInsensitive) != 0 && !FileAssociations::isPackage(file))
        return false;
    if (!info.isFile()) return false;
    const auto path = info.absoluteFilePath();
    if (!pending.contains(path)) pending.append(path);
    if (window) dispatch();
    return true;
}

bool FileOpenHandler::eventFilter(QObject *object, QEvent *event)
{
    if (object == qApp && event->type() == QEvent::FileOpen)
        return enqueue(static_cast<QFileOpenEvent *>(event)->file());
    return false;
}

void FileOpenHandler::attach(MainWindow *main)
{
    window = main;
    dispatch();
}

void FileOpenHandler::dispatch()
{
    if (scheduled || !window || (pending.isEmpty() && !firstLaunch)) return;
    scheduled = true;
    QTimer::singleShot(100, this, [this] {
        if (!window || !window->isVisible()) {
            scheduled = false;
            return;
        }
        // A file picker or an active build must not swallow later open events.
        if (!QApplication::activeModalWidget() && !window->m_Task) {
            if (!pending.isEmpty()) {
                const auto path = pending.takeFirst();
                if (window->isMinimized()) window->showNormal();
                window->raise();
                window->activateWindow();
                if (FileAssociations::isPackage(path))
                    window->openApkFile(path);
                else
                    window->openFile(path);
            } else if (firstLaunch) {
                firstLaunch = false;
                FileAssociations::offer(window);
            }
        }
        scheduled = false;
        dispatch();
    });
}
