#include "mainwindow.h"
#include "packages.h"
#include "apkanalysis.h"
#include <QTabWidget>
#include "studio.h"
#include "deviceselectiondialog.h"
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QFileDialog>
#include <QHeaderView>
#include <QJsonArray>
#include <QMenu>
#include <QMessageBox>
#include <QFutureWatcher>
#include <QLineEdit>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTreeWidget>

namespace {
QLabel *plain(const QString &text = {})
{
    auto label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return label;
}

QPushButton *button(QBoxLayout *row, const QString &icon, const QString &text)
{
    auto b = new QPushButton(Studio::icon(icon), text);
    b->setAutoDefault(false);
    row->addWidget(b);
    return b;
}

QTreeWidget *table(const QStringList &columns)
{
    auto tree = new QTreeWidget;
    tree->setHeaderLabels(columns);
    tree->setRootIsDecorated(false);
    tree->setUniformRowHeights(true);
    tree->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    tree->header()->setStretchLastSection(false);
    tree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    return tree;
}

QPixmap appIcon(const QByteArray &data, QWidget *view)
{
    QPixmap pixmap;
    auto scale = view->devicePixelRatioF();
    if (!pixmap.loadFromData(data)) return Studio::icon("package_2").pixmap(QSize(42,42), scale);
    pixmap = pixmap.scaled(QSize(44,44) * scale, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    pixmap.setDevicePixelRatio(scale);
    return pixmap;
}

bool run(QWidget *owner, const QString &title, const ToolTask::Job &job, QString &error)
{
    error.clear();
    const auto result = ToolTask::run(owner, title, job);
    if (result == ToolTask::Failed)
        QMessageBox::warning(owner, title, error.isEmpty() ? QObject::tr("Operation failed. See Console.") : error);
    return result == ToolTask::Succeeded;
}

QString destination(QWidget *parent, const QString &name)
{
    const auto base = QFileDialog::getExistingDirectory(parent, QObject::tr("Choose a parent folder"));
    if (base.isEmpty()) return {};
    auto path = QDir(base).filePath(name);
    for (int i = 2; QFileInfo::exists(path) || QFileInfo(path).isSymLink(); ++i)
        path = QDir(base).filePath(name + "-" + QString::number(i));
    return path;
}
}

void MainWindow::openDex(const QString &path)
{
    if (path.isEmpty() || m_Task) return;
    const auto folder = destination(this, QFileInfo(path).completeBaseName() + "-dex");
    if (folder.isEmpty()) return;
    auto error = std::make_shared<QString>();
    startTask(tr("Disassembling DEX…"), folder, [=](const ToolTask::Progress &) {
        return Packages::decodeDex(path, folder, *error);
    }, [this, folder, error](ToolTask::Result result) {
        if (result == ToolTask::Cancelled) return tr("DEX import cancelled.");
        if (result != ToolTask::Succeeded) return *error;
        openProject(folder);
        return tr("DEX workspace opened. Use Build to export a new DEX.");
    });
}

void MainWindow::inspectPackages(const QStringList &paths, bool temporary, bool allowOpen)
{
    if (paths.isEmpty() || m_Task) return;
    auto owner = QApplication::activeModalWidget();
    QDialog dialog(owner ? owner : this);
    dialog.setObjectName("PackageInspector");
    dialog.setWindowTitle(tr("Package inspector"));
    dialog.resize(1060, 700);
    QTemporaryDir work;
    QList<Packages::Part> parts;
    QString error;
    const bool archive = paths.size() == 1 && !paths.first().endsWith(".apk", Qt::CaseInsensitive);
    if (!run(dialog.parentWidget(), tr("Inspect packages"), [&](const ToolTask::Progress &report) {
        QStringList inputs;
        if (archive) {
            if (!work.isValid() || !Packages::unpack(paths.first(), work.path(), inputs, error)) return false;
        } else inputs = paths;
        return Packages::load(inputs, parts, report, error);
    }, error)) return;

    auto layout = Studio::dialogLayout(&dialog);
    auto header = new QHBoxLayout;
    auto icon = new QLabel;
    header->addWidget(icon);
    auto title = plain();
    title->setProperty("heading", true);
    header->addWidget(title, 1);
    layout->addLayout(header);
    auto entries = table({tr("APK"), tr("Split"), tr("Type"), tr("Size")});
    entries->setAccessibleName(tr("Select APKs to export, install or merge"));
    entries->setMaximumHeight(115);
    layout->addWidget(entries);
    entries->setVisible(parts.size() > 1);
    int base = 0;
    for (int i = 0; i < parts.size(); ++i) {
        const auto &part = parts.at(i);
        auto item = new QTreeWidgetItem(entries, {part.name, part.split.isEmpty() ? tr("Base") : part.split,
            Packages::kind(part.split), locale().formattedDataSize(part.details.value("bytes").toInteger())});
        item->setCheckState(0, Qt::Checked);
        item->setToolTip(0, part.name.toHtmlEscaped());
        if (part.split.isEmpty()) base = i;
    }
    auto info = table({tr("Property"), tr("Value")});
    info->setAccessibleName(tr("APK metadata"));
    info->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    info->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    info->setUniformRowHeights(false);
    info->setWordWrap(true);
    auto tabs = new QTabWidget;
    tabs->setObjectName("InspectorTabs");
    tabs->addTab(info, Studio::icon("info"), tr("Overview"));
    auto explorer = ApkAnalysis::addPages(tabs);
    layout->addWidget(tabs, 1);
    connect(entries, &QTreeWidget::currentItemChanged, &dialog, [&](QTreeWidgetItem *item) {
        if (!item) return;
        const auto &part = parts.at(entries->indexOfTopLevelItem(item));
        const auto data = part.details;
        explorer->select(part.path, data);
        const auto value = [&](const QString &key) { return data.value(key).toString(); };
        const auto list = [&](const QString &key) { return data.value(key).toVariant().toStringList().join(", "); };
        info->clear();
        title->setText((value("name").isEmpty() ? part.name : value("name")) + "\n" + part.package);
        icon->setPixmap(appIcon(part.icon, &dialog));
        const auto add = [info](const QString &key, const QString &value) {
            if (value.isEmpty()) return;
            auto row = new QTreeWidgetItem(info, {key, value});
            row->setToolTip(1, value.toHtmlEscaped());
        };
        add(tr("Version"), value("versionName") + " (" + part.version + ")");
        add(tr("Split"), part.split);
        add(tr("APK size"), locale().formattedDataSize(data.value("bytes").toInteger()));
        add(tr("Minimum SDK"), value("minSdk"));
        add(tr("Target SDK"), value("targetSdk"));
        add(tr("Launcher"), value("launcher"));
        add(tr("Architectures"), list("architectures"));
        add(tr("DEX files (%1)").arg(data.value("dex").toArray().size()), list("dex"));
        const auto sizes = data.value("contents").toObject();
        for (auto it = sizes.begin(); it != sizes.end(); ++it)
            add(tr("%1 (uncompressed)").arg(it.key()), locale().formattedDataSize(it.value().toInteger()));
        add(tr("Certificate"), part.signer);
        add(tr("Certificate SHA-256"), part.certificate);
        add(tr("Verification"), value("verificationError"));
        for (const auto &permission : data.value("permissions").toArray()) add(tr("Permission"), permission.toString());
    });
    entries->setCurrentItem(entries->topLevelItem(base));
    auto note = plain();
    layout->addWidget(note);
    auto actions = new QHBoxLayout;
    layout->addLayout(actions);
    auto save = button(actions, "download", tr("Export…"));
    auto install = button(actions, "android", tr("Install…"));
    auto merge = button(actions, "build", tr("Merge and sign…"));
    merge->setVisible(parts.size() > 1);
    actions->addStretch();
    auto open = button(actions, "folder_open", tr("Open selected…"));
    open->setVisible(allowOpen);
    auto close = button(actions, "close", tr("Close"));
    connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    const auto selected = [&] {
        QList<Packages::Part> chosen;
        for (int i = 0; i < parts.size(); ++i)
            if (entries->topLevelItem(i)->checkState(0) == Qt::Checked) chosen << parts.at(i);
        return chosen;
    };
    const auto update = [&] {
        const auto chosen = selected();
        const auto warning = Packages::validate(chosen, true);
        note->setText(warning.isEmpty() ? tr("%1 selected · Package, version and signing certificate verified.").arg(chosen.size()) : warning);
        merge->setEnabled(chosen.size() > 1 && warning.isEmpty());
        install->setEnabled(warning.isEmpty());
        save->setEnabled(!chosen.isEmpty());
    };
    connect(entries, &QTreeWidget::itemChanged, &dialog, update);
    update();
    connect(save, &QPushButton::clicked, &dialog, [&] {
        const auto chosen = selected();
        const auto folder = destination(&dialog, chosen.first().package);
        if (folder.isEmpty()) return;
        if (run(&dialog, tr("Export APKs"), [&](const ToolTask::Progress &) {
            QTemporaryDir stage(QFileInfo(folder).dir().filePath(".export-XXXXXX"));
            if (!stage.isValid()) return false;
            for (const auto &part : chosen) {
                if (QThread::currentThread()->isInterruptionRequested()) return false;
                if (!QFile::copy(part.path, stage.filePath(part.name))) {
                    error = tr("Cannot copy %1. Check for duplicate names.").arg(part.name);
                    return false;
                }
            }
            if (!QDir().rename(stage.path(), folder)) return false;
            stage.setAutoRemove(false);
            return true;
        }, error)) note->setText(tr("Exported to %1").arg(folder));
    });
    connect(install, &QPushButton::clicked, &dialog, [&] {
        DeviceSelectionDialog device(&dialog);
        if (device.exec() != QDialog::Accepted) return;
        const auto serial = device.selectedDeviceSerial();
        const auto chosen = selected();
        if (run(&dialog, tr("Install packages"), [&](const ToolTask::Progress &) {
            return Packages::install(serial, chosen, error);
        }, error)) note->setText(tr("Installed on %1").arg(serial));
        updateBuildActions();
    });
    connect(merge, &QPushButton::clicked, &dialog, [&] {
        const auto chosen = selected();
        const auto output = QFileDialog::getSaveFileName(&dialog, tr("Save new signed APK"),
            chosen.first().package + "-merged.apk", tr("Android packages (*.apk)"));
        if (output.isEmpty()) return;
        if (run(&dialog, tr("Merge configuration splits"), [&](const ToolTask::Progress &progress) {
            return Packages::merge(chosen, output, progress, error);
        }, error)) note->setText(tr("Signed APK saved to %1").arg(output));
    });
    connect(open, &QPushButton::clicked, &dialog, &QDialog::accept);
    if (dialog.exec() != QDialog::Accepted) return;
    const auto &part = parts.at(entries->indexOfTopLevelItem(entries->currentItem()));
    QString path = part.path;
    if (temporary || archive) {
        path = QFileDialog::getSaveFileName(this, tr("Save APK before opening"), part.name, tr("Android package (*.apk)"));
        if (path.isEmpty()) return;
        if (!QFile::copy(part.path, path)) {
            QMessageBox::warning(this, tr("Open APK"), tr("Choose a new APK filename."));
            return;
        }
    }
    openApkFile(path);
}

namespace {
struct Inventory {
    QList<Packages::Installed> apps;
    QString error;
};

class AppsWindow final : public QDialog {
    Q_DECLARE_TR_FUNCTIONS(AppsWindow)
public:
    using Inspector = std::function<void(const QStringList &)>;
    AppsWindow(QWidget *owner, const QString &serial, Inspector inspect)
        : QDialog(owner), serial(serial), inspect(inspect)
    {
        setWindowTitle(tr("Installed apps · %1").arg(serial));
        setWindowFlag(Qt::WindowMaximizeButtonHint);
        setAttribute(Qt::WA_DeleteOnClose);
        resize(1000, 600);
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(16, 16, 16, 16);
        layout->setSpacing(10);
        auto tools = new QHBoxLayout;
        search = new QLineEdit;
        search->setClearButtonEnabled(true);
        search->setPlaceholderText(tr("Filter by package or loaded app name"));
        search->setAccessibleName(tr("Filter installed apps"));
        search->addAction(Studio::icon("search"), QLineEdit::LeadingPosition);
        tools->addWidget(search, 1);
        type = new QComboBox;
        type->addItems({tr("All apps"), tr("User installed"), tr("System apps")});
        type->setAccessibleName(tr("App type"));
        tools->addWidget(type);
        refresh = button(tools, "refresh", tr("Refresh"));
        layout->addLayout(tools);
        tree = table({tr("Package"), tr("Type"), tr("State"), tr("Version"), tr("Installed"), tr("Name")});
        tree->setAccessibleName(tr("Installed apps"));
        tree->setIconSize(QSize(20, 20));
        tree->header()->setSectionResizeMode(3, QHeaderView::Interactive);
        tree->setColumnWidth(3, 105);
        tree->header()->setSectionResizeMode(5, QHeaderView::Interactive);
        tree->setColumnWidth(5, 165);
        tree->header()->moveSection(5, 1);
        tree->sortByColumn(0, Qt::AscendingOrder);
        tree->setSortingEnabled(true);
        layout->addWidget(tree, 1);
        auto summary = new QHBoxLayout;
        icon = new QLabel;
        icon->setFixedSize(52, 52);
        icon->setAlignment(Qt::AlignCenter);
        summary->addWidget(icon);
        auto details = new QVBoxLayout;
        title = plain();
        title->setProperty("heading", true);
        subtitle = plain();
        details->addWidget(title);
        details->addWidget(subtitle);
        summary->addLayout(details, 1);
        count = plain();
        count->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
        summary->addWidget(count);
        layout->addLayout(summary);
        auto actions = new QHBoxLayout;
        view = button(actions, "info", tr("Inspect…"));
        save = button(actions, "download", tr("Pull APKs…"));
        actions->addStretch();
        launch = button(actions, "play_arrow", tr("Launch"));
        stop = button(actions, "stop", tr("Force stop"));
        toggle = button(actions, "horizontal_rule", tr("Disable"));
        remove = button(actions, "delete_sweep", tr("Uninstall"));
        layout->addLayout(actions);
        tree->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(tree, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
            auto item = tree->itemAt(pos);
            if (!item) return;
            tree->setCurrentItem(item);
            const auto app = current();
            QMenu menu(this);
            auto copyId = menu.addAction(Studio::icon("content_copy"), tr("Copy package name"));
            auto copyPath = menu.addAction(tr("Copy base APK path"));
            menu.addSeparator();
            for (auto b : {view, save, launch, stop, toggle, remove}) {
                auto action = menu.addAction(b->icon(), b->text());
                action->setEnabled(b->isEnabled());
                connect(action, &QAction::triggered, b, &QPushButton::click);
            }
            const auto action = menu.exec(tree->viewport()->mapToGlobal(pos));
            if (action == copyId) QApplication::clipboard()->setText(app.package);
            if (action == copyPath) QApplication::clipboard()->setText(app.path);
        });
        delay.setSingleShot(true);
        delay.setInterval(120);
        connect(&delay, &QTimer::timeout, this, &AppsWindow::preview);
        connect(search, &QLineEdit::textChanged, this, &AppsWindow::filter);
        connect(type, &QComboBox::currentIndexChanged, this, &AppsWindow::filter);
        connect(tree, &QTreeWidget::currentItemChanged, this, &AppsWindow::selection);
        connect(tree, &QTreeWidget::itemActivated, view, &QPushButton::click);
        connect(refresh, &QPushButton::clicked, this, &AppsWindow::reload);
        connect(save, &QPushButton::clicked, this, [this] { fetch(false); });
        connect(view, &QPushButton::clicked, this, [this] { fetch(true); });
        connect(launch, &QPushButton::clicked, this, [this] { act("launch", tr("Launch")); });
        connect(stop, &QPushButton::clicked, this, [this] { act("stop", tr("Force stop")); });
        connect(toggle, &QPushButton::clicked, this, [this] {
            act(current().disabled ? "enable" : "disable", toggle->text());
        });
        connect(remove, &QPushButton::clicked, this, [this] { act("uninstall", tr("Uninstall")); });
        reload();
    }

private:
    Packages::Installed current() const
    {
        auto item = tree->currentItem();
        return item && !item->isHidden() ? apps.value(item->text(0)) : Packages::Installed{};
    }

