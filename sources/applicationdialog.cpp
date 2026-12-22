#include "applicationdialog.h"
#include "manifest.h"
#include "studio.h"
#include "tooltask.h"
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QTreeWidget>
#include <QThread>
#include <QTextBlock>
#include <QVBoxLayout>

using namespace Application;

namespace {
QLabel *note(const QString &text, bool heading = false)
{
    auto label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    label->setProperty(heading ? "heading" : "secondary", true);
    return label;
}

QTreeWidget *table(const QStringList &columns, const QString &title)
{
    auto tree = new QTreeWidget;
    tree->setHeaderLabels(columns);
    tree->setAccessibleName(title);
    tree->setRootIsDecorated(false);
    tree->setUniformRowHeights(true);
    tree->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    tree->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    tree->setTextElideMode(Qt::ElideMiddle);
    tree->setAlternatingRowColors(true);
    tree->setMinimumHeight(150);
    tree->setColumnWidth(0, 170);
    return tree;
}

QLineEdit *search(const QString &hint)
{
    auto input = new QLineEdit;
    input->setAccessibleName(hint);
    input->setPlaceholderText(hint);
    input->setClearButtonEnabled(true);
    input->addAction(Studio::icon("search"), QLineEdit::LeadingPosition);
    return input;
}

void filterRows(QTreeWidget *tree, const QString &text)
{
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        auto row = tree->topLevelItem(i);
        bool match = false;
        for (int j = 0; j < tree->columnCount(); ++j) match |= row->text(j).contains(text, Qt::CaseInsensitive);
        row->setHidden(!match);
    }
}

QString chooseImage(QWidget *parent)
{
    return QFileDialog::getOpenFileName(parent, QObject::tr("Choose artwork"), {},
        QObject::tr("Images (*.png *.jpg *.jpeg *.webp *.svg)"));
}

QPixmap sample(const QImage &image, int size, double rounding, qreal ratio)
{
    QPixmap pixmap(qRound(ratio * size), qRound(ratio * size));
    pixmap.fill(Qt::transparent);
    pixmap.setDevicePixelRatio(ratio);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    QPainterPath path;
    const QRectF rect(0, 0, size, size);
    path.addRoundedRect(rect, rounding * size, rounding * size);
    painter.setClipPath(path);
    painter.fillRect(rect, qApp->palette().alternateBase());
    painter.drawImage(rect, image);
    return pixmap;
}

QString localName(QString value)
{
    if (value.size() >= 2 && value.startsWith('"') && value.endsWith('"')) value = value.mid(1, value.size()-2);
    if (value.startsWith("\\@") || value.startsWith("\\?")) value.remove(0, 1);
    return value.replace("\\'", "'").replace("\\\"", "\"").replace("\\\\", "\\");
}
}

ApplicationDialog::ApplicationDialog(const Project &project, const QStringList &roots, QWidget *parent)
    : QDialog(parent), p(project), projects(roots)
{
    setWindowTitle(tr("Application properties — %1").arg(QDir(p.root).dirName()));
    setObjectName("ApplicationProperties");
    resize(940, 650);
    auto layout = Studio::dialogLayout(this);
    auto body = new QHBoxLayout;
    body->setSpacing(14);
    auto side = new QVBoxLayout;
    auto card = new QWidget;
    card->setObjectName("ApplicationCard");
    auto headline = new QVBoxLayout(card);
    preview = new QLabel;
    preview->setAlignment(Qt::AlignCenter);
    headline->addWidget(preview);
    previewName = note({}, true);
    previewName->setAlignment(Qt::AlignCenter);
    headline->addWidget(previewName);
    side->addWidget(card);
    navigation = new QListWidget;
    navigation->setAccessibleName(tr("Application sections"));
    navigation->setFixedWidth(qMax(192, fontMetrics().horizontalAdvance(tr("Icons and branding")) + 64));
    navigation->setIconSize({18,18});
    navigation->setObjectName("SettingsNav");
    side->addWidget(navigation, 1);
    auto presets = new QPushButton(Studio::icon("save_as"), tr("Presets"));
    auto menu = new QMenu(presets);
    menu->addAction(tr("Load preset…"), this, [this] { preset(false); });
    menu->addAction(tr("Save preset…"), this, [this] { preset(true); });
    menu->addSeparator();
    menu->addAction(tr("Apply to open projects…"), this, [this] { review(true, false, false, true); });
    presets->setMenu(menu);
    side->addWidget(presets);
    body->addLayout(side);
    pages = new QStackedWidget;
    auto page = [this](const QString &title, const QString &icon, QWidget *widget) {
        navigation->addItem(new QListWidgetItem(Studio::icon(icon), title));
        auto area = new QScrollArea;
        area->setFrameShape(QFrame::NoFrame);
        area->setWidgetResizable(true);
        area->setWidget(widget);
        pages->addWidget(area);
    };
    page(tr("General"), "deployed_code", general());
    page(tr("Icons and branding"), "palette", branding());
    page(tr("Resources"), "data_object", resourceEditor());
    page(tr("Manifest"), "description", manifestEditor());
    page(tr("Package name"), "account_tree", refactor());
    page(tr("Network security"), "list_alt", network());
    connect(navigation, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);
    navigation->setCurrentRow(0);
    body->addWidget(pages, 1);
    layout->addLayout(body, 1);
    notice = note({});
    notice->setProperty("secondary", false);
    notice->setTextInteractionFlags(Qt::TextSelectableByMouse);
    notice->hide();
    layout->addWidget(notice);
    auto actions = new QHBoxLayout;
    auto action = [this, actions](const QString &name, auto fn) {
        auto button = new QPushButton(name);
        button->setAutoDefault(false);
        connect(button, &QPushButton::clicked, this, fn);
        actions->addWidget(button);
        return button;
    };
    action(tr("Restore last change…"), [this] { review(true, false, true); })->setEnabled(hasBackup(p.root));
    actions->addStretch();
    action(tr("Preview changes"), [this] { review(false); });
    action(tr("Apply and build…"), [this] { review(true, true); });
    action(tr("Apply…"), [this] { review(true); })->setDefault(true);
    action(tr("Cancel"), [this] { reject(); });
    layout->addLayout(actions);
    for (auto button : findChildren<QPushButton *>()) button->setAutoDefault(false);
    updatePreview();
}

