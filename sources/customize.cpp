#include "mainwindow.h"
#include "studio.h"
#include <QtWidgets>

namespace {
QString label(QAction *action)
{
    return action->text().remove('&').remove(QChar(0x2026)).trimmed();
}

QString sequence(QAction *action)
{
    return action->shortcut().toString(QKeySequence::PortableText);
}
}

void MainWindow::setupCustomization()
{
    setDockOptions(dockOptions() | AllowNestedDocks | AllowTabbedDocks | GroupedDragging);
    m_DefaultLayout = saveState(1);
    auto menus = menuBar()->findChildren<QMenu *>();
    menus << m_BuildOptions;
    for (auto menu : menus) {
        for (auto action : menu->actions()) {
            if (action->menu() || action->isSeparator() || action->property("commandId").isValid()) continue;
            auto id = menu->title().remove('&')+" / "+label(action);
            if (label(action).isEmpty() || m_Commands.contains(id)) continue;
            m_Commands[id] = action;
            action->setProperty("commandId",id);
            action->setProperty("defaultKey",sequence(action));
            connect(action,&QAction::triggered,this,[id] {
                QSettings settings;
                auto history = settings.value("command_frequency").toMap();
                history[id] = qMin(1000,history.value(id).toInt()+1);
                settings.setValue("command_frequency",history);
            });
        }
    }
    for (auto item : m_MainToolBar->actions()) {
        auto w = qobject_cast<QToolButton *>(m_MainToolBar->widgetForAction(item));
        if (!w) continue;
        QString name = item->property("commandLabel").toString().remove('&');
        if (w==m_ProjectTarget) name = tr("Project selector");
        if (w==m_DeviceTarget) name = tr("Device selector");
        if (w->objectName()=="BuildButton") name = tr("Build");
        if (!name.isEmpty()) m_ToolItems[name] = item;
    }
}

void MainWindow::applyCustomization()
{
    QSettings settings;
    const auto keys = settings.value("custom_keys").toMap();
    for (auto it=m_Commands.begin(); it!=m_Commands.end(); ++it) {
        auto action = it.value();
        const auto key = keys.value(it.key(),action->property("defaultKey")).toString();
        if (key==sequence(action)) continue;
        const auto old = action->shortcut().toString(QKeySequence::NativeText);
        auto tip = action->toolTip();
        if (!old.isEmpty()) tip.remove("("+old+")");
        action->setShortcut(QKeySequence::fromString(key,QKeySequence::PortableText));
        auto text = action->shortcut().toString(QKeySequence::NativeText);
        if (!text.isEmpty()) tip = tip.trimmed()+"  ("+text+")";
        action->setToolTip(tip);
        if (action==m_ActionQuickOpen) action->setIconText(tr("Files and commands    %1").arg(text));
    }
    const auto hidden = settings.value("hidden_controls").toStringList();
    for (auto it=m_ToolItems.begin(); it!=m_ToolItems.end(); ++it) it.value()->setVisible(!hidden.contains("top/"+it.key()));
    for (auto it=m_StatusItems.begin(); it!=m_StatusItems.end(); ++it) {
        auto visible = !hidden.contains("bottom/"+it.key());
        it.value()->setProperty("hiddenByUser",!visible);
        it.value()->setVisible(visible && (it.value()!=m_StatusCursor || activeEditor()));
    }
}

