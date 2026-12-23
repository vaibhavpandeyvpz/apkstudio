#include "apkanalysis.h"
#include "apkbinary.h"
#include "resourcepreview.h"
#include <QPushButton>
#include <QMenu>
#include <QScrollBar>
#include <QTextBlock>
#include <QTreeWidget>
#include <QRegularExpression>
#include "themedsyntaxhighlighter.h"
#include "studio.h"

#include <QtConcurrent/QtConcurrentRun>
#include <QAbstractTableModel>
#include <QApplication>
#include <QComboBox>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStackedWidget>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QKeyEvent>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <QTreeView>
#include <QVBoxLayout>
#include <utility>

namespace ApkAnalysis {
namespace {
QString pc(int offset) { return QString("%1").arg(offset, 4, 16, QChar('0')); }
QString className(QString type) { return type.mid(1, type.size()-2).replace('/', '.'); }

QLabel *label(const QString &text = {})
{
    auto view = new QLabel(text);
    view->setTextFormat(Qt::PlainText);
    view->setTextInteractionFlags(Qt::TextSelectableByMouse);
    view->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    return view;
}

QPlainTextEdit *source(const QString &name, const QString &language = {})
{
    auto text = new QPlainTextEdit;
    text->setReadOnly(true);
    text->setFont(Studio::editorFont());
    text->setLineWrapMode(QPlainTextEdit::NoWrap);
    text->setAccessibleName(name);
    text->setObjectName(name);
    if (!language.isEmpty())
        new ThemedSyntaxHighlighter(ThemedSyntaxHighlighter::theme(Studio::dark() ? "dark" : "light"),
                                    ThemedSyntaxHighlighter::definitions(language), text->document());
    return text;
}

QLineEdit *search(const QString &name)
{
    auto box = new QLineEdit;
    box->setAccessibleName(name);
    box->setPlaceholderText(name);
    box->setClearButtonEnabled(true);
    box->addAction(Studio::icon("search"), QLineEdit::LeadingPosition);
    return box;
}

QVBoxLayout *page(QWidget *widget, int margin = 8)
{
    auto layout = new QVBoxLayout(widget);
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->setSpacing(6);
    return layout;
}

// The table stores row numbers only. Strings, resources and class lists
// can each contain hundreds of thousands of entries in a single APK.
class Rows final : public QAbstractTableModel {
public:
    using Cell = std::function<QString(int, int)>;
    explicit Rows(const QStringList &headers, QObject *parent) : QAbstractTableModel(parent), headers(headers) {}
    int rowCount(const QModelIndex &p = {}) const override { return p.isValid() ? 0 : rows.size(); }
    int columnCount(const QModelIndex & = {}) const override { return headers.size(); }
    QVariant headerData(int i, Qt::Orientation orientation, int role) const override {
        return orientation == Qt::Horizontal && role == Qt::DisplayRole ? headers.value(i) : QVariant();
    }
    QVariant data(const QModelIndex &idx, int role) const override {
        if (!idx.isValid() || !cell || idx.row() >= rows.size() || idx.column() >= headers.size()
            || (role != Qt::DisplayRole && role != Qt::ToolTipRole)) return {};
        auto text = cell(rows.at(idx.row()), idx.column()).left(1024);
        if (idx.column() == stringColumn) {
            // Only escape the visible preview. Filtering and copying use the original string.
            static const QRegularExpression controls(R"([\x00-\x1f])");
            if (text.trimmed().isEmpty() || text.contains(controls)) {
                auto json = QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact);
                text = QString::fromUtf8(json.mid(1, json.size()-2));
            }
        }
        if (role == Qt::ToolTipRole) return text.toHtmlEscaped();
        return text.replace('\n', " ↵ ").replace('\r', ' ');
    }
    void reset(int n, Cell read, const QString &query = {}) {
        beginResetModel();
        cell = read;
        count = n;
        populate(query);
        endResetModel();
    }
    void filter(const QString &query) {
        beginResetModel();
        populate(query);
        endResetModel();
    }
    QList<int> rows;
    int stringColumn = -1;
    Cell cell;
private:
    void populate(const QString &search) {
        const auto q = search.trimmed();
        rows.clear();
        for (int i = 0; i < count; ++i) {
            if (q.isEmpty()) { rows << i; continue; }
            for (int j = 0; j < headers.size(); ++j) {
                if (cell(i,j).contains(q, Qt::CaseInsensitive)) { rows << i; break; }
            }
        }
    }
    int count = 0;
    QStringList headers;
};

class List final : public QTreeView {
public:
    Rows *items;
    std::function<void(int)> selected;
    std::function<void()> lost;
    explicit List(const QStringList &headers, const QString &name) {
        setObjectName(name);
        setAccessibleName(name);
        items = new Rows(headers, this);
        setModel(items);
        setRootIsDecorated(false);
        setUniformRowHeights(true);
        setVerticalScrollMode(ScrollPerPixel);
        header()->setStretchLastSection(true);
        connect(selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex &idx) {
            if (selected && idx.isValid() && idx.row() < items->rows.size()) selected(items->rows.at(idx.row()));
        });
    }
    // The built-in item view shortcut copies DisplayRole, which can be escaped or elided.
    bool event(QEvent *event) override {
        if (event->type() == QEvent::ShortcutOverride &&
            static_cast<QKeyEvent *>(event)->matches(QKeySequence::Copy)) {
            event->accept();
            return true;
        }
        return QTreeView::event(event);
    }
    void keyPressEvent(QKeyEvent *event) override {
        if (!event->matches(QKeySequence::Copy)) return QTreeView::keyPressEvent(event);
        event->accept();
        const auto index = currentIndex();
        if (index.isValid() && row() >= 0) Studio::copyText(this, items->cell(row(), index.column()));
    }
    int row() const { return items->rows.value(currentIndex().row(), -1); }
    void pick(int index) {
        auto idx = items->index(items->rows.indexOf(index), 0);
        setCurrentIndex(idx);
        if (idx.isValid()) scrollTo(idx);
    }
    void clear() { items->reset(0, {}); }
    void bind(QLineEdit *query) {
        auto timer = new QTimer(this);
        timer->setInterval(160);
        timer->setSingleShot(true);
        connect(query, &QLineEdit::textChanged, timer, [timer] { timer->start(); });
        connect(timer, &QTimer::timeout, this, [this, query] {
            int previous = row();
            items->filter(query->text());
            if (previous >= 0 && items->rows.contains(previous)) {
                QSignalBlocker block(selectionModel());
                pick(previous);
            } else if (previous >= 0 && lost) lost();
        });
    }
};