QWidget *ApplicationDialog::general()
{
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(12);
    layout->addWidget(note(tr("Application identity"), true));
    auto form = Studio::form();
    label = new QLineEdit(localName(p.label()));
    label->setObjectName("ApplicationName");
    label->setAccessibleName(tr("Application name"));
    form->addRow(tr("&Name"), label);
    const auto id = p.valueIndex(p.labelRef);
    int variants = 0;
    if (id >= 0) {
        for (const auto &v : p.values) if (v.type == "string" && v.key == p.values[id].key && !v.qualifier.isEmpty()) ++variants;
    }
    allNames = new QCheckBox(tr("Also replace %1 localized or qualified names").arg(variants));
    allNames->setEnabled(variants > 0);
    form->addRow(QString(), allNames);
    if (p.labelRef.startsWith('@')) {
        form->addRow(tr("Label resource"), note(p.labelRef));
        if (id < 0 || !p.values[id].editable) {
            label->setReadOnly(true);
            form->addRow(QString(), note(tr("This label needs to be edited in the source XML.")));
        }
    }
    form->addRow(tr("Application ID"), note(p.id));
    launcher = new QComboBox;
    launcher->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    const auto entries = Manifest::launchers(QString::fromUtf8(p.originals.value("AndroidManifest.xml")));
    launcher->addItem(entries.isEmpty() ? tr("Keep manifest settings") : entries.first().name, -1);
    for (int i = 0; i < p.manifest.size(); ++i) {
        const auto &tag = p.manifest.at(i);
        if (entries.size() == 1 && (tag.name == "activity" || tag.name == "activity-alias")
                && tag.attr("exported") == "true" && tag.attr("enabled") != "false" && tag.line != entries.first().line)
            launcher->addItem(tag.attr("name"), i);
    }
    launcher->setEnabled(launcher->count() > 1);
    launcher->setToolTip(tr("Switch a single launcher to another enabled, explicitly exported activity."));
    form->addRow(tr("&Launcher"), launcher);
    syncLauncher = new QCheckBox(tr("Update launcher overrides when changing the name or icon"));
    syncLauncher->setToolTip(tr("Also change explicit labels and icons on launcher activities and aliases."));
    form->addRow(QString(), syncLauncher);
    form->addRow(Studio::heading(tr("Version and compatibility")));
    auto field = [&](const QString &key, const QString &name) {
        auto input = new QLineEdit(p.settings.value(key));
        input->setObjectName(key);
        input->setPlaceholderText(tr("Not declared in apktool.yml"));
        input->setEnabled(p.settings.contains(key));
        form->addRow(name, input);
        fields.insert(key, input);
    };
    field("versionName", tr("Version name"));
    field("versionCode", tr("Version code"));
    field("minSdkVersion", tr("Minimum SDK"));
    field("targetSdkVersion", tr("Target SDK"));
    layout->addLayout(form);
    layout->addWidget(note(tr("SDK changes can affect runtime behavior and required permissions. Review compatibility before building.")));
    if (!p.warnings.isEmpty()) layout->addWidget(note(tr("%1 files could not be indexed. See the change preview for details.").arg(p.warnings.size())));
    layout->addStretch();
    connect(label, &QLineEdit::textChanged, this, &ApplicationDialog::updatePreview);
    return page;
}

QWidget *ApplicationDialog::branding()
{
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(10);
    layout->addWidget(note(tr("Launcher icon"), true));
    auto paths = p.variants(p.icon);
    for (const auto &path : paths) {
        if (path.endsWith(".xml") || !safePath(p.root, path)) continue;
        QString error;
        auto image = readImage(p.root + '/' + path, error);
        if (image.width() > original.width()) original = image;
    }
    imageInfo = note(tr("%1   ·   %2 variants").arg(p.icon).arg(paths.size()));
    imageInfo->setToolTip(paths.join('\n'));
    layout->addWidget(imageInfo);
    auto samples = new QHBoxLayout;
    samples->setSpacing(12);
    for (const auto &shape : {tr("Square"), tr("Rounded"), tr("Circle")}) {
        auto column = new QVBoxLayout;
        auto picture = new QLabel;
        picture->setObjectName("IconSample");
        picture->setAccessibleName(shape);
        picture->setAlignment(Qt::AlignCenter);
        column->addWidget(picture);
        auto title = note(shape);
        title->setAlignment(Qt::AlignCenter);
        column->addWidget(title);
        samples->addLayout(column);
    }
    layout->addLayout(samples);
    auto actions = new QHBoxLayout;
    auto browse = new QPushButton(Studio::icon("image"), tr("Choose image…"));
    auto reset = new QPushButton(tr("Reset"));
    actions->addWidget(browse);
    actions->addWidget(reset);
    actions->addStretch();
    layout->addLayout(actions);
    auto form = Studio::form();
    padding = new QSlider(Qt::Horizontal);
    padding->setRange(0, 35);
    padding->setValue(10);
    form->addRow(tr("Padding"), padding);
    fill = new QCheckBox(tr("Crop to fill instead of fitting the whole image"));
    form->addRow(QString(), fill);
    background = new QPushButton;
    transparent = new QCheckBox(tr("Transparent legacy background"));
    transparent->setChecked(true);
    auto row = new QHBoxLayout;
    row->setSpacing(8);
    row->addWidget(background);
    row->addWidget(transparent);
    form->addRow(tr("Background"), row);
    round = new QCheckBox(tr("Generate round icons"));
    round->setChecked(!p.roundIcon.isEmpty());
    round->setEnabled(p.roundIcon.isEmpty());
    adaptive = new QCheckBox(tr("Generate adaptive icons for Android 8 and newer"));
    adaptive->setChecked(true);
    mono = new QCheckBox(tr("Include a monochrome layer from the image transparency"));
    for (auto box : {round, adaptive, mono}) form->addRow(QString(), box);
    layout->addLayout(form);
    layout->addWidget(note(tr("Choose artwork to generate a new set of launcher icons. Existing resources stay available to widgets and other screens. Adaptive icons use an opaque background.")));
    layout->addStretch();
    connect(browse, &QPushButton::clicked, this, [this] {
        auto file = chooseImage(this);
        if (file.isEmpty()) return;
        QString error;
        auto image = readImage(file, error);
        if (image.isNull()) { message(error); return; }
        edits.icon.source = image;
        notice->hide();
        updatePreview();
    });
    connect(reset, &QPushButton::clicked, this, [this] { edits.icon.source = {}; updatePreview(); });
    connect(background, &QPushButton::clicked, this, [this] {
        auto next = QColorDialog::getColor(color, this);
        if (next.isValid()) { color = next; transparent->setChecked(false); updatePreview(); }
    });
    for (auto box : {round, fill, transparent, adaptive, mono})
        connect(box, &QCheckBox::toggled, this, &ApplicationDialog::updatePreview);
    connect(padding, &QSlider::valueChanged, this, &ApplicationDialog::updatePreview);
    return page;
}

