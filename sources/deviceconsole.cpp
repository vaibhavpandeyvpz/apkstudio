#include "deviceconsole.h"
#include "mainwindow.h"
#include "packages.h"
#include "studio.h"
#include <QtWidgets>
#include <QtConcurrent/QtConcurrentRun>

namespace {
QPushButton *action(QBoxLayout *layout, const QString &icon, const QString &name)
{
    auto b = new QPushButton(Studio::icon(icon),name);
    layout->addWidget(b);
    return b;
}

void stop(QProcess &p)
{
    if (p.state() != QProcess::NotRunning) {
        p.kill();
        p.waitForFinished(1000);
    }
}

struct Message {
    QString time, pid, level, tag, text, process;
    QString line() const { return time+" "+pid+" "+level+"/"+tag+": "+text; }
};

QString projectId(const QString &folder)
{
    if (folder.isEmpty()) return {};
    QFile file(folder + "/AndroidManifest.xml");
    if (!file.open(QFile::ReadOnly)) return {};
    QXmlStreamReader reader(&file);
    return reader.readNextStartElement() ? reader.attributes().value("package").toString() : QString();
}
}

class DeviceConsole::Session : public QObject {
public:
    DeviceConsole *ui;
    QProcess logs, ps;
    QTimer flush, poll, debounce;
    QByteArray buffer;
    QHash<QString,QString> names;
    QList<Message> history;
    QTreeWidget *list;
    QLabel *status;
    QLineEdit *filter,*tag,*pid;
    QComboBox *package,*level;
    QPushButton *pause,*start,*current;
    QCheckBox *regex;
    QString serial;
    int pending = 0;
    int count = 0;
    QTreeWidgetItem *crash = nullptr;
    QString crashPid;
    int epoch = 0;
    explicit Session(DeviceConsole *view) : QObject(view),ui(view) {
        auto layout = new QVBoxLayout(view);
        layout->setContentsMargins(6,3,6,4);
        auto tools = new QHBoxLayout;
        layout->addLayout(tools);
        start = action(tools,"play_arrow",tr("Start"));
        pause = action(tools,"horizontal_rule",tr("Pause"));
        pause->setCheckable(true);
        auto clear = action(tools,"close",tr("Clear"));
        auto save = action(tools,"save",tr("Export…"));
        status = new QLabel(tr("Choose Logcat on a connected device, or select a build device and press Start."));
        status->setTextFormat(Qt::PlainText);
        status->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        tools->addWidget(status,1);
        auto row = new QHBoxLayout;
        layout->addLayout(row);
        package = new QComboBox;
        package->setEditable(true);
        package->setInsertPolicy(QComboBox::NoInsert);
        package->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        package->lineEdit()->setPlaceholderText(tr("All apps"));
        package->lineEdit()->setClearButtonEnabled(true);
        package->setAccessibleName(tr("Package name"));
        row->addWidget(package,2);
        current = action(row,"my_location",tr("Project"));
        current->setCheckable(true);
        current->setToolTip(tr("Follow the selected decoded project"));
        connect(package,&QComboBox::activated,this,[this]{ current->setChecked(false); });
        connect(package->lineEdit(),&QLineEdit::textEdited,this,[this]{ current->setChecked(false); });
        level = new QComboBox;
        level->addItems({tr("Verbose"),tr("Debug"),tr("Info"),tr("Warning"),tr("Error"),tr("Fatal")});
        level->setAccessibleName(tr("Minimum priority"));
        row->addWidget(level);
        auto input = [&](const QString &name, int stretch) {
            auto box = new QLineEdit;
            box->setPlaceholderText(name);
            box->setAccessibleName(name);
            box->setClearButtonEnabled(true);
            row->addWidget(box,stretch);
            connect(box,&QLineEdit::textChanged,this,[this]{ debounce.start(); });
            return box;
        };
        tag = input(tr("Tag"),1);
        pid = input(tr("PID or process"),1);
        filter = input(tr("Search logs"),2);
        regex = new QCheckBox(tr("Regex"));
        row->addWidget(regex);
        list = new QTreeWidget;
        list->setObjectName("LogMessages");
        list->setHeaderLabels({tr("Time"),tr("PID"),tr("Level"),tr("Tag"),tr("Message")});
        list->setUniformRowHeights(true);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->setSelectionMode(QAbstractItemView::ExtendedSelection);
        list->setColumnWidth(0,166);
        list->setColumnWidth(1,64);
        list->setColumnWidth(2,60);
        list->setColumnWidth(3,152);
        layout->addWidget(list,1);
        connect(list,&QTreeWidget::itemActivated,this,[this](QTreeWidgetItem *item) {
            static const QRegularExpression frame(R"(\bat ([\w.$]+)\.([\w$<>]+)\([^():]*(?::(\d+))?\))");
            auto m = frame.match(item->text(4));
            if (m.hasMatch() && ui->navigate) ui->navigate(m.captured(1),m.captured(2),m.captured(3).toInt());
        });
        auto copy = new QShortcut(QKeySequence::Copy,list);
        copy->setContext(Qt::WidgetShortcut);
        connect(copy,&QShortcut::activated,this,[this] {
            QStringList lines;
            for (auto row : list->selectedItems()) lines << row->data(0,Qt::UserRole).toString();
            if (!lines.isEmpty()) Studio::copyText(list, lines.join('\n'));
        });
        connect(save,&QPushButton::clicked,this,[this] {
            auto path = QFileDialog::getSaveFileName(ui,tr("Export displayed logs"),"logcat.txt");
            if (path.isEmpty()) return;
            QSaveFile out(path);
            bool ok = out.open(QIODevice::WriteOnly);
            for (QTreeWidgetItemIterator it(list); ok && *it; ++it) {
                auto bytes = ((*it)->data(0,Qt::UserRole).toString()+"\n").toUtf8();
                ok = out.write(bytes) == bytes.size();
            }
            if (!ok || !out.commit()) QMessageBox::warning(ui,tr("Logcat"),out.errorString());
        });
        connect(start,&QPushButton::clicked,this,[this] {
            if (logs.state()!=QProcess::NotRunning) { stop(logs); return; }
            begin(serial.isEmpty() ? QSettings().value("last_device").toString() : serial,package->currentText());
        });
        connect(current,&QPushButton::clicked,this,[this] {
            if (current->isChecked()) ui->projectChanged();
            else package->setEditText({});
        });
        connect(pause,&QPushButton::toggled,this,[this](bool held) {
            pause->setText(held ? tr("Resume") : tr("Pause"));
            if (!held) redraw();
        });
        connect(clear,&QPushButton::clicked,this,[this] { history.clear(); buffer.clear(); pending = count = 0; crash = nullptr; list->clear(); });
        debounce.setSingleShot(true);
        debounce.setInterval(150);
        connect(&debounce,&QTimer::timeout,this,[this]{ redraw(); });
        connect(level,&QComboBox::currentIndexChanged,this,[this]{ debounce.start(); });
        connect(regex,&QCheckBox::toggled,this,[this]{ debounce.start(); });
        connect(package,&QComboBox::currentTextChanged,this,[this]{ debounce.start(); });
        connect(&poll,&QTimer::timeout,this,[this] {
            if (ps.state()==QProcess::NotRunning)
                ps.start(ProcessUtils::adbExe(),{"-s",serial,"shell","ps","-A","-o","PID,NAME"});
        });
        connect(&ps,&QProcess::finished,this,[this] {
            auto lines = QString::fromUtf8(ps.readAllStandardOutput()).split('\n');
            ps.readAllStandardError();
            QHash<QString,QString> map;
            for (const auto &s : lines) {
                auto pair = s.simplified().split(' ');
                if (pair.size()==2 && pair.first().toInt()>0) map.insert(pair.first(),pair.last());
            }
            if (!map.isEmpty()) names = map;
            bool changed = false;
            for (auto &m : history) {
                if (m.process.isEmpty() && names.contains(m.pid)) {
                    m.process = names.value(m.pid);
                    changed = true;
                }
            }
            if (changed && (!package->currentText().isEmpty() || !pid->text().isEmpty())) redraw();
        });
        connect(&logs,&QProcess::readyReadStandardOutput,this,[this] {
            buffer += logs.readAllStandardOutput();
            static const QRegularExpression pattern(R"(^(\d+-\d+\s+\S+)\s+(\d+)\s+\d+\s+([VDIWEF])\s+([^:]+): ?(.*)$)");
            int offset = 0;
            for (;;) {
                auto end = buffer.indexOf('\n',offset);
                if (end < 0) break;
                const auto m = pattern.match(QString::fromUtf8(buffer.constData()+offset,end-offset).trimmed());
                offset = end+1;
                if (!m.hasMatch()) continue;
                const auto process = m.captured(2);
                if (m.captured(5).startsWith("Process: ")) {
                    auto name = m.captured(5).mid(9).section(',',0,0);
                    names[process] = name;
                    for (int i=history.size()-1; i>=0 && i>=history.size()-30; --i)
                        if (history[i].pid==process) history[i].process = name;
                }
                history.append({m.captured(1),process,m.captured(3),m.captured(4).trimmed(),m.captured(5),names.value(process)});
                ++pending;
                if (history.size()>5000) { history.remove(0,1000); pending = history.size(); }
            }
            buffer.remove(0,offset);
            if (buffer.size()>65536) buffer.clear();
        });
        connect(&flush,&QTimer::timeout,this,[this] { if (pending && !pause->isChecked() && !debounce.isActive()) redraw(true); });
        connect(&logs,&QProcess::finished,this,[this] {
            poll.stop();
            flush.stop();
            stop(ps);
            if (pending) redraw();
            start->setText(tr("Start"));
            status->setText(serial+" · "+tr("Stopped. ")+QString::fromUtf8(logs.readAllStandardError()).trimmed());
        });
        connect(&logs,&QProcess::errorOccurred,this,[this](auto e) {
            if (e == QProcess::FailedToStart) {
                poll.stop(); flush.stop(); start->setText(tr("Start")); status->setText(logs.errorString());
            }
        });
    }