class Pages final : public QObject, public Inspector {
    QTabWidget *tabs, *detail;
    QWidget *xmlPage, *resourcePage, *codePage, *stringsPage, *signingPage;
    QComboBox *files, *dexFiles, *stringFiles;
    QPlainTextEdit *xml, *instructions, *java, *stringText;
    List *values, *classes, *members, *strings, *uses, *certificates;
    QLabel *summary, *stringStatus, *resourceStatus, *signature;
    QLineEdit *classFilter, *stringFilter, *resourceFilter;
    QString path;
    QSharedPointer<const Resources> res;
    QSharedPointer<const Dex> data;
    int method = -1, generation = 0, xmlRequest = 0, dexRequest = 0, javaRequest = 0;
    QString selectedDex;
    QVariantMap resourceState, archiveState;
    Code decoded;
    bool javaStarted = false;

    template<class Work, class Done> void async(Work work, Done done) {
        using T = decltype(work());
        auto watcher = new QFutureWatcher<T>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, done, revision = generation] {
            watcher->deleteLater();
            if (generation == revision && !watcher->isCanceled() && watcher->future().resultCount()) done(watcher->result());
        });
        watcher->setFuture(QtConcurrent::run(work));
    }

    QWidget *add(const QString &icon, const QString &title) {
        auto widget = new QWidget;
        tabs->addTab(widget, Studio::icon(icon), title);
        return widget;
    }

    QTreeWidget *archive;
    QLabel *preview, *findStatus;
    List *hits;
    QLineEdit *query, *archiveFilter;
    QWidget *archivePage;
    QLabel *archiveHint;
    int previewRequest = 0;
    QVariantMap pending;
    struct Hit { QString kind, entry, text; int row; };
    QList<Hit> matches;
    QString pendingQuery;
    std::shared_ptr<std::atomic_bool> cancelled;

    void previewEntry(const QString &entry) {
        const int request = ++previewRequest;
        preview->setText(tr("Reading…"));
        async([entry, file = path, resources = res] {
            QMap<QString,QString> values;
            if (resources && entry.endsWith(".xml")) for (const auto &r : resources->rows) {
                if (r.config.isEmpty() || r.config == "default") {
                    values["@" + r.type + "/" + r.name] = r.value;
                    values["@" + hexId(r.id)] = r.value;
                }
            }
            QImage result;
            auto c = ResourcePreview::color(entry,values);
            if (entry.startsWith('#') && c.isValid()) {
                result = QImage(180,90,QImage::Format_ARGB32);
                result.fill(c);
            } else if (entry.endsWith(".xml")) {
                QString error;
                result = ResourcePreview::render(xmlFile(file,entry,error).toUtf8(),values);
            } else if (entry.contains(QRegularExpression("\\.(png|webp|gif|jpe?g|bmp)$",QRegularExpression::CaseInsensitiveOption))) {
                try {
                    QZipReader zip(file);
                    result = ResourcePreview::render(readEntry(zip,entry,12*1024*1024),values);
                } catch (const QString &) {}
            }
            return result;
        }, [this,request,entry](const QImage &image) {
            if (request != previewRequest) return;
            if (image.isNull()) preview->setText(entry.left(300));
            else preview->setPixmap(QPixmap::fromImage(image));
        });
    }

    void openEntry(const QString &entry) {
        if (files->findText(entry) >= 0) {
            files->setCurrentText(entry);
            tabs->setCurrentWidget(xmlPage);
        } else if (dexFiles->findText(entry) >= 0) {
            dexFiles->setCurrentText(entry);
            tabs->setCurrentWidget(codePage);
        } else {
            tabs->setCurrentWidget(archivePage);
            previewEntry(entry);
        }
    }

    void archiveUi() {
        archivePage = add("folder",tr("Contents"));
        auto layout = page(archivePage);
        archiveFilter = search(tr("Filter files by path"));
        layout->addWidget(archiveFilter);
        auto split = new QSplitter;
        layout->addWidget(split,1);
        archive = new QTreeWidget;
        archive->setHeaderLabels({tr("Archive contents"),tr("Size")});
        archive->setUniformRowHeights(true);
        archive->header()->setStretchLastSection(false);
        archive->header()->setSectionResizeMode(0,QHeaderView::Stretch);
        split->addWidget(archive);
        preview = label(tr("Select an image or layout for a preview."));
        preview->setWordWrap(true);
        preview->setAlignment(Qt::AlignCenter);
        preview->setMinimumWidth(120);
        preview->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Ignored);
        split->addWidget(preview);
        split->setSizes({510,340});
        layout->addWidget(archiveHint = label(tr("Double-click XML or DEX to open it. Layout and vector previews are approximate.")));
        connect(archive,&QTreeWidget::currentItemChanged,this,[this](QTreeWidgetItem *item) {
            if (item) previewEntry(item->data(0,Qt::UserRole).toString());
        });
        connect(archive,&QTreeWidget::itemActivated,this,[this](QTreeWidgetItem *item) {
            if (item && !item->childCount()) openEntry(item->data(0,Qt::UserRole).toString());
        });
        connect(archiveFilter,&QLineEdit::textChanged,this,[this](const QString &text) {
            std::function<bool(QTreeWidgetItem *)> filter = [&](QTreeWidgetItem *item) {
                bool match = item->data(0,Qt::UserRole).toString().contains(text,Qt::CaseInsensitive);
                for (int i=0; i<item->childCount(); ++i) match |= filter(item->child(i));
                item->setHidden(!match);
                if (!text.isEmpty() && match) item->setExpanded(true);
                return match;
            };
            for (int i=0; i<archive->topLevelItemCount(); ++i) filter(archive->topLevelItem(i));
        });
    }

    void loadArchive(bool bundle) {
        archive->clear();
        archiveFilter->clear();
        preview->setText(tr("Select an image or layout for a preview."));
        async([file = path] {
            QZipReader zip(file);
            return zip.fileInfoList();
        },[this, bundle](const auto &entries) {
            if (bundle) {
                QStringList dex;
                bool config = false;
                for (const auto &entry : entries) {
                    if (!entry.isFile) continue;
                    if (entry.filePath == "BundleConfig.pb") config = true;
                    if (entry.filePath.contains("/dex/") && entry.filePath.endsWith(".dex")) dex << entry.filePath;
                }
                if (!config) {
                    preview->setText(tr("Cannot open this bundle. BundleConfig.pb is missing or the archive is unreadable."));
                    return;
                }
                setDexFiles(dex);
                dexFiles->setCurrentText(pending.value("dex").toString());
                const int tab = pending.value("tab", -1).toInt();
                if (tab >= 0 && tab < tabs->count() && tabs->isTabVisible(tab) && tabs->isTabEnabled(tab))
                    tabs->setCurrentIndex(tab);
                preview->setText(tr("Select an image for a preview."));
            }
            QHash<QString,QTreeWidgetItem *> folders;
            for (const auto &entry : entries) {
                if (!entry.isFile || entry.filePath.count('/') > 40) continue;
                auto parent = archive->invisibleRootItem();
                QString prefix;
                auto parts = entry.filePath.split('/');
                const auto name = parts.takeLast();
                for (const auto &part : parts) {
                    prefix += part + '/';
                    if (!folders.contains(prefix)) {
                        auto node = new QTreeWidgetItem(parent,{part});
                        node->setIcon(0,Studio::icon("folder"));
                        node->setData(0,Qt::UserRole,prefix);
                        folders.insert(prefix,node);
                    }
                    parent = folders.value(prefix);
                }
                auto item = new QTreeWidgetItem(parent,{name,QLocale().formattedDataSize(entry.size)});
                item->setData(0,Qt::UserRole,entry.filePath);
                item->setIcon(0,Studio::fileIcon(QFileInfo(name)));
            }
            if (!archiveFilter->text().isEmpty()) archiveFilter->textChanged(archiveFilter->text());
            if (!archiveState.isEmpty()) {
                const auto expanded = archiveState["folders"].toStringList();
                for (const auto &name : expanded) if (folders.contains(name)) folders[name]->setExpanded(true);
                const auto name = archiveState["entry"].toString();
                for (QTreeWidgetItemIterator it(archive); *it && !name.isEmpty(); ++it) {
                    if ((*it)->data(0,Qt::UserRole).toString()==name) { archive->setCurrentItem(*it); break; }
                }
                archive->verticalScrollBar()->setValue(archiveState["archiveOffset"].toInt());
                archiveState.clear();
            }
        });
    }

    // Search the same resource snapshot that backs XML and resource navigation.
    void runPendingSearch() {
        if (!res || pendingQuery.isEmpty()) return;
        const auto text = std::exchange(pendingQuery, {});
        cancelled = std::make_shared<std::atomic_bool>(false);
        QStringList entries;
        for (int i=0; i<dexFiles->count(); ++i) entries << dexFiles->itemText(i);
        async([file = path,r = res,entries,text,stop = cancelled] {
            QList<Hit> result;
            auto full = [&] { return stop->load() || result.size() >= 5000; };
            auto lines = r->manifest.split('\n');
            for (int i=0; i<lines.size() && !full(); ++i)
                if (lines[i].contains(text,Qt::CaseInsensitive)) result << Hit{"XML","AndroidManifest.xml",lines[i].trimmed(),i};
            for (int i=0; i<r->rows.size() && !full(); ++i) {
                const auto &v = r->rows[i];
                auto value = hexId(v.id)+" "+v.type+"/"+v.name+" "+v.value;
                if (value.contains(text,Qt::CaseInsensitive)) result << Hit{"Resource","resources.arsc",value.left(600),i};
            }
            for (const auto &entry : entries) {
                if (full()) break;
                auto d = dex(file,entry);
                for (int i=0; i<d->classes.size() && !full(); ++i) {
                    auto value = className(d->classes[i]);
                    if (value.contains(text,Qt::CaseInsensitive)) result << Hit{"Class",entry,value,i};
                }
                for (int i=0; i<d->strings.size() && !full(); ++i)
                    if (d->strings[i].contains(text,Qt::CaseInsensitive)) result << Hit{"String",entry,d->strings[i].left(600),i};
            }
            return result;
        },[this,stop = cancelled](const auto &result) {
            if (*stop) return;
            matches = result;
            hits->items->reset(matches.size(),[this](int i,int col) {
                auto &h = matches[i];
                return col == 0 ? h.kind : col == 1 ? h.entry : h.text;
            });
            findStatus->setText(matches.size()==5000 ? tr("First 5,000 results. Refine the search.") : tr("%1 results").arg(matches.size()));
        });
    }

    void findUi() {
        auto layout = page(add("search",tr("Search")));
        query = search(tr("Search manifest, resources, class names and strings in all DEX files"));
        auto row = new QHBoxLayout;
        layout->addLayout(row);
        row->addWidget(query,1);
        auto submit = new QPushButton(Studio::icon("search"),tr("Search"));
        row->addWidget(submit);
        hits = new List({tr("Type"),tr("File"),tr("Match")}, "Package matches");
        hits->setColumnWidth(1,185);
        layout->addWidget(hits,1);
        findStatus = label(tr("Enter a search term. Double-click any result to open it."));
        layout->addWidget(findStatus);
        connect(query,&QLineEdit::returnPressed,submit,&QPushButton::click);
        connect(submit,&QPushButton::clicked,this,[this] {
            if (cancelled) *cancelled = true;
            hits->clear();
            pendingQuery = query->text().trimmed();
            if (pendingQuery.isEmpty()) { findStatus->setText(tr("Enter a search term.")); return; }
            findStatus->setText(tr("Searching…"));
            runPendingSearch();
        });
        connect(hits,&QTreeView::activated,this,[this] {
            if (hits->row()<0) return;
            auto hit = matches.at(hits->row());
            if (hit.kind == "XML") {
                openEntry(hit.entry);
                xml->setTextCursor(QTextCursor(xml->document()->findBlockByNumber(hit.row)));
                xml->centerCursor();
            } else if (hit.kind == "Resource") {
                tabs->setCurrentWidget(resourcePage);
                resourceFilter->clear();
                values->items->filter({});
                values->pick(hit.row);
            } else {
                const bool cls = hit.kind=="Class";
                auto filter = cls ? classFilter : stringFilter;
                filter->clear();
                (cls ? classes : strings)->items->filter({});
                pending.clear();
                pending[cls ? "class" : "string"] = hit.row;
                loadDex(hit.entry);
                tabs->setCurrentWidget(cls ? codePage : stringsPage);
                if (data) restoreDex();
            }
        });
    }

    void restoreDex() {
        classes->pick(pending.value("class",-1).toInt());
        if (pending.contains("member")) members->pick(pending["member"].toInt());
        strings->pick(pending.value("string",-1).toInt());
        if (pending.contains("detail")) detail->setCurrentIndex(pending["detail"].toInt());
        for (auto w : {classes,members,strings}) {
            if (pending.contains(w->objectName())) w->verticalScrollBar()->setValue(pending[w->objectName()].toInt());
        }
        instructions->verticalScrollBar()->setValue(pending.value("offset").toInt());
        pending.clear();
    }

    void resourcesUi() {
        xmlPage = add("code", tr("XML"));
        auto layout = page(xmlPage);
        auto tools = new QHBoxLayout;
        files = new QComboBox;
        files->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        files->setAccessibleName(tr("XML file"));
        tools->addWidget(files, 2);
        auto find = search(tr("Find in XML"));
        tools->addWidget(find, 1);
        layout->addLayout(tools);
        xml = source("Decoded XML", "xml");
        xml->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(xml,&QWidget::customContextMenuRequested,this,[this](QPoint pos) {
            std::unique_ptr<QMenu> menu(xml->createStandardContextMenu());
            const auto cursor = xml->cursorForPosition(pos);
            const auto line = cursor.block().text();
            static const QRegularExpression id(R"(@(0x[\da-fA-F]{8}))");
            for (auto it = id.globalMatch(line);it.hasNext();) {
                auto m = it.next();
                if (cursor.positionInBlock()<m.capturedStart() || cursor.positionInBlock()>m.capturedEnd()) continue;
                menu->addAction(Studio::icon("palette"),tr("Show %1 in resources").arg(m.captured()),this,[this,key=m.captured(1)] {
                    tabs->setCurrentWidget(resourcePage);
                    resourceFilter->setText(key);
                    values->items->filter(key);
                    if (!values->items->rows.isEmpty()) values->pick(values->items->rows.first());
                });
            }
            menu->exec(xml->mapToGlobal(pos));
        });
        layout->addWidget(xml, 1);
        connect(files, &QComboBox::currentIndexChanged, this, [this] { readXml(); });
        connect(find, &QLineEdit::returnPressed, this, [this,find] {
            if (!find->text().isEmpty() && !xml->find(find->text())) {
                xml->moveCursor(QTextCursor::Start);
                xml->find(find->text());
            }
        });

        resourcePage = add("image", tr("Resources"));
        layout = page(resourcePage);
        resourceFilter = search(tr("Filter by ID, type, name, configuration or value"));
        layout->addWidget(resourceFilter);
        values = new List({tr("ID"),tr("Type"),tr("Name"),tr("Configuration"),tr("Value")}, "Resource table");
        values->setColumnWidth(2,205);
        values->setColumnWidth(3,140);
        values->bind(resourceFilter);
        layout->addWidget(values,1);
        resourceStatus = label();
        layout->addWidget(resourceStatus);
        connect(values, &QTreeView::activated, this, [this] {
            if (!res || values->row() < 0) return;
            const auto value = res->rows.at(values->row()).value;
            if (value.startsWith("@0x")) {
                resourceFilter->setText(value.mid(1));
                return;
            }
            if (value.startsWith("res/") || value.startsWith('#')) { openEntry(value); return; }
            if (files->findText(value)>=0) openEntry(value);
        });
    }

    void readXml() {
        const auto entry = files->currentText();
        const int request = ++xmlRequest;
        if (!res || entry.isEmpty()) return;
        auto display = [this,request,offset=resourceState.value("xmlOffset",0).toInt()](const QString &result) {
            if (request != xmlRequest) return;
            xml->setPlainText(result);
            xml->verticalScrollBar()->setValue(offset);
        };
        if (entry == "AndroidManifest.xml") { display(res->manifest); return; }
        xml->setPlainText(tr("Decoding XML…"));
        async([path = path,entry] {
            QString error;
            auto result = xmlFile(path, entry, error);
            return error.isEmpty() ? result : error;
        }, display);
    }

    void dexUi() {
        codePage = add("data_object", tr("DEX"));
        auto layout = page(codePage);
        auto tools = new QHBoxLayout;
        dexFiles = new QComboBox;
        dexFiles->setAccessibleName(tr("DEX file"));
        tools->addWidget(dexFiles);
        classFilter = search(tr("Filter classes"));
        tools->addWidget(classFilter, 1);
        auto smali = new QPushButton(Studio::icon("code"),tr("Open Smali"));
        tools->addWidget(smali);
        connect(smali,&QPushButton::clicked,this,[this] {
            if (!data || classes->row()<0 || !openSource) {
                summary->setText(tr("Select a class and open its decoded project to navigate to Smali."));
                return;
            }
            openSource(data->classes.at(classes->row()),method >= 0 ? data->definitions.at(method).signature : QString());
        });
        layout->addLayout(tools);
        auto split = new QSplitter;
        auto left = new QSplitter(Qt::Vertical);
        classes = new List({tr("Class")}, "Classes");
        classes->bind(classFilter);
        members = new List({tr("Member"), tr("Kind")}, "Members");
        members->header()->setStretchLastSection(false);
        members->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        members->setColumnWidth(1, 75);
        left->addWidget(classes);
        left->addWidget(members);
        split->addWidget(left);
        auto right = new QWidget;
        auto stack = page(right,0);
        signature = label();
        stack->addWidget(signature);
        detail = Studio::tabs("MethodTabs");
        instructions = source("Method instructions", "smali");
        detail->addTab(instructions, tr("Instructions"));
        java = source("Java preview", "java");
        detail->addTab(java, tr("Java"));
        stack->addWidget(detail,1);
        split->addWidget(right);
        split->setStretchFactor(1,1);
        split->setSizes({335,620});
        layout->addWidget(split,1);
        summary = label();
        layout->addWidget(summary);
        classes->lost = [this] { members->clear(); clearMethod(); };
        classes->selected = [this](int index) {
            clearMethod();
            const auto cls = data->classes.at(index);
            const auto fields = data->classFields.value(cls);
            const auto methods = data->classMethods.value(cls);
            members->items->reset(fields.size()+methods.size(), [this,methods,fields](int i,int col) {
                if (i < methods.size()) return col ? tr("Method") : data->definitions.at(methods.at(i)).signature;
                return col ? tr("Field") : fields.at(i-methods.size());
            });
            signature->setText(cls);
            if (!methods.isEmpty()) members->pick(0);
        };
        members->selected = [this](int index) {
            if (!data || classes->row() < 0) return;
            clearMethod();
            const auto cls = data->classes.at(classes->row());
            const auto methods = data->classMethods.value(cls);
            if (index >= methods.size()) {
                signature->setText(cls);
                instructions->setPlainText(data->classFields.value(cls).value(index-methods.size()));
                detail->setCurrentWidget(instructions);
                return;
            }
            method = methods.at(index);
            const auto &m = data->definitions.at(method);
            signature->setText(m.signature);
            signature->setToolTip((cls + "->" + m.signature).toHtmlEscaped());
            decoded = code(*data,method);
            QStringList lines;
            for (const auto &ins : std::as_const(decoded.instructions))
                lines << pc(ins.offset) + "    " + ins.text;
            instructions->setPlainText(decoded.error.isEmpty() ? lines.join('\n') : decoded.error);
            showDetail();
        };
        connect(detail,&QTabWidget::currentChanged,this,[this] { showDetail(); });
        connect(dexFiles,&QComboBox::currentTextChanged,this,[this](const QString &s) { loadDex(s); });
    }

    void clearMethod() {
        ++javaRequest;
        method = -1;
        decoded = {};
        javaStarted = false;
        signature->clear();
        signature->setToolTip({});
        instructions->setPlainText(tr("Select a class and method to view its code."));
        java->clear();
        detail->setTabEnabled(detail->indexOf(java), false);
    }

    void go(int offset) {
        detail->setCurrentWidget(instructions);
        for (int i = 0; i < decoded.instructions.size(); ++i) {
            if (decoded.instructions.at(i).offset != offset) continue;
            auto cursor = instructions->textCursor();
            cursor.movePosition(QTextCursor::Start);
            if (i) cursor.movePosition(QTextCursor::NextBlock,QTextCursor::MoveAnchor,i);
            cursor.select(QTextCursor::BlockUnderCursor);
            instructions->setTextCursor(cursor);
            instructions->centerCursor();
            instructions->setFocus();
            return;
        }
    }

    void showDetail() {
        if (!data || method < 0 || !data->definitions.at(method).code) return;
        detail->setTabEnabled(detail->indexOf(java), true);
        if (detail->currentWidget() != java || javaStarted) return;
        javaStarted = true;
        java->setPlainText(tr("Preparing Java preview…"));
        const int request = ++javaRequest;
        async([file = path, entry = selectedDex, m = data->definitions.at(method)] {
            QString error;
            const auto text = javaPreview(file,entry,m,error);
            return error.isEmpty() ? text : error;
        }, [this,request](const QString &s) {
            if (javaRequest == request) java->setPlainText(s);
        });
    }

    void stringsUi() {
        stringsPage = add("description", tr("Strings"));
        auto layout = page(stringsPage);
        auto tools = new QHBoxLayout;
        stringFiles = new QComboBox;
        stringFiles->setAccessibleName(tr("DEX string pool"));
        tools->addWidget(stringFiles);
        stringFilter = search(tr("Filter DEX strings"));
        tools->addWidget(stringFilter,1);
        layout->addLayout(tools);
        auto split = new QSplitter;
        strings = new List({tr("Index"),tr("Uses"),tr("String")}, "DEX strings");
        strings->items->stringColumn = 2;
        strings->setColumnWidth(0,72);
        strings->setColumnWidth(1,62);
        strings->bind(stringFilter);
        split->addWidget(strings);
        auto side = new QSplitter(Qt::Vertical);
        stringText = source("String value");
        stringText->setLineWrapMode(QPlainTextEdit::WidgetWidth);
        side->addWidget(stringText);
        uses = new List({tr("Offset"),tr("Used in method")}, "String references");
        uses->setColumnWidth(0,75);
        auto references = new QStackedWidget;
        auto empty = label();
        empty->setAlignment(Qt::AlignCenter);
        empty->setWordWrap(true);
        empty->setProperty("secondary", true);
        references->addWidget(empty);
        references->addWidget(uses);
        side->addWidget(references);
        side->setSizes({110,330});
        split->addWidget(side);
        split->setSizes({480,440});
        layout->addWidget(split,1);
        stringStatus = label();
        layout->addWidget(stringStatus);
        connect(stringFiles,&QComboBox::currentTextChanged,this,[this](const QString &s) { loadDex(s); });
        strings->lost = [this, empty, references] {
            stringText->clear();
            stringText->setPlaceholderText(tr("Select a string to see its full value."));
            uses->clear();
            empty->setText(tr("References will appear here."));
            references->setCurrentWidget(empty);
        };
        strings->lost();
        strings->selected = [this, empty, references](int index) {
            stringText->setPlaceholderText(tr("Empty string"));
            stringText->setPlainText(data->strings.at(index));
            const auto refs = data->uses.value(index);
            empty->setText(tr("No direct const-string uses for this value."));
            references->setCurrentIndex(refs.isEmpty() ? 0 : 1);
            uses->items->reset(refs.size(),[this,refs](int i,int col) {
                const auto &ref = refs.at(i);
                if (!col) return pc(ref.offset);
                const auto &m = data->definitions.at(ref.method);
                return className(m.owner) + "." + m.signature;
            });
        };
        connect(uses,&QTreeView::activated,this,[this] {
            if (!data || uses->row() < 0 || strings->row() < 0) return;
            const auto refs = data->uses.value(strings->row());
            if (uses->row() >= refs.size()) return;
            const auto ref = refs.at(uses->row());
            const auto &m = data->definitions.at(ref.method);
            tabs->setCurrentWidget(codePage);
            classFilter->clear();
            classes->items->filter({});
            classes->pick(data->classes.indexOf(m.owner));
            members->pick(data->classMethods.value(m.owner).indexOf(ref.method));
            go(ref.offset);
        });
    }

    void setDexFiles(const QStringList &list) {
        for (auto box : {dexFiles, stringFiles}) {
            QSignalBlocker block(box);
            box->clear();
            box->addItems(list);
        }
        for (auto view : {codePage, stringsPage}) tabs->setTabEnabled(tabs->indexOf(view), !list.isEmpty());
        if (tabs->currentWidget() == codePage || tabs->currentWidget() == stringsPage) loadDex(list.value(0));
    }

    void loadDex(const QString &entry) {
        if (entry.isEmpty() || entry == selectedDex) return;
        if (pending.contains("dex") && pending["dex"] != entry) pending.clear();
        selectedDex = entry;
        const int request = ++dexRequest;
        for (auto box : {dexFiles,stringFiles}) {
            QSignalBlocker block(box);
            box->setCurrentText(entry);
        }
        clearDex();
        summary->setText(tr("Indexing %1…").arg(entry));
        stringStatus->setText(summary->text());
        async([file = path,entry] { return dex(file,entry); }, [this,request](auto result) {
            if (request != dexRequest) return;
            data = result;
            if (!data->error.isEmpty()) {
                summary->setText(data->error);
                stringStatus->setText(data->error);
                return;
            }
            classes->items->reset(data->classes.size(), [this](int i, int) {
                return className(data->classes.at(i));
            },classFilter->text());
            strings->items->reset(data->strings.size(),[this](int i,int col) {
                if (!col) return QString::number(i);
                if (col == 1) return QString::number(data->uses.value(i).size());
                return data->strings.at(i);
            },stringFilter->text());
            if (!pending.isEmpty()) restoreDex();
            summary->setText(tr("%1 classes   ·   %2 defined methods   ·   Offsets in 16-bit code units")
                .arg(data->classes.size()).arg(data->definitions.size()));
            stringStatus->setText(tr("%1 strings   ·   Direct const-string uses   ·   Double-click a use to open the instruction")
                .arg(data->strings.size()));
        });
    }

    void clearDex() {
        for (auto list : {classes,members,strings}) list->clear();
        strings->lost();
        clearMethod();
        data.reset();
    }