void ApplicationDialog::updatePreview()
{
    auto &icon = edits.icon;
    icon.background = color;
    if (transparent->isChecked()) icon.background.setAlpha(0);
    icon.padding = padding->value();
    icon.fill = fill->isChecked();
    icon.round = round->isChecked();
    icon.adaptive = adaptive->isChecked();
    mono->setEnabled(icon.adaptive);
    icon.monochrome = mono->isChecked() && icon.adaptive;
    QPixmap swatch(16,16);
    swatch.fill(color);
    background->setIcon(swatch);
    background->setText(color.name());
    auto image = icon.source.isNull() ? original : Application::render(icon, 240);
    const auto ratio = devicePixelRatioF();
    preview->setPixmap(image.isNull() ? Studio::icon("android").pixmap(64,64) : sample(image, 64, .22, ratio));
    previewName->setText(fontMetrics().elidedText(label->text(), Qt::ElideRight, 165));
    QList<double> radii{0, .22, .5};
    for (auto picture : findChildren<QLabel *>("IconSample")) {
        const auto radius = radii.takeFirst();
        picture->setPixmap(image.isNull() ? Studio::icon("android").pixmap(88,88) : sample(image, 88, radius, ratio));
    }
}

QWidget *ApplicationDialog::refactor()
{
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(note(tr("Rename package"), true));
    layout->addWidget(note(tr("This changes the application ID and moves matching Smali classes across dex folders. The new ID identifies a separate app on the device.")));
    package = new QLineEdit(p.id);
    package->setAccessibleName(tr("Package name"));
    package->setObjectName("PackageName");
    layout->addWidget(package);
    layout->addWidget(note(tr("Review changes to manifest components, permissions, provider authorities and class references. Native libraries, external services and dynamically built names may still depend on the old ID.")));
    layout->addWidget(note(tr("Use Preview changes to check every file before applying. A collision stops the rename.")));
    layout->addStretch();
    return page;
}

