#include "apkanalysis.h"
#include "themedsyntaxhighlighter.h"
#include "studio.h"

#include <QtConcurrent/QtConcurrentRun>
#include <QAbstractTableModel>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QShortcut>
#include <QSplitter>
#include <QTabWidget>
#include <QTimer>
#include <QTreeView>
#include <QVBoxLayout>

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
        if (!idx.isValid() || (role != Qt::DisplayRole && role != Qt::ToolTipRole)) return {};
        auto text = cell(rows.at(idx.row()), idx.column());
        if (role == Qt::ToolTipRole) return text.left(1024).toHtmlEscaped();
        return text.left(1024).replace('\n', " ↵ ").replace('\r', ' ');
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
            if (selected && idx.isValid()) selected(items->rows.at(idx.row()));
        });
        auto copy = new QShortcut(QKeySequence::Copy, this);
        copy->setContext(Qt::WidgetShortcut);
        connect(copy, &QShortcut::activated, this, [this] {
            auto i = currentIndex();
            if (i.isValid()) QApplication::clipboard()->setText(items->cell(items->rows.at(i.row()), i.column()));
        });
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
    Code decoded;
    bool javaStarted = false;

    template<class Work, class Done> void async(Work work, Done done) {
        using T = decltype(work());
        auto watcher = new QFutureWatcher<T>(this);
        connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, done, revision = generation] {
            watcher->deleteLater();
            if (generation == revision) done(watcher->result());
        });
        watcher->setFuture(QtConcurrent::run(work));
    }

    QWidget *add(const QString &icon, const QString &title) {
        auto widget = new QWidget;
        tabs->addTab(widget, Studio::icon(icon), title);
        return widget;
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
            const int index = files->findText(res->rows.at(values->row()).value);
            if (index >= 0) {
                files->setCurrentIndex(index);
                tabs->setCurrentWidget(xmlPage);
            }
        });
    }

    void readXml() {
        const auto entry = files->currentText();
        const int request = ++xmlRequest;
        if (!res || entry.isEmpty()) return;
        if (entry == "AndroidManifest.xml") { xml->setPlainText(res->manifest); return; }
        xml->setPlainText(tr("Decoding XML…"));
        async([path = path,entry] {
            QString error;
            auto result = xmlFile(path, entry, error);
            return error.isEmpty() ? result : error;
        }, [this,request](const QString &result) {
            if (request == xmlRequest) xml->setPlainText(result);
        });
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
        detail = new QTabWidget;
        detail->setObjectName("MethodTabs");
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
        side->addWidget(uses);
        side->setSizes({110,330});
        split->addWidget(side);
        split->setSizes({480,440});
        layout->addWidget(split,1);
        stringStatus = label();
        layout->addWidget(stringStatus);
        connect(stringFiles,&QComboBox::currentTextChanged,this,[this](const QString &s) { loadDex(s); });
        strings->lost = [this] { stringText->clear(); uses->clear(); };
        strings->selected = [this](int index) {
            stringText->setPlainText(data->strings.at(index));
            const auto refs = data->uses.value(index);
            uses->items->reset(refs.size(),[this,refs](int i,int col) {
                const auto &ref = refs.at(i);
                if (!col) return pc(ref.offset);
                const auto &m = data->definitions.at(ref.method);
                return className(m.owner) + "." + m.signature;
            });
        };
        connect(uses,&QTreeView::activated,this,[this] {
            if (!data || uses->row() < 0 || strings->row() < 0) return;
            const auto ref = data->uses.value(strings->row()).at(uses->row());
            const auto &m = data->definitions.at(ref.method);
            tabs->setCurrentWidget(codePage);
            classFilter->clear();
            classes->items->filter({});
            classes->pick(data->classes.indexOf(m.owner));
            members->pick(data->classMethods.value(m.owner).indexOf(ref.method));
            go(ref.offset);
        });
    }

    void loadDex(const QString &entry) {
        if (entry.isEmpty() || entry == selectedDex) return;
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
            summary->setText(tr("%1 classes   ·   %2 defined methods   ·   Offsets in 16-bit code units")
                .arg(data->classes.size()).arg(data->definitions.size()));
            stringStatus->setText(tr("%1 strings   ·   Direct const-string uses   ·   Double-click a use to open the instruction")
                .arg(data->strings.size()));
        });
    }

    void clearDex() {
        for (auto list : {classes,members,strings,uses}) list->clear();
        stringText->clear();
        clearMethod();
        data.reset();
    }

public:
    explicit Pages(QTabWidget *parent) : QObject(parent), tabs(parent) {
        resourcesUi();
        dexUi();
        stringsUi();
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

    void select(const QString &file, const QJsonObject &details) override {
        ++generation;
        path = file;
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
        const auto list = details.value("dex").toVariant().toStringList();
        for (auto box : {dexFiles, stringFiles}) {
            QSignalBlocker block(box);
            box->clear();
            box->addItems(list);
        }
        for (auto view : {codePage, stringsPage}) tabs->setTabEnabled(tabs->indexOf(view),!list.isEmpty());
        if (tabs->currentWidget() == codePage || tabs->currentWidget() == stringsPage) loadDex(list.value(0));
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
                return;
            }
            {
                QSignalBlocker block(files);
                files->addItems(res->xmlFiles);
                files->setCurrentText("AndroidManifest.xml");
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
        });
    }
};
}

Inspector *addPages(QTabWidget *tabs) { return new Pages(tabs); }
}