void MainWindow::customize()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Customize workspace"));
    dialog.resize(700,550);
    auto layout = Studio::dialogLayout(&dialog);
    auto pages = new QTabWidget;
    pages->setObjectName("InspectorTabs");
    layout->addWidget(pages);
    auto shortcuts = new QWidget;
    auto box = new QVBoxLayout(shortcuts);
    pages->addTab(shortcuts,Studio::icon("keyboard_command_key"),tr("Keyboard shortcuts"));
    auto filter = new QLineEdit;
    filter->setPlaceholderText(tr("Search commands and shortcuts"));
    filter->setClearButtonEnabled(true);
    box->addWidget(filter);
    auto list = new QTreeWidget;
    list->setRootIsDecorated(false);
    list->setHeaderLabels({tr("Command"),tr("Shortcut")});
    list->setColumnWidth(0,410);
    box->addWidget(list,1);
    auto controls = new QHBoxLayout;
    box->addLayout(controls);
    auto edit = new QKeySequenceEdit;
    edit->setMaximumSequenceLength(2);
    edit->setClearButtonEnabled(true);
    controls->addWidget(edit,1);
    auto reset = new QPushButton(tr("Restore default"));
    controls->addWidget(reset);
    auto hint = new QLabel;
    hint->setWordWrap(true);
    box->addWidget(hint);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel|QDialogButtonBox::RestoreDefaults);
    layout->addWidget(buttons);
    auto save = buttons->button(QDialogButtonBox::Save);
    save->setProperty("primary",true);
    for (auto it=m_Commands.begin();it!=m_Commands.end();++it)
        new QTreeWidgetItem(list,{it.key(),it.value()->shortcut().toString(QKeySequence::NativeText)});
    auto check = [&] {
        QString conflict;
        QMap<QString,QString> used, prefixes;
        for (int i=0; i<list->topLevelItemCount(); ++i) {
            auto row = list->topLevelItem(i);
            auto key = row->text(1);
            if (key.isEmpty()) continue;
            auto first = key.section(", ",0,0);
            if (used.contains(key) || used.contains(first) || prefixes.contains(key)) {
                conflict = tr("%1 conflicts with %2. Clear or change one binding.").arg(row->text(0),used.value(first,used.value(key,prefixes.value(key))));
                break;
            }
            used.insert(key,row->text(0));
            if (first!=key) prefixes.insert(first,row->text(0));
        }
        hint->setText(conflict.isEmpty() ? tr("Select a command and press its new key combination. Clear the field to unbind it.") : conflict);
        save->setEnabled(conflict.isEmpty());
    };
    connect(list,&QTreeWidget::currentItemChanged,&dialog,[&](QTreeWidgetItem *item) {
        if (!item) return;
        QSignalBlocker guard(edit);
        edit->setKeySequence(QKeySequence::fromString(item->text(1),QKeySequence::NativeText));
    });
    connect(edit,&QKeySequenceEdit::keySequenceChanged,&dialog,[&](const QKeySequence &seq) {
        if (auto item = list->currentItem()) item->setText(1,seq.toString(QKeySequence::NativeText));
        check();
    });
    connect(reset,&QPushButton::clicked,&dialog,[&] {
        if (auto item = list->currentItem()) edit->setKeySequence(QKeySequence(m_Commands.value(item->text(0))->property("defaultKey").toString()));
    });
    connect(filter,&QLineEdit::textChanged,&dialog,[&](const QString &text) {
        QTreeWidgetItem *first = nullptr;
        for (int i=0; i<list->topLevelItemCount(); ++i) {
            auto item = list->topLevelItem(i);
            item->setHidden(!(item->text(0)+" "+item->text(1)).contains(text,Qt::CaseInsensitive));
            if (!item->isHidden() && !first) first=item;
        }
        list->setCurrentItem(first);
        edit->setEnabled(first);
    });
    list->setCurrentItem(list->topLevelItem(0));
    auto options = new QListWidget;
    pages->addTab(options,Studio::icon("settings"),tr("Toolbar and status bar"));
    const auto hidden = QSettings().value("hidden_controls").toStringList();
    auto add = [&](const QString &group, const QString &key, const QStringList &items) {
        auto header = new QListWidgetItem(group,options);
        auto font = header->font(); font.setBold(true); header->setFont(font);
        header->setFlags(Qt::ItemIsEnabled);
        for (auto name : items) {
            auto item = new QListWidgetItem(name,options);
            item->setData(Qt::UserRole,key+name);
            item->setCheckState(hidden.contains(key+name) ? Qt::Unchecked : Qt::Checked);
        }
    };
    add(tr("Main toolbar"),"top/",m_ToolItems.keys());
    add(tr("Status bar"),"bottom/",m_StatusItems.keys());
    connect(buttons->button(QDialogButtonBox::RestoreDefaults),&QPushButton::clicked,&dialog,[&] {
        for (int i=0; i<list->topLevelItemCount(); ++i) {
            auto item = list->topLevelItem(i);
            item->setText(1,QKeySequence(m_Commands.value(item->text(0))->property("defaultKey").toString()).toString(QKeySequence::NativeText));
        }
        for (int i=0;i<options->count();++i) if (options->item(i)->data(Qt::UserRole).isValid()) options->item(i)->setCheckState(Qt::Checked);
        list->setCurrentItem(nullptr);
        filter->clear();
        list->setCurrentItem(list->topLevelItem(0));
        check();
    });
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    check();
    if (dialog.exec()!=QDialog::Accepted) return;
    QVariantMap keys;
    for (int i=0; i<list->topLevelItemCount(); ++i) {
        auto row = list->topLevelItem(i);
        auto key = QKeySequence::fromString(row->text(1),QKeySequence::NativeText).toString(QKeySequence::PortableText);
        if (m_Commands.value(row->text(0))->property("defaultKey").toString()!=key) keys[row->text(0)] = key;
    }
    QStringList disabled;
    for (int i=0; i<options->count(); ++i) {
        auto item = options->item(i);
        if (item->data(Qt::UserRole).isValid() && item->checkState()==Qt::Unchecked) disabled << item->data(Qt::UserRole).toString();
    }
    QSettings settings;
    settings.setValue("custom_keys",keys);
    settings.setValue("hidden_controls",disabled);
    applyCustomization();
}