QWidget *ApplicationDialog::resourceEditor()
{
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 4, 4);
    auto row = new QHBoxLayout;
    type = new QComboBox;
    type->setAccessibleName(tr("Resource type"));
    type->addItems({tr("Strings"), tr("Colors"), tr("Booleans"), tr("Integers"), tr("Arrays"), tr("Images")});
    locale = new QComboBox;
    locale->setAccessibleName(tr("Resource configuration"));
    locale->addItem(tr("Default"), QString());
    QSet<QString> qualifiers;
    for (const auto &v : p.values) if (!v.qualifier.isEmpty()) qualifiers.insert(v.qualifier);
    auto sorted = qualifiers.values();
    sorted.sort();
    for (const auto &s : sorted) locale->addItem(s,s);
    filter = search(tr("Filter names or values"));
    row->addWidget(type);
    row->addWidget(locale);
    row->addWidget(filter,1);
    layout->addLayout(row);
    resources = table({tr("Name"), tr("Default"), tr("Configuration")}, tr("Resource values"));
    resources->setObjectName("ApplicationResources");
    resources->setColumnWidth(1, 200);
    layout->addWidget(resources,1);
    resourceHint = note({});
    layout->addWidget(resourceHint);
    auto buttons = new QHBoxLayout;
    auto edit = new QPushButton(tr("Edit value…"));
    auto source = new QPushButton(tr("Open source"));
    auto more = new QPushButton(tr("Show more"));
    auto references = new QPushButton(tr("Find uses"));
    buttons->addWidget(more);
    buttons->addStretch();
    buttons->addWidget(references);
    buttons->addWidget(source);
    buttons->addWidget(edit);
    layout->addLayout(buttons);
    const auto refresh = [this, more, edit] {
        limit = 300;
        refreshResources();
        edit->setText(type->currentIndex() == 5 ? tr("Replace image…") : tr("Edit value…"));
        more->setVisible(resources->topLevelItemCount() == limit);
    };
    connect(type, &QComboBox::currentIndexChanged, this, refresh);
    connect(locale, &QComboBox::currentIndexChanged, this, refresh);
    connect(filter, &QLineEdit::textChanged, this, refresh);
    connect(more, &QPushButton::clicked, this, [this, more] {
        limit += 300;
        refreshResources();
        more->setVisible(resources->topLevelItemCount() == limit);
    });
    connect(source, &QPushButton::clicked, this, [this] {
        if (auto item = resources->currentItem())
            goTo(item->data(0, Qt::UserRole).toString(), item->data(1, Qt::UserRole).toInt());
    });
    connect(references, &QPushButton::clicked, this, [this] {
        if (auto item = resources->currentItem()) goTo(item->data(0, Qt::UserRole + 1).toString(), 0);
    });
    connect(edit, &QPushButton::clicked, this, [this] {
        if (auto item = resources->currentItem()) emit resources->itemActivated(item, 0);
    });
    connect(resources, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item, int) {
        const auto path = item->data(0, Qt::UserRole).toString();
        const auto key = item->text(0);
        if (type->currentIndex() == 5) {
            if (path.endsWith(".xml") || path.endsWith(".9.png")) {
                message(tr("Open the source to edit XML or nine-patch artwork."));
                return;
            }
            const auto file = chooseImage(this);
            if (file.isEmpty()) return;
            QString error;
            auto image = readImage(file, error);
            if (image.isNull()) { message(error); return; }
            edits.replacements[path] = image;
        } else {
            const int index = item->data(2, Qt::UserRole).toInt();
            if (index < 0) {
                bool ok;
                auto value = QInputDialog::getText(this, tr("Add translation"), key + " · " + locale->currentText(),
                                                    QLineEdit::Normal, edits.translationsToAdd.value(locale->currentData().toString())
                                                        .value(key, item->text(1)), &ok);
                if (!ok) return;
                edits.translationsToAdd[locale->currentData().toString()][key] = value;
            } else {
                const auto &v = p.values[index];
                if (!v.editable) { message(tr("Open the source to edit a styled or complex value.")); return; }
                auto value = edits.values.value(index, v.text);
                bool ok = true;
                if (v.type == "color" && QColor::isValidColorName(value)) {
                    const auto next = QColorDialog::getColor(QColor(value), this, v.key, QColorDialog::ShowAlphaChannel);
                    if (!next.isValid()) return;
                    value = next.name(next.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb);
                } else if (v.type == "bool") {
                    value = QInputDialog::getItem(this, v.key, tr("Value"), {"true","false"}, value == "false", false, &ok);
                } else {
                    value = QInputDialog::getMultiLineText(this, v.key, v.type.endsWith("array")
                        ? tr("Items as a JSON list of strings") : tr("Android resource value, including any escape sequences"), value, &ok);
                }
                if (!ok) return;
                if (value == v.text) edits.values.remove(index);
                else edits.values[index] = value;
            }
        }
        notice->hide();
        refreshResources();
    });
    refresh();
    return page;
}

void ApplicationDialog::refreshResources()
{
    resources->clear();
    const auto term = filter->text();
    const bool images = type->currentIndex() == 5;
    const auto qualifier = locale->currentData().toString();
    locale->setEnabled(!images);
    resources->setColumnHidden(2, !images && qualifier.isEmpty());
    resources->setHeaderLabels(images ? QStringList{tr("Image"),tr("Folder"),tr("File")}
        : QStringList{tr("Name"),tr("Default"),qualifier});
    int count = 0, missing = 0;
    if (images) {
        for (auto it = p.images.cbegin(); it != p.images.cend(); ++it) {
            for (const auto &path : *it) {
                if (!path.contains(term, Qt::CaseInsensitive) && !it.key().contains(term, Qt::CaseInsensitive)) continue;
                if (++count > limit) continue;
                auto item = new QTreeWidgetItem(resources, {it.key(), path.section('/',1,1), path.section('/',2)});
                item->setData(0, Qt::UserRole, path);
                item->setData(0, Qt::UserRole + 1, it.key());
                item->setToolTip(0, path);
                if (edits.replacements.contains(path)) {
                    item->setIcon(0, QPixmap::fromImage(edits.replacements.value(path).scaled(32,32,Qt::KeepAspectRatio)));
                    item->setForeground(0, palette().link());
                } else if (!path.endsWith(".xml") && safePath(p.root,path)) {
                    QImageReader reader(p.root + '/' + path);
                    reader.setScaledSize(QSize(32,32));
                    const auto image = reader.read();
                    if (!image.isNull()) item->setIcon(0,QPixmap::fromImage(image));
                } else item->setIcon(0,Studio::icon("code"));
            }
        }
    } else {
        const auto kind = QStringList{"string","color","bool","integer","array"}.at(type->currentIndex());
        QMap<QString, int> defaults, selected;
        for (int i = 0; i < p.values.size(); ++i) {
            const auto &v = p.values.at(i);
            if (v.type != kind && !(kind == "array" && v.type.endsWith("-array"))) continue;
            if (v.qualifier.isEmpty()) defaults.insert(v.key, i);
            if (v.qualifier == qualifier) selected.insert(v.key,i);
        }
        auto rows = selected;
        if (kind == "string" && !qualifier.isEmpty()) {
            for (auto it = defaults.cbegin(); it != defaults.cend(); ++it)
                if (!selected.contains(it.key())) rows[it.key()] = -1;
        }
        for (auto it = rows.cbegin(); it != rows.cend(); ++it) {
            const auto base = defaults.value(it.key(), -1);
            const int index = *it;
            const auto &v = p.values.at(index >= 0 ? index : base);
            const auto original = base < 0 ? QString() : edits.values.value(base,p.values.at(base).text);
            const auto translated = edits.translationsToAdd.value(qualifier).value(it.key());
            const auto text = index < 0 ? (translated.isNull() ? tr("Missing") : translated) : edits.values.value(index, v.text);
            if (!it.key().contains(term, Qt::CaseInsensitive) && !text.contains(term, Qt::CaseInsensitive)
                    && !original.contains(term, Qt::CaseInsensitive)) continue;
            if (index < 0 && translated.isNull()) ++missing;
            if (++count > limit) continue;
            auto item = new QTreeWidgetItem(resources, {v.key, original, text});
            item->setData(0, Qt::UserRole, v.path);
            item->setData(0, Qt::UserRole + 1, "@" + kind + "/" + v.key);
            item->setData(1, Qt::UserRole, v.line);
            item->setData(2, Qt::UserRole, index);
            item->setToolTip(0, v.path);
            item->setToolTip(1, original.toHtmlEscaped());
            item->setToolTip(2, text.toHtmlEscaped());
            if (index < 0) item->setForeground(2, Studio::muted());
            if (edits.values.contains(index) || !translated.isNull()) item->setForeground(0, palette().link());
            if (kind == "color" && QColor::isValidColorName(text)) {
                QPixmap color(18,18);
                color.fill(QColor(text));
                item->setIcon(0,color);
            }
        }
    }
    resourceHint->setText(tr("%1 of %2 shown").arg(qMin(count,limit)).arg(count)
        + (missing ? tr("   ·   %1 missing translations").arg(missing) : QString())
        + (images ? tr("   ·   Filter by “splash” to find splash artwork.") : tr("   ·   Double-click to edit the selected configuration.")));
    if (count) resources->setCurrentItem(resources->topLevelItem(0));
}