public:
    explicit Pages(QTabWidget *parent) : QObject(parent), tabs(parent) {
        resourcesUi();
        archiveUi();
        dexUi();
        stringsUi();
        findUi();
        signingPage = add("signature", tr("Signing"));
        auto signing = page(signingPage);
        certificates = new List({tr("Verification"),tr("Result")}, "Signing details");
        certificates->setColumnWidth(0,380);
        signing->addWidget(certificates);
        signing->addWidget(label(tr("Select a value and press %1 to copy it.")
            .arg(QKeySequence(QKeySequence::Copy).toString(QKeySequence::NativeText))));
        connect(tabs, &QTabWidget::currentChanged, this, [this] {
            const auto active = tabs->currentWidget();
            if (active == codePage || active == stringsPage) loadDex(dexFiles->currentText());
        });
    }

    ~Pages() override { if (cancelled) *cancelled = true; }

    QVariantMap state() const override {
        QVariantMap s = {{"tab",tabs->currentIndex()}, {"classFilter",classFilter->text()},
            {"stringFilter",stringFilter->text()}, {"resourceFilter",resourceFilter->text()},
            {"archiveFilter",archiveFilter->text()}, {"query",query->text()},
            {"xml",files->currentText()}, {"dex",dexFiles->currentText()}, {"class",classes->row()},
            {"member",members->row()}, {"string",strings->row()}, {"detail",detail->currentIndex()},
            {"offset",instructions->verticalScrollBar()->value()}, {"resource",values->row()}};
        QStringList expanded;
        for (QTreeWidgetItemIterator it(archive,QTreeWidgetItemIterator::HasChildren); *it; ++it)
            if ((*it)->isExpanded()) expanded << (*it)->data(0,Qt::UserRole).toString();
        s["folders"] = expanded;
        if (archive->currentItem()) s["entry"] = archive->currentItem()->data(0,Qt::UserRole);
        s["archiveOffset"] = archive->verticalScrollBar()->value();
        s["xmlOffset"] = xml->verticalScrollBar()->value();
        for (auto w : {classes,members,strings,values}) s[w->objectName()] = w->verticalScrollBar()->value();
        return s;
    }

    void restore(const QVariantMap &s) override {
        if (s.isEmpty()) return;
        archiveState = resourceState = pending = s;
        classFilter->setText(s["classFilter"].toString());
        resourceFilter->setText(s["resourceFilter"].toString());
        stringFilter->setText(s["stringFilter"].toString());
        archiveFilter->setText(s["archiveFilter"].toString());
        query->setText(s["query"].toString());
        dexFiles->setCurrentText(s["dex"].toString());
        const int tab = s["tab"].toInt();
        if (tab >= 0 && tab < tabs->count() && tabs->isTabVisible(tab) && tabs->isTabEnabled(tab))
            tabs->setCurrentIndex(tab);
        if (!query->text().isEmpty() && tabs->currentWidget() && tabs->currentWidget()->isAncestorOf(query)) query->returnPressed();
    }

    void select(const QString &file, const QJsonObject &details) override {
        pending.clear();
        resourceState.clear();
        archiveState.clear();
        matches.clear();
        pendingQuery.clear();
        if (cancelled) *cancelled = true;
        hits->clear();
        query->clear();
        findStatus->clear();
        ++previewRequest;
        ++generation;
        path = file;
        const bool bundle = file.endsWith(".aab", Qt::CaseInsensitive);
        loadArchive(bundle);
        if (bundle) {
            tabs->setCurrentWidget(archivePage);
            for (int i = 0; i < tabs->count(); ++i) {
                auto view = tabs->widget(i);
                tabs->setTabVisible(i, view == archivePage || view == codePage || view == stringsPage);
            }
            setDexFiles({});
            preview->setText(tr("Reading bundle…"));
            archiveHint->setText(tr("Double-click a DEX file to inspect it. Bundle manifests and resources use Protocol Buffers."));
            return;
        }
        selectedDex.clear();
        clearDex();
        resourceFilter->clear();
        classFilter->clear();
        stringFilter->clear();
        res.reset();
        values->clear();
        files->clear();
        xml->setPlainText(tr("Reading XML…"));
        resourceStatus->setText(tr("Reading resources…"));
        setDexFiles(details.value("dex").toVariant().toStringList());
        QStringList results = details.value("signing").toVariant().toStringList();
        if (results.isEmpty()) results << tr("Verification unavailable: %1").arg(details.value("verificationError").toString());
        certificates->items->reset(results.size(), [results](int i, int column) {
            const auto &s = results.at(i);
            const int colon = s.indexOf(": ");
            return column == 0 ? s.left(colon) : s.mid(colon+2);
        });

        async([file] { return resources(file); }, [this](auto result) {
            res = result;
            if (!res->error.isEmpty()) {
                resourceStatus->setText(res->error);
                xml->setPlainText(res->error);
                runPendingSearch(); // DEX results are still available.
                return;
            }
            {
                QSignalBlocker block(files);
                files->addItems(res->xmlFiles);
                files->setCurrentText(resourceState.value("xml","AndroidManifest.xml").toString());
            }
            readXml();
            resourceStatus->setText(!res->tableError.isEmpty() ? res->tableError :
                tr("%1 resource entries   ·   Double-click an XML value to open it").arg(res->rows.size()));
            values->items->reset(res->rows.size(),[this](int i, int col) {
                const auto &r = res->rows.at(i);
                switch (col) {
                case 0: return hexId(r.id);
                case 1: return r.type;
                case 2: return r.name;
                case 3: return r.config.isEmpty() ? tr("Default") : r.config;
                default: return r.value;
                }
            },resourceFilter->text());
            if (!resourceState.isEmpty()) {
                values->pick(resourceState.value("resource",-1).toInt());
                values->verticalScrollBar()->setValue(resourceState.value(values->objectName()).toInt());
                resourceState.clear();
            }
            runPendingSearch();
        });
    }
};
}

Inspector *addPages(QTabWidget *tabs) { return new Pages(tabs); }
}
