#include "mainwindow.h"
#include "applicationproject.h"
#include "resourcepreview.h"
#include "findinfilesdialog.h"
#include "sourcecodeedit.h"
#include "studio.h"
#include <QtWidgets>
#include <QtConcurrent/QtConcurrentRun>

namespace {
using namespace Application;

QStringList placeholders(QString text)
{
    static const QRegularExpression format(R"(%(?:\d+\$)?[-#+ 0,(]*\d*(?:\.\d+)?[a-zA-Z])");
    text.remove("%%");
    QStringList result;
    for (auto i = format.globalMatch(text); i.hasNext();) result << i.next().captured();
    result.sort();
    return result;
}

class Grid final : public QAbstractTableModel {
public:
    const Project &project;
    QString type;
    QStringList keys, configs{""};
    QMap<QString,QMap<QString,int>> ids;
    QMap<QPair<QString,QString>,QString> edits;
    QMap<QString,QString> colors;
    std::function<void()> changed;
    Grid(const Project &p, QString type, QObject *parent) : QAbstractTableModel(parent), project(p), type(type) {
        QSet<QString> variants;
        for (int i=0; i<p.values.size(); ++i) {
            const auto &v = p.values.at(i);
            if (v.type!=type) continue;
            ids[v.key][v.qualifier] = i;
            if (!v.qualifier.isEmpty()) variants.insert(v.qualifier);
            else if (type=="color") colors["@color/"+v.key] = v.text;
        }
        keys = ids.keys();
        configs += variants.values();
        configs.sort();
    }
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : keys.size(); }
    int columnCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : configs.size()+1; }
    QVariant headerData(int i,Qt::Orientation orientation,int role) const override {
        if (role!=Qt::DisplayRole || orientation!=Qt::Horizontal) return {};
        return i==0 ? tr("Name") : i==1 ? tr("Default") : configs.at(i-1);
    }
    int id(const QModelIndex &i) const {
        return ids.value(keys.at(i.row())).value(configs.value(i.column()-1),-1);
    }
    QPair<QString,QString> key(const QModelIndex &i) const { return {keys.at(i.row()),configs.value(i.column()-1)}; }
    QString value(const QModelIndex &i) const {
        auto it = edits.constFind(key(i));
        if (it!=edits.cend()) return it.value();
        const int n = id(i);
        return n<0 ? QString() : project.values.at(n).text;
    }
    Qt::ItemFlags flags(const QModelIndex &i) const override {
        auto f = QAbstractTableModel::flags(i);
        if (!i.isValid() || !i.column()) return f;
        const int n = id(i);
        const int base = id(index(i.row(),1));
        if (n>=0 ? project.values.at(n).editable :
                type=="string" && base>=0 && project.values.at(base).editable) f |= Qt::ItemIsEditable;
        return f;
    }
    QString issue(const QModelIndex &i) const {
        if (!i.column()) return {};
        if (id(i)<0 && !edits.contains(key(i))) return tr("Missing");
        if (i.column()>1 && type=="string" && placeholders(value(i))!=placeholders(value(index(i.row(),1))))
            return tr("Check format placeholders");
        return {};
    }
    QVariant data(const QModelIndex &i,int role) const override {
        if (!i.isValid()) return {};
        if (!i.column()) return role==Qt::DisplayRole ? QVariant(keys.at(i.row())) : QVariant();
        if (role==Qt::DisplayRole && id(i)<0 && !edits.contains(key(i))) return QStringLiteral("—");
        if (role==Qt::EditRole || role==Qt::DisplayRole) return value(i);
        if (role==Qt::ToolTipRole) return (issue(i)+"\n"+value(i)).trimmed().toHtmlEscaped();
        if (role==Qt::ForegroundRole && !issue(i).isEmpty()) return Studio::error();
        if (role==Qt::FontRole && edits.contains(key(i))) { auto font = qApp->font(); font.setBold(true); return font; }
        if (role==Qt::DecorationRole && type=="color") {
            const auto color = ResourcePreview::color(value(i),colors);
            if (color.isValid()) return color;
        }
        return {};
    }
    bool setData(const QModelIndex &i,const QVariant &v,int role = Qt::EditRole) override {
        if (role!=Qt::EditRole || !flags(i).testFlag(Qt::ItemIsEditable)) return false;
        int n = id(i);
        if (n<0 ? v.toString().isEmpty() : project.values.at(n).text==v.toString()) edits.remove(key(i));
        else edits.insert(key(i),v.toString());
        if (type=="color" && i.column()==1) {
            colors["@color/"+key(i).first] = value(i);
            emit dataChanged(index(0,1),index(rowCount()-1,columnCount()-1),{Qt::DecorationRole});
        }
        emit dataChanged(index(i.row(),1),index(i.row(),configs.size()));
        if (changed) changed();
        return true;
    }
    void collect(Edits &out) const {
        for (auto it=edits.cbegin(); it!=edits.cend(); ++it) {
            int n = ids.value(it.key().first).value(it.key().second,-1);
            if (n>=0) out.values[n] = it.value();
            else out.translationsToAdd[it.key().second][it.key().first] = it.value();
        }
    }
};