QWidget *ApplicationDialog::manifestEditor()
{
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 4, 4);
    auto query = search(tr("Filter components, intent filters, metadata or permissions"));
    layout->addWidget(query);
    auto tree = table({tr("Declaration"),tr("Name or action"),tr("Details")}, tr("Manifest entries"));
    tree->setColumnWidth(1,270);
    tree->setRootIsDecorated(true);
    layout->addWidget(tree,1);
    layout->addWidget(note(tr("Double-click a component to edit its label, enabled state or metadata. Intent filters and exported status are shown for review.")));
    auto buttons = new QHBoxLayout;
    auto add = new QPushButton(tr("Add permission…"));
    auto remove = new QPushButton(tr("Remove permission"));
    auto open = new QPushButton(tr("Open source"));
    buttons->addWidget(add);
    buttons->addWidget(remove);
    buttons->addStretch();
    buttons->addWidget(open);
    layout->addLayout(buttons);
    auto refresh = [this,tree,query] {
        tree->clear();
        for (int i = 1; i < p.manifest.size(); ++i) {
            const auto &tag = p.manifest.at(i);
            QStringList details;
            for (auto a = tag.attributes.cbegin(); a != tag.attributes.cend(); ++a) {
                if (a.key() != "android:name") details << a.key().section(':',-1) + "=" + a.value();
            }
            const auto changed = edits.attributes.value(i);
            for (auto a = changed.cbegin(); a != changed.cend(); ++a) {
                details.removeIf([&](const QString &s) { return s.startsWith(a.key() + "="); });
                details << a.key() + "=" + a.value();
            }
            auto name = tag.attr("name");
            if (tag.name == "application" && name.isEmpty()) name = p.id;
            if (tag.parent >= 0 && p.manifest[tag.parent].name == "intent-filter") {
                const int owner = p.manifest[tag.parent].parent;
                if (owner >= 0) details.prepend(p.manifest[owner].attr("name"));
            }
            auto row = new QTreeWidgetItem(tree,{tag.name, name, details.join("  ·  ")});
            row->setData(0, Qt::UserRole, i);
            for (int c = 0; c < 3; ++c) row->setToolTip(c,row->text(c).toHtmlEscaped());
            if (edits.removedPermissions.contains(i)) {
                row->setText(2,tr("Marked for removal"));
                row->setForeground(2,Studio::error());
            } else if (!changed.isEmpty()) row->setForeground(0,palette().link());
        }
        for (const auto &entry : std::as_const(edits.permissions)) {
            auto row = new QTreeWidgetItem(tree,{"uses-permission",entry,tr("Added")});
            row->setData(0, Qt::UserRole,-1);
            row->setForeground(0,palette().link());
        }
        filterRows(tree,query->text());
    };
    connect(query, &QLineEdit::textChanged, tree, [tree](const QString &text) { filterRows(tree,text); });
    connect(tree, &QTreeWidget::currentItemChanged, this, [this,remove,open](QTreeWidgetItem *item) {
        const int i = item ? item->data(0, Qt::UserRole).toInt() : -1;
        remove->setEnabled(item && (item->text(0) == "uses-permission" || item->text(0) == "uses-permission-sdk-23"));
        remove->setText(edits.removedPermissions.contains(i) ? tr("Undo removal") : tr("Remove permission"));
        open->setEnabled(i >= 0);
    });
    remove->setEnabled(false);
    open->setEnabled(false);
    connect(add, &QPushButton::clicked, this, [this,refresh,query] {
        auto value = QInputDialog::getText(this,tr("Add permission"),tr("Permission name"), QLineEdit::Normal,"android.permission.").trimmed();
        if (value.isEmpty() || value == "android.permission.") return;
        edits.permissions << value;
        query->clear();
        refresh();
    });
    connect(remove, &QPushButton::clicked, this, [this,tree,refresh] {
        if (auto item = tree->currentItem()) {
            int i = item->data(0, Qt::UserRole).toInt();
            if (i < 0) edits.permissions.removeOne(item->text(1));
            else if (!edits.removedPermissions.remove(i)) edits.removedPermissions.insert(i);
            refresh();
        }
    });
    connect(open, &QPushButton::clicked, this, [this,tree] {
        if (auto item = tree->currentItem()) goTo("AndroidManifest.xml", p.manifest.value(item->data(0, Qt::UserRole).toInt()).line);
    });
    connect(tree, &QTreeWidget::itemActivated, this, [this,refresh](QTreeWidgetItem *row,int) {
        int i = row->data(0, Qt::UserRole).toInt();
        if (i < 0) return;
        const auto &tag = p.manifest[i];
        QStringList keys;
        if (tag.name == "meta-data") keys << (tag.attr("resource").isEmpty() ? "value" : "resource");
        else if (QStringList{"activity","activity-alias","receiver","service","provider"}.contains(tag.name))
            keys << "label" << "enabled";
        else if (tag.name == "application") keys << "theme";
        else { goTo("AndroidManifest.xml",tag.line); return; }
        bool ok = true;
        const auto key = keys.size() == 1 ? keys.first() : QInputDialog::getItem(this,tag.name,tr("Attribute"),keys,0,false,&ok);
        if (!ok) return;
        const auto prior = edits.attributes.value(i).value(key,tag.attr(key));
        QString value;
        if (key == "enabled") value = QInputDialog::getItem(this,tag.name,key,{"true","false"},prior == "false",false,&ok);
        else value = QInputDialog::getText(this,tag.name,key,QLineEdit::Normal,prior,&ok);
        if (!ok || value.isEmpty()) return;
        if (value == tag.attr(key)) edits.attributes[i].remove(key);
        else edits.attributes[i][key] = value;
        refresh();
    });
    refresh();
    return page;
}

