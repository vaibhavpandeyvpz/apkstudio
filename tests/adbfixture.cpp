// A separate process exercises the same command, streaming and exit-code paths as ADB.
#include <QCoreApplication>
#include <QFile>
#include <QTextStream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto args = app.arguments().mid(1);
    const auto command = args.join(' ');
    const auto mode = qEnvironmentVariable("TEST_DEVICE_MODE");
    QTextStream out(stdout);
    const QByteArray devices = "locked\tunauthorized\nidle\toffline\nrescue\trecovery\n"
                               "test-serial\tdevice model:Pixel_8 transport_id:4\n";
    if (command == "--version") {
        out << "Android Debug Bridge version 1.0.41\nVersion 36.0.0-1234\n";
        return 0;
    }
    if (command == "devices -l") {
        if (mode == "bad-list")
            out << "unrecognized response\n";
        else
            out << "List of devices attached\n" << devices;
        return 0;
    }
    if (command == "track-devices -l") {
        // Write binary data to keep the byte count independent of platform line endings.
        const auto snapshot = QByteArray::number(devices.size(), 16).rightJustified(4, '0') + devices;
        QFile stream;
        if (!stream.open(stdout, QIODevice::WriteOnly) || stream.write(snapshot) != snapshot.size()
            || !stream.flush())
            return 1;
        return app.exec();
    }
    if (args.mid(0, 2) != QStringList { "-s", "test-serial" }) return 2;
    const auto action = args.mid(2).join(' ');
    if (action.startsWith("shell -T cd '/sdcard' && find ")) {
        out << "drwxr-xr-x 0 1735254322 shell shell ./Music\n"
               "-rw-r--r-- 234 1735254322 shell shell ./notes.txt\n"
               "-rw-r--r-- 10 1735254322 shell shell ./nested/path\n";
        return 0;
    }
    if (action.startsWith("shell -T cd '/sdcard/Music' && find ")) {
        out << "-rw-r--r-- 5000 1735254322 shell shell ./sample track.ogg\n";
        return 0;
    }
    if (action.startsWith("shell -T cd ")) {
        QTextStream(stderr) << "Permission denied\n";
        return 1;
    }
    if (action == "ls /sdcard/Download/") {
        out << "000081a4 00000010 00000001 sample data.txt\n"
               "000041ed 00000000 00000001 Music\n"
               "000041ed 00000000 00000001 ..\n"
               "000081a4 00000010 00000001 unexpected/path\n"
               "0000a1ff 00000000 00000001 link\n"
               "bad record\n";
        return 0;
    }
    if (action == "shell getprop ro.build.version.sdk")
        out << "34";
    else if (action == "shell getprop ro.build.version.release")
        out << "14";
    else if (action == "shell getprop")
        out << "[ro.build.version.sdk]: [34]\n";
    else if (action == "shell am get-current-user")
        out << (mode == "invalid-user" ? "unknown" : "10");
    else if (action.startsWith("shell pm list packages -f ")) {
        if (mode == "bad-apps")
            out << "Permission denied";
        else if (mode == "legacy" && args.last() == "--show-versioncode")
            out << "Unknown option";
        else if (action.startsWith("shell pm list packages -f -3 --user 10"))
            out << "package:/data/app/base.apk=org.example.app" << (mode == "legacy" ? "" : " versionCode:42");
        else if (action.startsWith("shell pm list packages -f -s --user 10"))
            out << "package:/system/base.apk=org.example.system versionCode:5";
        else
            return 3;
    } else if (action == "shell pm list packages -d --user 10")
        out << "package:org.example.system";
    else if (action.startsWith("shell dumpsys package packages"))
        out << "  Package [org.example.app]\n    versionName=1.2\n    User 10:\n      "
               "firstInstallTime=2026-01-01\n";
    else if (action == "shell pm path --user 10 org.example.app") {
        out << "package:/data/app/base.apk\n";
        if (mode == "duplicate")
            out << "package:/other/base.apk\n";
        else
            out << "package:/data/app/config.en.apk\n";
    } else if (action.startsWith("shell stat "))
        out << (mode == "large" ? "100663297" : "1000");
    else if (args.at(2) == "pull" && args.size() == 5) {
        if (mode == "incomplete" && args[3].endsWith("config.en.apk")) return 4;
        return QFile::copy(qEnvironmentVariable("TEST_DEVICE_APK"), args[4]) ? 0 : 5;
    } else if (action.startsWith("shell cmd package resolve-activity --brief --user 10 "))
        out << (mode == "wrong-launcher" ? "org.other/.Main" : "org.example.app/.Main");
    else {
        QFile log(qEnvironmentVariable("TEST_DEVICE_LOG"));
        if (!log.open(QIODevice::Append)) return 6;
        log.write(action.toUtf8() + '\n');
        if (mode == "denied")
            out << "Failure [permission denied]";
        else if (action == "shell pm enable --user 10 org.example.app")
            out << "new state: enabled";
        else if (action == "shell pm disable-user --user 10 org.example.app")
            out << "new state: disabled-user";
        else if (action == "shell pm uninstall --user 10 org.example.app" || action.startsWith("install -r ")
            || action.startsWith("install-multiple -r "))
            out << "Success\n";
        else if (action == "shell am force-stop --user 10 org.example.app")
            return 0;
        else if (action.startsWith("shell am start --user 10 ") && action.endsWith("-n 'org.example.app/.Main'"))
            return 0;
        else
            return 7;
    }
    return 0;
}