    ~Session() override {
        logs.disconnect(this);
        ps.disconnect(this);
        stop(logs);
        stop(ps);
    }

    void begin(QString target, QString app) {
        if (target.isEmpty() || ProcessUtils::adbExe().isEmpty()) {
            status->setText(tr("Select Logcat in Device manager for an online device with ADB configured."));
            return;
        }
        stop(logs);
        stop(ps);
        serial = target;
        ++epoch;
        buffer.clear(); history.clear(); names.clear(); list->clear(); pending=count=0; crash=nullptr;
        package->clear();
        package->setEditText(app);
        package->lineEdit()->setCursorPosition(0);
        pause->setChecked(false);
        auto watcher = new QFutureWatcher<QStringList>(this);
        connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,revision = epoch] {
            watcher->deleteLater();
            if (revision!=epoch) return;
            QSignalBlocker guard(package);
            auto text = package->currentText();
            package->addItem("");
            package->addItems(watcher->result());
            package->setEditText(text);
        });
        watcher->setFuture(QtConcurrent::run([target] {
            QStringList ids;
            for (bool system : {false,true}) {
                QList<Packages::Installed> items;
                QString error;
                if (Packages::apps(target,system,items,error))
                    for (const auto &app : items) ids << app.package;
            }
            ids.removeDuplicates();
            ids.sort();
            return ids;
        }));
        start->setText(tr("Stop"));
        status->setText(serial+tr(" · Connecting…"));
        logs.start(ProcessUtils::adbExe(),{"-s",target,"logcat","-v","threadtime","-T","350"});
        poll.start(2000);
        ps.start(ProcessUtils::adbExe(),{"-s",serial,"shell","ps","-A","-o","PID,NAME"});
        flush.start(300);
    }

    void redraw(bool append = false) {
        if (pause->isChecked()) return;
        auto bar = list->verticalScrollBar();
        bool tail = bar->value() >= bar->maximum()-3;
        int pos = bar->value();
        QRegularExpression re(regex->isChecked() ? filter->text() : QRegularExpression::escape(filter->text()),
                              QRegularExpression::CaseInsensitiveOption);
        if (!re.isValid()) { status->setText(re.errorString()); return; }
        const auto first = append ? qMax(0,int(history.size())-pending) : 0;
        pending = 0;
        const auto app = package->currentText().trimmed();
        const auto process = pid->text().trimmed();
        list->setUpdatesEnabled(false);
        if (!first) {
            list->clear();
            crash = nullptr;
            count = 0;
        }
        for (int i=first; i<history.size(); ++i) {
            const auto &m = history.at(i);
            if (QString("VDIWEF").indexOf(m.level)<level->currentIndex() ||
                (!app.isEmpty() && m.process!=app && !m.process.startsWith(app+":")) ||
                (!process.isEmpty() && m.pid!=process && !m.process.contains(process,Qt::CaseInsensitive)) ||
                !m.tag.contains(tag->text(),Qt::CaseInsensitive) || !re.match(m.line()).hasMatch()) continue;
            auto row = new QTreeWidgetItem(QStringList{m.time,m.pid,m.level,m.tag,m.text});
            row->setData(0,Qt::UserRole,m.line());
            row->setToolTip(4,m.line().toHtmlEscaped());
            row->setToolTip(1,m.process.toHtmlEscaped());
            if (m.level=="E" || m.level=="F") row->setForeground(2,Studio::error());
            if (m.text.startsWith("FATAL EXCEPTION") || m.text.startsWith("Fatal signal")) {
                crash = row;
                crashPid = m.pid;
                row->setIcon(0,Studio::icon("warning"));
            }
            if (crash && crash!=row && crashPid==m.pid && m.tag=="AndroidRuntime") crash->addChild(row);
            else {
                if (crashPid==m.pid && row!=crash) crash = nullptr;
                list->addTopLevelItem(row);
                if (row==crash) row->setExpanded(true);
            }
            ++count;
        }
        list->setUpdatesEnabled(true);
        if (tail) list->scrollToBottom(); else bar->setValue(pos);
        status->setText(tr("%1 · %2 of %3 lines").arg(serial).arg(count).arg(history.size()));
    }
};