QWidget *ApplicationDialog::network()
{
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->addWidget(note(tr("Network security declarations"), true));
    layout->addWidget(note(tr("Read-only report of declared settings. Domain rules can inherit from their parent. Native libraries and runtime behavior are outside this report.")));
    auto tree = table({tr("Scope"),tr("Setting"),tr("Value")}, tr("Network security"));
    tree->setColumnWidth(1, 180);
    for (const auto &policy : p.policies) {
        auto item = new QTreeWidgetItem(tree,{policy.scope,policy.title,policy.detail});
        item->setData(0,Qt::UserRole,policy.path);
        item->setData(1,Qt::UserRole,policy.line);
        for (int i = 0; i < 3; ++i) item->setToolTip(i, (item->text(i) + "\n" + policy.path).toHtmlEscaped());
        if (policy.detail.contains(tr("expired"))) item->setForeground(2,Studio::error());
    }
    layout->addWidget(tree,1);
    const auto ref = p.manifest.at(p.app).attr("networkSecurityConfig");
    if (ref.isEmpty()) layout->addWidget(note(tr("No network security configuration is linked in the manifest. Platform defaults can depend on the target SDK.")));
    else if (p.policies.size() == 3) layout->addWidget(note(tr("No readable policy entries found for %1. Inspect the XML source.").arg(ref)));
    auto copy = new QPushButton(Studio::icon("save_as"), tr("Export report…"));
    layout->addWidget(copy,0,Qt::AlignRight);
    connect(tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item, int) {
        goTo(item->data(0,Qt::UserRole).toString(), item->data(1,Qt::UserRole).toInt());
    });
    connect(copy, &QPushButton::clicked, this, [this] {
        const auto target = QFileDialog::getSaveFileName(this,tr("Export report"),"network-report.json","JSON (*.json)");
        if (target.isEmpty()) return;
        QJsonArray policies;
        for (const auto &v : p.policies)
            policies.append(QJsonObject{{"scope",v.scope},{"setting",v.title},{"value",v.detail},{"path",v.path},{"line",v.line}});
        auto data = QJsonDocument(QJsonObject{{"package",p.id},{"targetSdk",p.settings.value("targetSdkVersion")},{"declarations",policies}}).toJson();
        QSaveFile file(target);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) message(file.errorString());
    });
    return page;
}

void ApplicationDialog::message(const QString &text)
{
    notice->setText(text);
    notice->show();
}

Edits ApplicationDialog::collect() const
{
    Edits result = edits;
    if (label->text() != localName(p.label()) || (allNames->isEnabled() && allNames->isChecked()))
        result.label = label->text().trimmed();
    result.translations = allNames->isChecked();
    result.syncLauncher = syncLauncher->isChecked();
    result.launcher = launcher->currentData().toInt();
    result.package = package->text().trimmed();
    for (auto it = fields.cbegin(); it != fields.cend(); ++it) {
        if (it.value()->isEnabled() && it.value()->text() != p.settings.value(it.key()))
            result.settings[it.key()] = it.value()->text().trimmed();
    }
    return result;
}