void MainWindow::quickSwitch()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Quick switcher"));
    auto layout = Studio::dialogLayout(&dialog);
    auto list = new QListWidget;
    layout->addWidget(list);
    dialog.resize(540,410);
    QList<QPointer<QWidget>> targets;
    auto add = [&](QWidget *widget) {
        if (!widget || targets.contains(widget)) return;
        int i = m_TabEditors->indexOf(widget);
        auto dock = qobject_cast<QDockWidget *>(widget);
        if (dock) new QListWidgetItem(dock->toggleViewAction()->icon(),dock->windowTitle(),list);
        else {
            auto item = new QListWidgetItem(m_TabEditors->tabIcon(i),m_TabEditors->tabText(i),list);
            item->setToolTip(m_TabEditors->tabToolTip(i).toHtmlEscaped());
        }
        targets << widget;
    };
    add(m_TabEditors->currentWidget());
    for (auto file : std::as_const(m_RecentTabs)) add(findTabWidget(file));
    for (int i=0; i<m_TabEditors->count(); ++i) add(m_TabEditors->widget(i));
    for (auto panel : findChildren<QDockWidget *>()) add(panel);
    if (targets.isEmpty()) return;
    list->setCurrentRow(m_TabEditors->count()>1 ? 1 : 0);
    auto next = new QShortcut(QKeySequence(Qt::CTRL|Qt::Key_Tab),&dialog);
    connect(next,&QShortcut::activated,list,[list] {list->setCurrentRow((list->currentRow()+1)%list->count());});
    connect(list,&QListWidget::itemActivated,&dialog,&QDialog::accept);
    if (dialog.exec()!=QDialog::Accepted || list->currentRow()<0) return;
    const auto w = targets.value(list->currentRow());
    if (!w) return;
    if (auto dock = qobject_cast<QDockWidget *>(w.data())) {
        dock->show();
        dock->raise();
        if (dock->widget()) dock->widget()->setFocus();
    } else if (m_TabEditors->indexOf(w) >= 0) {
        m_TabEditors->setCurrentWidget(w);
        w->setFocus();
    }
}