struct Usage {
    QHash<QString,QStringList> hits;
    bool incomplete = false;
};

Usage references(const QString &root)
{
    Usage usage;
    QHash<QString,QString> identifiers;
    QByteArray bytes;
    QString error;
    if (read(root,"res/values/public.xml",bytes,error)) {
        QXmlStreamReader xml(bytes);
        while (!xml.atEnd()) {
            xml.readNext();
            if (!xml.isStartElement() || xml.name()!=u"public") continue;
            const auto attrs = xml.attributes();
            identifiers.insert(attrs.value("id").toString().toLower(),
                "@"+attrs.value("type").toString()+"/"+attrs.value("name").toString());
        }
    }
    QRegularExpression ref(R"(@[\w]+/[\w.]+|0x[0-9A-Fa-f]{8}\b|R\$(\w+);->([\w.]+))");
    QDirIterator files(root, {"*.xml","*.smali"},QDir::Files|QDir::NoSymLinks,QDirIterator::Subdirectories);
    int count = 0;
    while (files.hasNext()) {
        auto path = QDir(root).relativeFilePath(files.next());
        if (!(path.startsWith("res/") || path.startsWith("smali") || path=="AndroidManifest.xml")) continue;
        if (path.startsWith("build/") || path.startsWith("original/") || path.endsWith("/public.xml")) continue;
        if (!read(root,path,bytes,error)) { usage.incomplete=true; continue; }
        auto lines = QString::fromUtf8(bytes).split('\n');
        for (int line=0; line<lines.size(); ++line) {
            for (auto it = ref.globalMatch(lines[line]); it.hasNext();) {
                auto m = it.next();
                auto key = m.captured();
                if (key.startsWith("0x")) key = identifiers.value(key.toLower());
                else if (key.startsWith("R$")) key = "@"+m.captured(1)+"/"+m.captured(2);
                if (key.isEmpty()) continue;
                if (++count > 250000) { usage.incomplete=true; return usage; }
                usage.hits[key] << path+":"+QString::number(line+1);
            }
        }
    }
    return usage;
}

QPushButton *tool(QBoxLayout *row,const QString &name,const QString &text)
{
    auto button = new QPushButton(Studio::icon(name),text);
    button->setAutoDefault(false);
    row->addWidget(button);
    return button;
}
}