    void reload()
    {
        const auto previous = current().package;
        ++generation;
        refresh->setEnabled(false);
        tree->clear();
        apps.clear();
        previews.clear();
        selection();
        count->clear();
        auto watcher = new QFutureWatcher<Inventory>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, previous] {
            const auto result = watcher->result();
            watcher->deleteLater();
            refresh->setEnabled(true);
            tree->setSortingEnabled(false);
            const auto appIcon = Studio::icon("package_2");
            const auto systemIcon = Studio::icon("android");
            for (const auto &app : result.apps) {
                apps.insert(app.package, app);
                auto item = new QTreeWidgetItem(tree, {app.package, app.system ? tr("System") : tr("User"),
                    app.disabled ? tr("Disabled") : tr("Enabled"),
                    app.versionName.isEmpty() ? app.version : app.versionName, app.installed.left(10)});
                item->setIcon(0, app.system ? systemIcon : appIcon);
                item->setToolTip(0, app.path.toHtmlEscaped());
                item->setToolTip(3, item->text(3).toHtmlEscaped());
                item->setToolTip(4, app.installed);
                if (app.package == previous) tree->setCurrentItem(item);
            }
            tree->setSortingEnabled(true);
            filter();
            if (!result.error.isEmpty()) {
                title->setText(tr("Couldn’t load apps. Check the device and refresh."));
                subtitle->setText(result.error.right(200));
            }
        });
        watcher->setFuture(QtConcurrent::run([device = serial] {
            Inventory result;
            if (!Packages::inventory(device, result.apps, result.error)) result.apps.clear();
            return result;
        }));
    }

    void filter()
    {
        const auto query = search->text().trimmed();
        const auto category = type->currentIndex();
        int visible = 0;
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            auto item = tree->topLevelItem(i);
            const auto id = item->text(0);
            const bool matches = (category == 0 || apps.value(id).system == (category == 2))
                && (id.contains(query, Qt::CaseInsensitive) || item->text(5).contains(query, Qt::CaseInsensitive));
            item->setHidden(!matches);
            if (matches) ++visible;
        }
        count->setText(tr("%1 of %2 apps").arg(visible).arg(apps.size()));
        hasMatches = visible > 0;
        if (tree->currentItem() && tree->currentItem()->isHidden()) tree->setCurrentItem(nullptr);
        selection();
    }

    void selection()
    {
        delay.stop();
        const auto app = current();
        const bool valid = !app.package.isEmpty();
        for (auto b : {view, save, toggle}) b->setEnabled(valid);
        for (auto b : {launch, stop}) b->setEnabled(valid && !app.disabled);
        remove->setEnabled(valid && !app.system);
        remove->setToolTip(app.system ? tr("System apps can be disabled if Android allows it.") : QString());
        toggle->setText(app.disabled ? tr("Enable") : tr("Disable"));
        toggle->setIcon(Studio::icon(app.disabled ? "check" : "horizontal_rule"));
        icon->setPixmap(appIcon({}, this));
        subtitle->clear();
        subtitle->setToolTip({});
        if (!valid) {
            if (!refresh->isEnabled()) title->setText(tr("Loading installed apps…"));
            else title->setText(hasMatches ? tr("Select an app to see its details") : tr("No matching apps"));
            return;
        }
        title->setText(app.package);
        QStringList info;
        if (!app.version.isEmpty()) info << tr("Version code %1").arg(app.version);
        if (!app.updated.isEmpty()) info << tr("Updated %1").arg(app.updated);
        if (!previews.contains(app.package)) {
            info << tr("Loading details…");
            delay.start();
        } else {
            const auto &part = previews[app.package];
            const auto name = part.name;
            if (!name.isEmpty()) title->setText(name + "  ·  " + app.package);
            icon->setPixmap(part.icon);
            const auto &paths = part.paths;
            info << (paths.isEmpty() ? tr("Preview unavailable") : paths.size() == 1 ? tr("Single APK")
                                                                                   : tr("%1 APKs").arg(paths.size()));
            const auto size = part.size;
            if (size > 0) info << tr("Base %1").arg(locale().formattedDataSize(size));
            subtitle->setToolTip(paths.join("\n").toHtmlEscaped());
        }
        subtitle->setText(info.join("   ·   "));
    }

    void preview()
    {
        const auto app = current();
        if (loading || app.package.isEmpty() || previews.contains(app.package)) return;
        loading = true;
        auto watcher = new QFutureWatcher<Packages::Part>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, id = app.package, revision = generation] {
            loading = false;
            watcher->deleteLater();
            if (revision == generation) {
                const auto part = watcher->result();
                const auto name = part.details.value("name").toString();
                const auto pixmap = appIcon(part.icon, this);
                previews.insert(id, {name, pixmap, part.details.value("paths").toVariant().toStringList(),
                                     part.details.value("bytes").toInteger()});
                for (auto item : tree->findItems(id, Qt::MatchExactly)) {
                    item->setText(5, name);
                    item->setToolTip(5, name.toHtmlEscaped());
                    if (!part.icon.isEmpty()) item->setIcon(0, pixmap);
                }
            }
            filter();
        });
        watcher->setFuture(QtConcurrent::run([device = serial, app] {
            QString error;
            return Packages::appDetails(device, app, error);
        }));
    }

    void fetch(bool open)
    {
        const auto app = current();
        if (app.package.isEmpty()) return;
        QTemporaryDir temp;
        if (open && !temp.isValid()) {
            QMessageBox::warning(this, tr("Inspect app"), temp.errorString());
            return;
        }
        const auto folder = open ? temp.filePath("apks") : destination(this, app.package);
        QString error;
        if (folder.isEmpty() || !run(this, tr("Pull %1").arg(app.package), [&](const ToolTask::Progress &progress) {
            return Packages::pull(serial, app.package, folder, progress, error, app.user);
        }, error)) return;
        if (open) {
            QStringList paths;
            for (const auto &file : QDir(folder).entryInfoList({"*.apk"}, QDir::Files)) paths << file.absoluteFilePath();
            inspect(paths);
        } else {
            QMessageBox done(QMessageBox::Information, tr("APKs saved"), QDir::toNativeSeparators(folder),
                             QMessageBox::Close, this);
            done.setTextFormat(Qt::PlainText);
            auto reveal = done.addButton(tr("Show in folder"), QMessageBox::ActionRole);
            done.exec();
            if (done.clickedButton() == reveal) QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
        }
    }

    void act(const QString &operation, const QString &label)
    {
        const auto app = current();
        if (app.package.isEmpty()) return;
        if (operation != "launch") {
            auto message = tr("%1 %2 on %3 for Android user %4?").arg(label, app.package, serial, app.user);
            if (operation == "uninstall") message += tr("\n\nThis removes the app and its data for this user.");
            if (operation == "stop") message += tr("\n\nUnsaved work in this app may be lost.");
            if (operation == "disable" && app.system) message += tr("\n\nDisabling a system app may disrupt Android or other apps.");
            QMessageBox prompt(QMessageBox::Warning, label, message, QMessageBox::Cancel, this);
            prompt.setTextFormat(Qt::PlainText);
            auto confirm = prompt.addButton(label, QMessageBox::AcceptRole);
            prompt.setDefaultButton(QMessageBox::Cancel);
            prompt.exec();
            if (prompt.clickedButton() != confirm) return;
        }
        QString error;
        if (run(this, label, [&](const ToolTask::Progress &) {
                return Packages::deviceAction(serial, app, operation, error);
            }, error) && operation != "launch" && operation != "stop") reload();
    }

    const QString serial;
    Inspector inspect;
    QHash<QString, Packages::Installed> apps;
    struct Preview {
        QString name;
        QPixmap icon;
        QStringList paths;
        qint64 size;
    };
    QHash<QString, Preview> previews;
    QTimer delay;
    int generation = 0;
    bool loading = false;
    bool hasMatches = false;
    QLineEdit *search;
    QComboBox *type;
    QTreeWidget *tree;
    QLabel *icon, *title, *subtitle, *count;
    QPushButton *refresh, *view, *save, *launch, *stop, *toggle, *remove;
};
}

void MainWindow::installedApps(const QString &serial)
{
    const auto name = "InstalledAppsWindow-" + serial;
    auto window = findChild<QDialog *>(name);
    if (!window) {
        window = new AppsWindow(this, serial, [this](const QStringList &paths) { inspectPackages(paths, true); });
        window->setObjectName(name);
    }
    if (window->isMinimized()) window->showNormal();
    window->show();
    window->raise();
    window->activateWindow();
}