DeviceConsole::DeviceConsole() : session(new Session(this)) {}

void DeviceConsole::projectChanged()
{
    if (!session->current->isChecked()) return;
    const auto id = projectFolder ? projectId(projectFolder()) : QString();
    if (!id.isEmpty()) session->package->setEditText(id);
    else {
        session->current->setChecked(false);
        session->status->setText(tr("Select a project with a decoded manifest first."));
    }
}

void DeviceConsole::follow(const QString &serial, const QString &package)
{
    session->current->setChecked(false);
    session->begin(serial,package);
}

void MainWindow::showLogs(const QString &serial, const QString &package)
{
    m_DockLog->show();
    m_DockLog->raise();
    m_Log->follow(serial,package);
}

void DeviceConsole::details(QWidget *owner, const QString &serial, bool capture)
{
    if (serial.isEmpty()) return;
    auto dialog = new QDialog(owner->window());
    dialog->setWindowTitle((capture ? tr("Screenshot") : tr("Device information"))+" · "+serial);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    auto layout = Studio::dialogLayout(dialog);
    auto status = new QLabel(tr("Reading from device…"));
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto text = new QPlainTextEdit;
    text->setReadOnly(true);
    text->setFont(Studio::editorFont());
    text->setVisible(!capture);
    layout->addWidget(text);
    auto row = new QHBoxLayout;
    layout->addLayout(row);
    row->addStretch();
    auto save = action(row,"save",tr("Save PNG…"));
    save->setVisible(capture);
    save->setEnabled(false);
    auto close = action(row,"close",tr("Close"));
    connect(close,&QPushButton::clicked,dialog,&QDialog::close);
    auto p = new QProcess(dialog);
    connect(dialog,&QDialog::finished,p,&QProcess::kill);
    connect(p,&QProcess::errorOccurred,dialog,[=] { status->setText(p->errorString()); });
    connect(p,&QProcess::finished,dialog,[=](int code) {
        auto bytes = p->readAllStandardOutput();
        QImage image;
        if (code || p->exitStatus() != QProcess::NormalExit || bytes.isEmpty() || (capture && !image.loadFromData(bytes,"PNG"))) {
            status->setText(tr("Device request failed. ")+QString::fromUtf8(p->readAllStandardError()));
        } else if (capture) {
            status->setPixmap(QPixmap::fromImage(image.scaled(700,520,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
            status->setAlignment(Qt::AlignCenter);
            save->setEnabled(true);
            connect(save,&QPushButton::clicked,dialog,[=] {
                auto file = QFileDialog::getSaveFileName(dialog,tr("Save screenshot"),"screen.png","PNG (*.png)");
                if (file.isEmpty()) return;
                QSaveFile out(file);
                if (!out.open(QIODevice::WriteOnly) || out.write(bytes)!=bytes.size() || !out.commit())
                    QMessageBox::warning(dialog,tr("Screenshot"),out.errorString());
            });
        } else {
            status->hide();
            text->setPlainText(QString::fromUtf8(bytes));
        }
    });
    dialog->resize(570,capture ? 340 : 490);
    dialog->show();
    QStringList args{"-s",serial};
    if (capture) args << "exec-out" << "screencap" << "-p";
    else args << "shell" << "echo Model; getprop ro.product.model; echo Android; getprop ro.build.version.release; "
        "echo 'API level'; getprop ro.build.version.sdk; echo CPU; getprop ro.product.cpu.abilist; "
        "echo 'CPU cores'; cat /sys/devices/system/cpu/possible; echo; grep -E '^Mem(Total|Available)' /proc/meminfo; "
        "echo; df -h /data; echo; wm size; wm density; echo; dumpsys battery";
    p->start(ProcessUtils::adbExe(),args);
    QTimer::singleShot(20000,p,[p] { if (p->state()!=QProcess::NotRunning) p->kill(); });
}

void DeviceConsole::record(QWidget *owner, const QString &serial)
{
    if (serial.isEmpty()) return;
    const auto path = QFileDialog::getSaveFileName(owner,tr("Record device screen"),"screen.mp4","Video (*.mp4)");
    if (path.isEmpty()) return;
    QTemporaryDir tmp;
    if (!tmp.isValid()) {
        QMessageBox::warning(owner, tr("Screen recording"), tmp.errorString());
        return;
    }
    const auto local = tmp.filePath("video.mp4");
    const auto remote = "/sdcard/apkstudio-" + QUuid::createUuid().toString(QUuid::Id128) + ".mp4";
    const auto adb = ProcessUtils::adbExe();
    const QStringList target{"-s",serial};
    QProcess recorder;
    QProgressDialog progress(tr("Recording %1 · maximum 3 minutes").arg(serial),tr("Stop and save"),0,0,owner);
    progress.setMinimumDuration(0);
    progress.setWindowTitle(tr("Screen recording"));
    recorder.start(adb,target + QStringList{"shell","echo $$; exec screenrecord --time-limit 180 "+remote});
    if (!recorder.waitForReadyRead(5000)) {
        stop(recorder);
        QMessageBox::warning(owner,tr("Screen recording"),tr("Could not start screen recording on this device."));
        return;
    }
    const int pid = recorder.readLine().trimmed().toInt();
    connect(&recorder,&QProcess::finished,&progress,&QProgressDialog::accept);
    if (recorder.state()!=QProcess::NotRunning && progress.exec()!=QDialog::Accepted && pid>1) {
        // Only signal the process that still owns this specific output.
        QProcess interrupt;
        interrupt.start(adb,target + QStringList{"shell",QString("grep -Fq %1 /proc/%2/cmdline && kill -2 %2").arg(remote).arg(pid)});
        interrupt.waitForFinished(3000);
    }
    if (recorder.state()!=QProcess::NotRunning && !recorder.waitForFinished(8000)) {
        stop(recorder);
        QMessageBox::warning(owner,tr("Screen recording"),tr("Recording could not be stopped. Check %1 on the device after 3 minutes.").arg(remote));
        return;
    }
    auto result = ToolTask::run(owner,tr("Saving recording…"),[&](const ToolTask::Progress &) {
        if (ProcessUtils::runCommand(adb,target+QStringList{"pull",remote,local}).code!=0) return false;
        QFile in(local);
        QSaveFile out(path);
        if (in.size()<32 || !in.open(QFile::ReadOnly) || !out.open(QIODevice::WriteOnly)) return false;
        while (!in.atEnd()) {
            auto bytes = in.read(1024*1024);
            if (bytes.isEmpty() || out.write(bytes)!=bytes.size()) return false;
        }
        return in.error() == QFile::NoError && out.pos() == in.size() && out.commit();
    },false);
    if (result!=ToolTask::Succeeded) {
        QMessageBox::warning(owner,tr("Screen recording"),tr("Could not save the recording. Check %1 on the device.\n%2")
            .arg(remote,QString::fromUtf8(recorder.readAllStandardError())));
        return;
    }
    QProcess::startDetached(adb,target+QStringList{"shell","rm",remote});
    QToolTip::showText(owner->mapToGlobal(owner->rect().center()),tr("Recording saved to %1").arg(QDir::toNativeSeparators(path)),owner);
}