void ApplicationDialog::goTo(const QString &path, int line)
{
    auto data = collect();
    if ((!data.label.isNull() || !data.settings.isEmpty() || data.package != p.id || !data.values.isEmpty()
         || !data.icon.source.isNull() || !data.attributes.isEmpty() || !data.permissions.isEmpty() || data.launcher >= 0
         || !data.removedPermissions.isEmpty() || !data.replacements.isEmpty() || !data.translationsToAdd.isEmpty())
        && QMessageBox::question(this,tr("Leave application properties"),tr("Discard pending changes and open the source?"),
                                 QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Discard) return;
    sourcePath = path;
    sourceLine = line;
    accept();
}

void ApplicationDialog::preset(bool save)
{
    const auto filter = tr("Application preset (*.json)");
    if (save) {
        const auto data = collect();
        QJsonObject json{{"format", "apkstudio-1"}};
        if (!data.label.isNull()) {
            json["name"] = data.label;
            json["translations"] = data.translations;
        }
        for (auto it = data.settings.cbegin(); it != data.settings.cend(); ++it) json[it.key()] = it.value();
        const auto &icon = data.icon;
        if (!icon.source.isNull()) {
            QBuffer png;
            png.open(QIODevice::WriteOnly);
            const auto source = qMax(icon.source.width(), icon.source.height()) > 1024
                ? icon.source.scaled(1024, 1024, Qt::KeepAspectRatio, Qt::SmoothTransformation) : icon.source;
            if (!source.save(&png, "PNG"))
                return message(tr("Cannot encode the artwork."));
            json["icon"] = QJsonObject{{"png", QString::fromLatin1(png.data().toBase64())},
                {"background", icon.background.name(QColor::HexArgb)}, {"padding", icon.padding},
                {"fill", icon.fill}, {"round", icon.round}, {"adaptive", icon.adaptive}, {"mono", icon.monochrome}};
        }
        if (json.size() == 1) return message(tr("Change the name, version, SDK or artwork to save a preset."));
        const auto path = QFileDialog::getSaveFileName(this, tr("Save preset"), "application.json", filter);
        if (path.isEmpty()) return;
        QSaveFile file(path);
        const auto bytes = QJsonDocument(json).toJson();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            return message(file.errorString());
        return message(tr("Saved the changed name, version, SDK or artwork settings. Project-specific edits stay here."));
    }

    const auto path = QFileDialog::getOpenFileName(this, tr("Load preset"), {}, filter);
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return message(file.errorString());
    if (file.size() > 12 * 1024 * 1024) return message(tr("Preset exceeds 12 MB."));
    const auto json = QJsonDocument::fromJson(file.readAll()).object();
    if (json.value("format").toString() != "apkstudio-1") return message(tr("Unsupported preset format."));
    if (json.contains("icon")) {
        const auto icon = json.value("icon").toObject();
        const auto image = QImage::fromData(QByteArray::fromBase64(icon.value("png").toString().toLatin1()), "PNG");
        QColor bg(icon.value("background").toString());
        if (image.isNull() || !bg.isValid()) return message(tr("Invalid preset artwork."));
        edits.icon.source = image;
        color = bg;
        color.setAlpha(255);
        transparent->setChecked(!bg.alpha());
        padding->setValue(icon.value("padding").toInt(10));
        fill->setChecked(icon.value("fill").toBool());
        round->setChecked(!round->isEnabled() || icon.value("round").toBool());
        adaptive->setChecked(icon.value("adaptive").toBool());
        mono->setChecked(icon.value("mono").toBool());
    }
    if (json.value("name").isString() && !label->isReadOnly()) {
        label->setText(json.value("name").toString());
        allNames->setChecked(allNames->isEnabled() && json.value("translations").toBool());
    }
    for (auto it = fields.cbegin(); it != fields.cend(); ++it) {
        if (it.value()->isEnabled() && json.value(it.key()).isString()) it.value()->setText(json.value(it.key()).toString());
    }
    updatePreview();
    message(tr("Loaded compatible preset values. Review changes before applying."));
}

void ApplicationDialog::review(bool commit, bool rebuild, bool undo, bool batch)
{
    auto data = collect();
    if (!undo && !label->isReadOnly() && label->text().trimmed().isEmpty() && !p.label().isEmpty())
        return message(tr("Enter an application name."));
    if (!undo && !batch && data.package.isEmpty()) return message(tr("Enter a package name."));
    QStringList roots{p.root};
    if (batch) {
        if (data.label.isNull() && data.icon.source.isNull() && data.settings.isEmpty())
            return message(tr("Change the name, icon, version or SDK before applying to other projects."));
        QDialog selector(this);
        selector.setWindowTitle(tr("Apply to open projects"));
        selector.resize(520, 360);
        auto layout = Studio::dialogLayout(&selector);
        layout->addWidget(note(tr("Choose saved projects to receive the changed name, icon, version and SDK settings. Other pending edits will be discarded when you apply.")));
        auto list = new QListWidget;
        for (const auto &root : projects) {
            auto row = new QListWidgetItem(QDir::toNativeSeparators(root), list);
            row->setCheckState(root == p.root ? Qt::Checked : Qt::Unchecked);
        }
        layout->addWidget(list);
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setText(tr("Preview changes"));
        connect(buttons, &QDialogButtonBox::accepted, &selector, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &selector, &QDialog::reject);
        layout->addWidget(buttons);
        if (!selector.exec()) return;
        roots.clear();
        for (int i = 0; i < list->count(); ++i)
            if (list->item(i)->checkState() == Qt::Checked) roots << projects.at(i);
        if (roots.isEmpty()) return message(tr("Select at least one project."));
        Edits portable;
        portable.label = data.label;
        portable.translations = data.translations;
        portable.settings = data.settings;
        portable.icon = data.icon;
        data = portable;
    }

    QList<Plan> plans;
    QString why;
    auto result = ToolTask::run(this, tr("Preparing preview…"), [&](const ToolTask::Progress &report) {
        for (int i = 0; i < roots.size(); ++i) {
            if (QThread::currentThread()->isInterruptionRequested()) return false;
            const auto &root = roots.at(i);
            report(100 * i / roots.size(), QDir(root).dirName());
            Plan next;
            if (undo) {
                if (!restorePlan(root, next, why)) return false;
                next.warnings.prepend(tr("Restoring the last change discards any pending edits in this dialog."));
            } else {
                Project other;
                if (root != p.root && !load(root, other, why)) return false;
                if (!plan(root == p.root ? p : other, data, next, why)) {
                    why.prepend(QDir(root).dirName() + " — ");
                    return false;
                }
            }
            if (!next.changes.isEmpty()) plans << next;
        }
        return true;
    });
    if (result == ToolTask::Cancelled) return;
    if (result != ToolTask::Succeeded) return message(why);
    if (plans.isEmpty()) return message(tr("No changes to preview."));
    notice->hide();
    QString verb;
    if (commit) verb = undo ? tr("Restore") : rebuild ? tr("Apply and build") : tr("Apply changes");
    if (!showPreview(plans, verb) || !commit) return;
    // Once writes start, let the transaction finish or roll back as a unit.
    auto saved = ToolTask::run(this, undo ? tr("Restoring files…") : tr("Applying changes…"),
        [&](const ToolTask::Progress &) { return Application::apply(plans, why); }, false);
    if (saved != ToolTask::Succeeded) return message(why);
    applied = plans;
    build = rebuild;
    accept();
}

bool ApplicationDialog::showPreview(const QList<Plan> &plans, const QString &verb)
{
    QDialog dialog(this);
    dialog.setObjectName("ApplicationReview");
    dialog.setWindowTitle(tr("Review changes"));
    dialog.resize(1040, 640);
    auto layout = Studio::dialogLayout(&dialog);
    auto files = new QListWidget;
    files->setAccessibleName(tr("Changed files"));
    files->setTextElideMode(Qt::ElideMiddle);
    QStringList warnings;
    for (int i = 0; i < plans.size(); ++i) {
        const auto &plan = plans.at(i);
        for (const auto &warning : plan.warnings)
            warnings << (plans.size() > 1 ? QDir(plan.root).dirName() + " — " : QString()) + warning;
        for (auto it = plan.changes.cbegin(); it != plan.changes.cend(); ++it) {
            QString prefix = it->remove ? "−  " : it->existed ? "~  " : "+  ";
            if (plans.size() > 1) prefix += QDir(plan.root).dirName() + '/';
            auto row = new QListWidgetItem(prefix + it.key(), files);
            row->setToolTip(plan.root + "/" + it.key());
            row->setData(Qt::UserRole, i);
            row->setData(Qt::UserRole + 1, it.key());
        }
    }
    const auto count = files->count() == 1 ? tr("1 file") : tr("%1 files").arg(files->count());
    const auto scope = plans.size() == 1 ? QDir(plans.first().root).dirName() : tr("%1 projects").arg(plans.size());
    layout->addWidget(note(scope + "  ·  " + count, true));
    if (!warnings.isEmpty()) {
        auto text = new QPlainTextEdit(warnings.join('\n'));
        text->setReadOnly(true);
        text->setMaximumHeight(78);
        layout->addWidget(text);
    }
    auto split = new QSplitter;
    split->addWidget(files);
    auto pane = new QStackedWidget;
    auto diff = new QPlainTextEdit;
    diff->setAccessibleName(tr("Removed and added lines"));
    diff->setFont(Studio::editorFont());
    diff->setReadOnly(true);
    diff->setLineWrapMode(QPlainTextEdit::NoWrap);
    pane->addWidget(diff);
    auto pictures = new QWidget;
    auto pair = new QHBoxLayout(pictures);
    auto before = new QLabel;
    auto after = new QLabel;
    for (auto image : {before, after}) {
        image->setAlignment(Qt::AlignCenter);
        pair->addWidget(image);
    }
    pane->addWidget(pictures);
    split->addWidget(pane);
    split->setSizes({280, 730});
    layout->addWidget(split, 1);
    auto path = note({});
    path->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(path);
    connect(files, &QListWidget::currentItemChanged, &dialog, [=, &plans](QListWidgetItem *item) {
        if (!item) return;
        const auto &plan = plans.at(item->data(Qt::UserRole).toInt());
        const auto name = item->data(Qt::UserRole + 1).toString();
        const auto &change = plan.changes.constFind(name).value();
        path->setText(item->toolTip());
        if (!name.endsWith(".xml") && !name.endsWith(".smali") && !name.endsWith(".yml")) {
            pane->setCurrentWidget(pictures);
            auto show = [](QLabel *target, const QByteArray &bytes, const QString &absent) {
                const auto image = QImage::fromData(bytes);
                if (image.isNull()) target->setText(absent);
                else target->setPixmap(QPixmap::fromImage(image.scaled(190,190,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
            };
            show(before, change.before, tr("New image"));
            show(after, change.after, tr("Removed"));
            path->setText(path->text() + tr("    %1 → %2 bytes").arg(change.before.size()).arg(change.after.size()));
            return;
        }
        pane->setCurrentWidget(diff);
        auto lines = [](const QByteArray &bytes) {
            return bytes.isEmpty() ? QStringList() : QString::fromUtf8(bytes).replace("\r\n", "\n").split('\n');
        };
        const auto old = lines(change.before), next = lines(change.after);
        QStringList result;
        int a = 0, b = 0;
        while (a < old.size() || b < next.size()) {
            if (a < old.size() && b < next.size() && old[a] == next[b]) { ++a; ++b; continue; }
            if (result.isEmpty() || (a && b && old[a-1] == next[b-1]))
                result << QString("@@ −%1  +%2 @@").arg(a+1).arg(b+1);
            // Look ahead a short distance to resynchronize after insertions and deletions.
            int drop = a < old.size(), add = b < next.size();
            for (int d = 1; d <= 24 && drop && add; ++d) {
                if (a+d < old.size() && old[a+d] == next[b]) { drop = d; add = 0; }
                else if (b+d < next.size() && old[a] == next[b+d]) { drop = 0; add = d; }
            }
            while (drop--) result << "-  " + old[a++];
            while (add--) result << "+  " + next[b++];
        }
        diff->setPlainText(result.join('\n'));
        QList<QTextEdit::ExtraSelection> highlights;
        for (auto block = diff->document()->begin(); block.isValid() && highlights.size() < 1000; block = block.next()) {
            const auto line = block.text();
            if (!line.startsWith('-') && !line.startsWith('+')) continue;
            QTextEdit::ExtraSelection mark;
            mark.cursor = QTextCursor(block);
            mark.format.setProperty(QTextFormat::FullWidthSelection, true);
            auto shade = line.startsWith('-') ? Studio::error() : palette().highlight().color();
            shade.setAlpha(42);
            mark.format.setBackground(shade);
            highlights << mark;
        }
        diff->setExtraSelections(highlights);
    });
    files->setCurrentRow(0);
    auto actions = new QDialogButtonBox;
    if (verb.isEmpty()) actions->addButton(QDialogButtonBox::Close);
    else {
        if (!plans.first().restoring)
            layout->addWidget(note(tr("Each project keeps one local backup. Applying replaces its previous backup.")));
        actions->addButton(QDialogButtonBox::Cancel);
        actions->addButton(verb, QDialogButtonBox::AcceptRole);
    }
    connect(actions, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(actions, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(actions);
    return dialog.exec() == QDialog::Accepted;
}