void MainWindow::resourcesWindow()
{
    using namespace Application;
    auto root = activeProjectFolder();
    if (root.isEmpty() || !QDir(root+"/res").exists() || m_Task) {
        QMessageBox::information(this,tr("Resource manager"),tr("Select a decoded project with resources and finish any running task."));
        return;
    }
    for (int i=0; i<m_TabEditors->count(); ++i) {
        if (!tabModified(m_TabEditors->widget(i)) || projectForFile(m_TabEditors->tabToolTip(i))!=root) continue;
        if (QMessageBox::question(this,tr("Resource manager"),tr("Save %1 before reading project resources?").arg(m_TabEditors->tabText(i)),
                QMessageBox::Save|QMessageBox::Cancel)!=QMessageBox::Save || !saveTab(i)) return;
    }
    Application::Project p;
    QString error;
    if (ToolTask::run(this,tr("Reading resources…"),[&](const ToolTask::Progress &) {return load(root,p,error);})!=ToolTask::Succeeded) {
        if (!error.isEmpty()) QMessageBox::warning(this,tr("Resources"),error);
        return;
    }
    root = p.root;
    QDialog dialog(this);
    dialog.setObjectName("ResourceManager");
    dialog.setWindowTitle(tr("Resource manager · %1").arg(p.id));
    dialog.resize(1020,670);
    auto layout = Studio::dialogLayout(&dialog);
    auto top = new QHBoxLayout;
    layout->addLayout(top);
    auto filter = new QLineEdit;
    filter->setPlaceholderText(tr("Filter resource names, values or paths"));
    filter->setClearButtonEnabled(true);
    filter->addAction(Studio::icon("search"),QLineEdit::LeadingPosition);
    top->addWidget(filter,1);
    auto missing = new QCheckBox(tr("Translation issues"));
    auto unused = new QCheckBox(tr("No references"));
    unused->setToolTip(tr("Heuristic only. Dynamic resource lookups may be missed."));
    unused->setEnabled(false);
    top->addWidget(missing);
    top->addWidget(unused);
    auto tabs = new QTabWidget;
    tabs->setObjectName("InspectorTabs");
    layout->addWidget(tabs,1);
    QList<Grid *> grids;
    QList<QTableView *> tables;
    for (QString type : {"string","color"}) {
        auto table = new QTableView;
        auto grid = new Grid(p,type,table);
        table->setModel(grid);
        table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft|Qt::AlignVCenter);
        table->setSelectionMode(QAbstractItemView::ExtendedSelection);
        table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        table->verticalHeader()->hide();
        table->horizontalHeader()->setDefaultSectionSize(220);
        table->horizontalHeader()->setStretchLastSection(true);
        table->setShowGrid(false);
        tabs->addTab(table,Studio::icon(type=="color" ? "palette":"description"),type=="color" ? tr("Colors") : tr("Strings"));
        grids << grid;
        tables << table;
    }
    auto gallery = new QSplitter;
    tabs->addTab(gallery,Studio::icon("image"),tr("Drawables, layouts and fonts"));
    auto files = new QListWidget;
    gallery->addWidget(files);
    files->setViewMode(QListView::IconMode);
    files->setMovement(QListView::Static);
    files->setResizeMode(QListView::Adjust);
    files->setGridSize({154,118});
    files->setIconSize({70,70});
    files->setWordWrap(true);
    files->setSelectionMode(QAbstractItemView::ExtendedSelection);
    auto side = new QWidget;
    gallery->addWidget(side);
    auto previewBox = new QVBoxLayout(side);
    auto sample = new QLineEdit(tr("The quick brown fox 0123456789"));
    previewBox->addWidget(sample);
    auto preview = new QLabel;
    preview->setAlignment(Qt::AlignCenter);
    preview->setTextFormat(Qt::PlainText);
    preview->setWordWrap(true);
    preview->setMinimumWidth(180);
    preview->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
    previewBox->addWidget(preview,1);
    gallery->setSizes({560,360});
    auto sampleText = [&]{ preview->setText(sample->text()); };
    connect(sample,&QLineEdit::textChanged,&dialog,sampleText);
    sample->hide();
    auto values = grids.last()->colors;
    for (auto &v : p.values) if (v.qualifier.isEmpty() && v.type=="string") values["@string/"+v.key] = v.text;
    QMap<QString,QString> assets;
    for (auto it=p.images.cbegin();it!=p.images.cend();++it) for (const auto &path : it.value()) assets[path]=it.key();
    for (const auto &dir : QDir(root+"/res").entryList({"layout*","font*"},QDir::Dirs|QDir::NoSymLinks))
        for (const auto &name : QDir(root+"/res/"+dir).entryList(QDir::Files|QDir::NoSymLinks))
            assets["res/"+dir+"/"+name] = "@"+dir.section('-',0,0)+"/"+QFileInfo(name).baseName();
    for (auto it=assets.cbegin();it!=assets.cend();++it) {
        auto item = new QListWidgetItem(Studio::fileIcon(QFileInfo(it.key())),it.value().section('/',1)+"\n"+it.key().section('/',1,1),files);
        item->setData(Qt::UserRole,it.key());
        item->setToolTip(it.key().toHtmlEscaped());
    }
    auto thumbnails = new QFutureWatcher<QImage>(&dialog);
    int next = 0;
    auto advance = [&] {
        if (next>=files->count()) return;
        auto file = files->item(next++)->data(Qt::UserRole).toString();
        thumbnails->setFuture(QtConcurrent::run([root,file,values] {
            QByteArray bytes;
            QString reason;
            if (read(root,file,bytes,reason)) return ResourcePreview::render(bytes,values,70);
            return QImage();
        }));
    };
    connect(thumbnails,&QFutureWatcherBase::finished,&dialog,[&] {
        auto image = thumbnails->result();
        if (!image.isNull()) files->item(next-1)->setIcon(QIcon(QPixmap::fromImage(image)));
        advance();
    });
    if (files->count()) advance();
    auto foot = new QHBoxLayout;
    layout->addLayout(foot);
    auto source = tool(foot,"code",tr("Source"));
    auto uses = tool(foot,"search",tr("Uses"));
    auto pick = tool(foot,"palette",tr("Pick color…"));
    foot->addStretch();
    auto import = tool(foot,"upload",tr("Import…"));
    auto exportButton = tool(foot,"download",tr("Export…"));
    auto applyButton = tool(foot,"check",tr("Apply"));
    applyButton->setProperty("primary",true);
    auto cancel = tool(foot,"close",tr("Close"));
    auto hint = new QLabel;
    hint->setWordWrap(true);
    hint->setProperty("secondary",true);
    layout->addWidget(hint);
    auto usageJob = new QFutureWatcher<Usage>(&dialog);
    Usage usage;
    QString path, ref;
    int line = 1, font = -1;
    QMap<QString,QImage> replacements;
    auto selection = [&] {
        int page = tabs->currentIndex();
        path.clear(); ref.clear(); line=1;
        import->setToolTip(page==2 ? tr("Import raster replacements from a folder containing res/") : tr("Import edited JSON for this table"));
        exportButton->setToolTip(page==2 ? tr("Export selected files, keeping resource folders") : tr("Export visible rows as JSON"));
        pick->setVisible(page==1);
        missing->setVisible(page==0);
        if (page<2) {
            auto grid = grids.at(page);
            auto i = tables.at(page)->currentIndex();
            if (i.isValid()) {
                ref = "@"+grid->type+"/"+grid->key(i).first;
                const int n = grid->id(i);
                if (n>=0) { path=p.values[n].path; line=p.values[n].line; }
                pick->setEnabled(i.flags().testFlag(Qt::ItemIsEditable));
            } else pick->setEnabled(false);
        } else if (files->currentItem()) {
            path = files->currentItem()->data(Qt::UserRole).toString();
            ref = assets.value(path);
            QByteArray bytes;
            preview->clear();
            sample->hide();
            preview->setFont(dialog.font());
            if (font>=0) { QFontDatabase::removeApplicationFont(font); font=-1; }
            if (read(root,path,bytes,error)) {
                if (path.startsWith("res/font") && !path.endsWith(".xml")) {
                    font = QFontDatabase::addApplicationFontFromData(bytes);
                    if (font>=0) {
                        sample->show();
                        preview->setFont(QFont(QFontDatabase::applicationFontFamilies(font).value(0),21));
                        sampleText();
                    }
                } else {
                    auto image = replacements.value(path);
                    if (image.isNull()) image = ResourcePreview::render(bytes,values);
                    if (image.isNull()) preview->setText(tr("Preview unavailable. Open source to inspect this file."));
                    else preview->setPixmap(QPixmap::fromImage(image.scaled(320,320,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
                }
            }
        }
        source->setEnabled(!path.isEmpty());
        uses->setEnabled(!ref.isEmpty() && !usage.hits.value(ref).isEmpty());
        auto count = grids[0]->edits.size()+grids[1]->edits.size()+replacements.size();
        applyButton->setEnabled(count>0);
        hint->setText(tr("%1 pending · %2 · %3").arg(count)
            .arg(usageJob->isFinished() ? tr("%1 references%2").arg(usage.hits.value(ref).size()).arg(usage.incomplete ? tr(" (partial)") : "") : tr("Indexing uses…"),
                 page==0 ? tr("Double-click to edit. Dashes mark missing values. Check red cells for format issues.") :
                 page==1 ? tr("Double-click to edit a color or reference.") : tr("Layout and vector previews are approximate. Select multiple files to export.")));
    };
    auto refresh = [&] {
        const auto text = filter->text().trimmed();
        auto match = [&](const QString &ref) { return !unused->isChecked() || !usage.hits.contains(ref); };
        for (int t=0; t<2; ++t) {
            auto grid = grids[t];
            for (int i=0; i<grid->keys.size(); ++i) {
                bool found = grid->keys[i].contains(text,Qt::CaseInsensitive);
                bool issues = t || !missing->isChecked();
                for (int c=1; c<grid->columnCount() && (!issues || !found); ++c) {
                    auto idx = grid->index(i,c);
                    if (!found) found = grid->value(idx).contains(text,Qt::CaseInsensitive);
                    if (!issues) issues = !grid->issue(idx).isEmpty();
                }
                tables[t]->setRowHidden(i,!found || !issues || !match("@"+grid->type+"/"+grid->keys[i]));
            }
        }
        for (int i=0; i<files->count(); ++i) {
            auto item = files->item(i);
            auto name = item->data(Qt::UserRole).toString();
            item->setHidden(!name.contains(text,Qt::CaseInsensitive) || !match(assets.value(name)));
        }
        selection();
    };
    QTimer debounce;
    debounce.setSingleShot(true);
    connect(&debounce,&QTimer::timeout,&dialog,refresh);
    connect(filter,&QLineEdit::textChanged,&dialog,[&]{ debounce.start(180); });
    connect(missing,&QCheckBox::toggled,&dialog,refresh);
    connect(unused,&QCheckBox::toggled,&dialog,refresh);
    connect(usageJob,&QFutureWatcherBase::finished,&dialog,[&] {
        usage = usageJob->result();
        unused->setEnabled(true);
        selection();
    });
    usageJob->setFuture(QtConcurrent::run([root] {return references(root);}));
    for (auto table : tables) connect(table->selectionModel(),&QItemSelectionModel::currentChanged,&dialog,selection);
    for (auto grid : grids) grid->changed = selection;
    connect(tabs,&QTabWidget::currentChanged,&dialog,selection);
    connect(files,&QListWidget::currentItemChanged,&dialog,selection);
    connect(pick,&QPushButton::clicked,&dialog,[&] {
        auto index = tables.last()->currentIndex();
        if (!index.isValid()) return;
        auto color = QColorDialog::getColor(index.data(Qt::DecorationRole).value<QColor>(),&dialog,tr("Choose color"),QColorDialog::ShowAlphaChannel);
        if (color.isValid()) grids.last()->setData(index,color.name(color.alpha()==255 ? QColor::HexRgb : QColor::HexArgb));
    });
    auto warn = [&](QString reason) { QMessageBox::warning(&dialog,tr("Resources"),reason); };
    connect(exportButton,&QPushButton::clicked,&dialog,[&] {
        if (tabs->currentIndex()==2) {
            auto selected = files->selectedItems();
            if (selected.isEmpty()) return warn(tr("Select files in the gallery first."));
            auto dir = QFileDialog::getExistingDirectory(&dialog,tr("Export preserving resource folders"));
            if (dir.isEmpty()) return;
            dir = QFileInfo(dir).canonicalFilePath();
            int count = 0;
            for (auto item : selected) {
                auto file = item->data(Qt::UserRole).toString();
                if (!safePath(root,file) || !safePath(dir,file) || !QDir(dir).mkpath(QFileInfo(file).path())) continue;
                if (QFile::copy(root+"/"+file,dir+"/"+file)) ++count;
            }
            hint->setText(tr("Exported %1 of %2 files. Existing files are skipped.").arg(count).arg(selected.size()));
            return;
        }
        auto g = grids[tabs->currentIndex()];
        auto file = QFileDialog::getSaveFileName(&dialog,tr("Export visible values"),g->type+".json","JSON (*.json)");
        if (file.isEmpty()) return;
        QJsonObject rows;
        for (int i=0; i<g->rowCount(); ++i) {
            if (tables[tabs->currentIndex()]->isRowHidden(i)) continue;
            QJsonObject row;
            for (int j=1; j<g->columnCount(); ++j) {
                auto idx = g->index(i,j);
                if (g->id(idx)>=0 || g->edits.contains(g->key(idx))) row[g->configs[j-1]]=g->value(idx);
            }
            rows[g->keys[i]]=row;
        }
        auto bytes = QJsonDocument(QJsonObject{{"type",g->type},{"values",rows}}).toJson();
        QSaveFile output(file);
        if (!output.open(QFile::WriteOnly) || output.write(bytes)!=bytes.size() || !output.commit()) warn(output.errorString());
    });
    connect(import,&QPushButton::clicked,&dialog,[&] {
        if (tabs->currentIndex()==2) {
            auto folder = QFileDialog::getExistingDirectory(&dialog,tr("Select a folder containing res/drawable or res/mipmap variants"));
            if (folder.isEmpty()) return;
            folder = QFileInfo(folder).canonicalFilePath();
            auto batch = replacements;
            for (auto it=assets.cbegin(); it!=assets.cend(); ++it) {
                auto file = it.key();
                if (!p.images.contains(it.value()) || !safePath(folder,file) || file.endsWith(".xml") || file.endsWith(".9.png")) continue;
                if (!QFileInfo(folder+"/"+file).isFile()) continue;
                auto image = readImage(folder+"/"+file,error);
                if (image.isNull()) return warn(error);
                batch.insert(file,image);
            }
            if (batch.isEmpty()) return warn(tr("No matching raster files found. Keep the exported folder structure."));
            replacements = batch;
        } else {
            auto g = grids[tabs->currentIndex()];
            auto name = QFileDialog::getOpenFileName(&dialog,tr("Import values"),{},"JSON (*.json)");
            if (name.isEmpty()) return;
            QFile file(name);
            if (!file.open(QIODevice::ReadOnly) || file.size()>16777216) return warn(tr("Cannot read JSON up to 16 MiB."));
            auto object = QJsonDocument::fromJson(file.readAll()).object();
            auto rows = object["values"].toObject();
            if (object["type"].toString()!=g->type || rows.isEmpty()) return warn(tr("Use a JSON export for this resource type."));
            QList<QPair<QModelIndex,QString>> changes;
            QHash<QString,int> indices;
            for (int i=0; i<g->keys.size(); ++i) indices.insert(g->keys[i],i);
            for (auto it=rows.begin();it!=rows.end();++it) {
                auto row = it.value().toObject();
                if (!indices.contains(it.key()) || row.isEmpty()) return warn(tr("Unknown or invalid resource %1").arg(it.key()));
                for (auto v=row.begin();v!=row.end();++v) {
                    auto idx = g->index(indices[it.key()],1+g->configs.indexOf(v.key()));
                    if (!idx.column() || !v.value().isString()) return warn(tr("Invalid value or configuration for %1").arg(it.key()));
                    if (g->value(idx)==v.value().toString()) continue;
                    if (!g->flags(idx).testFlag(Qt::ItemIsEditable)) return warn(tr("Edit %1 in XML source.").arg(it.key()));
                    changes << qMakePair(idx,v.value().toString());
                }
            }
            g->changed = {};
            for (const auto &pair : changes) g->setData(pair.first,pair.second);
            g->changed = selection;
        }
        refresh();
    });
    auto discard = [&] {
        return !applyButton->isEnabled() || QMessageBox::question(&dialog,tr("Pending changes"),
            tr("Discard pending resource edits?"),QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Cancel)==QMessageBox::Discard;
    };
    QString jump;
    connect(source,&QPushButton::clicked,&dialog,[&] { if (discard()) { jump = path; dialog.accept(); } });
    connect(uses,&QPushButton::clicked,&dialog,[&] {
        bool ok = false;
        auto target = QInputDialog::getItem(&dialog,tr("Resource references"),ref,usage.hits.value(ref),0,false,&ok);
        if (!ok || !discard()) return;
        jump = target.section(':',0,0);
        line = target.section(':',1).toInt();
        dialog.accept();
    });
    connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    connect(applyButton,&QPushButton::clicked,&dialog,[&] {
        Edits edits;
        for (auto grid : grids) grid->collect(edits);
        edits.replacements = replacements;
        Plan planData;
        if (!plan(p,edits,planData,error)) return warn(error);
        if (planData.changes.isEmpty()) return warn(tr("No changes to apply."));
        QMessageBox review(QMessageBox::Question,tr("Apply resources"),tr("Update %1 files? A backup will replace the previous application backup.").arg(planData.changes.size()),
                           QMessageBox::Save|QMessageBox::Cancel,&dialog);
        review.setDetailedText(planData.changes.keys().join("\n")+"\n"+planData.warnings.join("\n"));
        review.setDefaultButton(QMessageBox::Cancel);
        if (review.exec()!=QMessageBox::Save) return;
        if (ToolTask::run(&dialog,tr("Applying resources…"),[&](const ToolTask::Progress &){return apply({planData},error);},false)!=ToolTask::Succeeded)
            return warn(error);
        dialog.accept();
    });
    if (files->count()) files->setCurrentRow(0);
    selection();
    bool accepted;
    do { accepted = dialog.exec()==QDialog::Accepted; } while (!accepted && !discard());
    if (font>=0) QFontDatabase::removeApplicationFont(font);
    if (!accepted) return;
    if (!jump.isEmpty()) {
        auto file = root+"/"+jump;
        openFile(file);
        if (auto edit = qobject_cast<SourceCodeEdit *>(findTabWidget(file))) edit->gotoLine(line);
    } else {
        m_CheckAll = true;
        checkDisk();
        indexProjects();
        notifyUser(tr("Resource changes saved. Rebuild to update the APK."));
    }
}
