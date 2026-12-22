#include "studio.h"
#include <QAction>
#include <QApplication>
#include <QAbstractButton>
#include <QPushButton>
#include <QComboBox>
#include <QLineEdit>
#include <QTabBar>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QLabel>
#include <QVBoxLayout>
#include <QIconEngine>
#include <QPainter>
#include <QPixmapCache>
#include <QProxyStyle>
#include <QSettings>
#include <QStyleHints>
#include <QStyleOption>
#include <QStylePainter>
#include <QSvgRenderer>
#include <QToolButton>

namespace {
// Keep the visible capitals centered on the glyph. Qt normally centers the
// entire line, including the space it reserves below the baseline.
qreal labelBaseline(const QFontMetricsF &metrics, qreal center)
{
    return center + metrics.capHeight() / 2;
}

// Keep the vectors in the application. Rasterize at the target screen's pixel
// density, including when the window moves between monitors or changes theme.
class Symbol final : public QIconEngine
{
public:
    explicit Symbol(const QString &name) : m_Name(name) {}
    QIconEngine *clone() const override { return new Symbol(m_Name); }

    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
    {
        auto target = rect;
        // Embedded search actions paint into a separate tool button. Align
        // the glyph with the line edit without moving its cursor or hit area.
        const auto button = dynamic_cast<const QToolButton *>(p->device());
        if (button && qobject_cast<const QLineEdit *>(button->parentWidget())) {
            const QFontMetricsF metrics(button->parentWidget()->font(), p->device());
            const qreal center = (metrics.ascent() - metrics.descent()) / 2;
            target.translate(0, qRound(center - metrics.capHeight() / 2));
        }
        p->drawPixmap(target, scaledPixmap(rect.size(), mode, state, p->device()->devicePixelRatioF()));
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1);
    }

    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        const auto palette = qApp->palette();
        const QColor ink = mode == QIcon::Disabled ? palette.color(QPalette::Disabled, QPalette::ButtonText)
            : state == QIcon::On ? palette.color(QPalette::Link) : palette.color(QPalette::ButtonText);
        const QString key = QString("studio/%1/%2/%3x%4/%5").arg(m_Name, ink.name())
                                .arg(size.width()).arg(size.height()).arg(scale);
        QPixmap result;
        if (!QPixmapCache::find(key, &result)) {
            QFile svg(":/icons/material/" + m_Name + ".svg");
            if (!svg.open(QFile::ReadOnly)) {
                return {};
            }
            auto bytes = svg.readAll();
            bytes.replace("<path ", "<path fill=\"" + ink.name().toLatin1() + "\" ");
            QSvgRenderer renderer(bytes);
            result = QPixmap(size * scale);
            result.fill(Qt::transparent);
            QPainter painter(&result);
            renderer.render(&painter);
            painter.end();
            result.setDevicePixelRatio(scale);
            QPixmapCache::insert(key, result);
        }
        return result;
    }
private:
    QString m_Name;
};

class LabelButton final : public QToolButton
{
public:
    using QToolButton::QToolButton;

    QSize sizeHint() const override
    {
        if (property("launch").toBool()) {
            const int h = fontMetrics().height();
            return {qMax(146, fontMetrics().horizontalAdvance(text()) + 62), 2 * h + 33};
        }
        if (!property("selector").toBool()) {
            auto size = QToolButton::sizeHint();
            if (toolButtonStyle() == Qt::ToolButtonTextBesideIcon) size.rwidth() += shortcutWidth();
            return size;
        }
        const int padding = popupMode() == MenuButtonPopup ? 13 : 9;
        const int h = qMax(fontMetrics().height() + 12, 32);
        return {padding * 2 + iconSize().width() + 6 + fontMetrics().horizontalAdvance(text()) + arrowWidth(), h};
    }

    void paintEvent(QPaintEvent *event) override
    {
        QStyleOptionToolButton option;
        initStyleOption(&option);
        if (option.icon.isNull() || option.toolButtonStyle != Qt::ToolButtonTextBesideIcon) {
            QToolButton::paintEvent(event);
            return;
        }
        QStylePainter painter(this);
        const auto icon = option.icon;
        const auto text = option.text;
        const auto size = option.iconSize;
        const bool split = popupMode() == MenuButtonPopup;
        const int arrow = arrowWidth();
        option.icon = {};
        option.text.clear();
        // Let Qt handle focus, hover, keyboard and menu hit testing. Draw the
        // visible content together so the menu arrow never shifts the label.
        option.features &= ~(QStyleOptionToolButton::MenuButtonPopup | QStyleOptionToolButton::HasMenu);
        option.subControls = QStyle::SC_ToolButton;
        painter.drawComplexControl(QStyle::CC_ToolButton, option);

        const QFontMetricsF metrics(font(), painter.device());
        if (property("launch").toBool()) {
            const bool primary = property("primary").toBool() && isEnabled();
            const auto ink = option.palette.buttonText().color();
            const auto visual = [this](QRect r) { return QStyle::visualRect(layoutDirection(), rect(), r); };
            const int h = fontMetrics().height();
            const int y = (height() - h - 8) / 2;
            auto glyph = icon.pixmap(size, devicePixelRatioF(), isEnabled() ? QIcon::Normal : QIcon::Disabled);
            if (primary) {
                QPainter tint(&glyph);
                tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
                tint.fillRect(glyph.rect(), ink);
            }
            painter.drawPixmap(visual(QRect(14, y - 10, 20, 20)), glyph);
            auto bold = font();
            bold.setWeight(QFont::DemiBold);
            painter.setFont(bold);
            painter.setPen(ink);
            const auto title = visual(QRect(42, y - h / 2, width() - 54, h));
            const auto caption = QFontMetrics(bold).elidedText(text, Qt::ElideRight, title.width());
            const QFontMetricsF heading(bold, painter.device());
            const qreal start = isRightToLeft() ? title.right() - heading.horizontalAdvance(caption) : title.left();
            painter.drawText(QPointF(start, labelBaseline(heading, y)), caption);
            painter.setFont(font());
            if (!primary && isEnabled()) painter.setPen(Studio::muted());
            const auto detail = visual(QRect(14, y + h / 2 + 7, width() - 28, h));
            painter.drawText(detail, Qt::AlignVCenter | Qt::AlignLeading,
                             fontMetrics().elidedText(property("summary").toString(), Qt::ElideRight, detail.width()));
            return;
        }
        const int gap = 6;
        const int keys = shortcutWidth();
        const int width = size.width() + gap + qCeil(metrics.horizontalAdvance(text)) + keys;
        const int left = (rect().width() - arrow - width) / 2;
        const int center = height() / 2;
        QRect image(left, center - size.height() / 2, size.width(), size.height());
        image = QStyle::visualRect(layoutDirection(), rect(), image);
        const auto ink = option.palette.buttonText().color();
        if (split || property("primary").toBool()) {
            auto glyph = icon.pixmap(size, devicePixelRatioF());
            QPainter tint(&glyph);
            tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tint.fillRect(glyph.rect(), ink);
            tint.end();
            painter.drawPixmap(image, glyph);
        } else {
            icon.paint(&painter, image, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled,
                       isChecked() ? QIcon::On : QIcon::Off);
        }
        painter.setPen(ink);
        const int x = isRightToLeft() ? rect().width() - left - width + keys : left + size.width() + gap;
        painter.drawText(QPointF(x, labelBaseline(metrics, center)), text);
        if (keys) {
            const auto key = defaultAction()->shortcut().toString(QKeySequence::NativeText);
            const int h = qMin(height() - 6, fontMetrics().height() + 4);
            const QRect badge = QStyle::visualRect(layoutDirection(), rect(),
                QRect(left + width - keys + 12, center - h / 2, keys - 12, h));
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(option.palette.mid().color());
            painter.setBrush(option.palette.window());
            painter.drawRoundedRect(badge, 4, 4);
            painter.setPen(Studio::muted());
            painter.drawText(QPointF(badge.x() + 5, labelBaseline(metrics, center)), key);
        }
        if (!arrow) return;
        painter.setRenderHint(QPainter::Antialiasing);
        const int edge = isRightToLeft() ? arrow : rect().width() - arrow;
        if (split) {
            auto separator = ink;
            separator.setAlpha(70);
            painter.fillRect(edge, 7, 1, height() - 14, separator);
        }
        const qreal inset = split ? arrow / 2.0 : arrow / 2.0 + 5;
        const qreal cx = isRightToLeft() ? inset : rect().width() - inset;
        painter.setPen(QPen(ink, 1.55, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPolyline(QPolygonF{{cx - 3.5, center - 1.5}, {cx, center + 2.0}, {cx + 3.5, center - 1.5}});
    }
private:
    int shortcutWidth() const
    {
        if (!property("showShortcut").toBool() || !defaultAction() || defaultAction()->shortcut().isEmpty()) return 0;
        return 22 + fontMetrics().horizontalAdvance(defaultAction()->shortcut().toString(QKeySequence::NativeText));
    }

    int arrowWidth() const
    {
        if (!property("selector").toBool() || !menu()) return 0;
        return popupMode() == MenuButtonPopup ? 28 : 18;
    }
};

class StudioStyle final : public QProxyStyle
{
public:
    StudioStyle() : QProxyStyle("Fusion") {}

    void drawItemText(QPainter *painter, const QRect &rect, int flags, const QPalette &palette,
                      bool enabled, const QString &text, QPalette::ColorRole role) const override
    {
        // Stylesheet controls share this final text pass even when Qt draws
        // the icon itself. Keep its mnemonic, elision, focus and RTL logic.
        const auto widget = dynamic_cast<const QWidget *>(painter->device());
        const auto tabs = qobject_cast<const QTabBar *>(widget);
        const auto button = qobject_cast<const QAbstractButton *>(widget);
        const auto combo = qobject_cast<const QComboBox *>(widget);
        if ((tabs || button || combo) && (flags & Qt::AlignVCenter) && !text.isEmpty()
            && !text.contains('\n')) {
            const QFontMetricsF metrics(painter->font(), painter->device());
            // Tab icons use the inclusive QRect center. Buttons place the
            // center at half the height, one pixel lower on even rows.
            const int center = tabs ? rect.center().y() : rect.y() + rect.height() / 2;
            const qreal scale = painter->device()->devicePixelRatioF();
            const qreal iconCenter = qRound(center * scale) / scale;
            const qreal baseline = rect.y() + (rect.height() - metrics.height()) / 2 + metrics.ascent();
            // Fusion leaves a narrow gap on push buttons and a wider one on
            // tabs. Keep a similar gap for icon labels in either direction.
            int spacing = 0;
            if (tabs && !tabs->tabIcon(tabs->tabAt(rect.center())).isNull()) spacing = -2;
            if (auto push = qobject_cast<const QPushButton *>(button); push && !push->icon().isNull()) spacing = 2;
            painter->save();
            painter->translate(widget->isRightToLeft() ? -spacing : spacing,
                               labelBaseline(metrics, iconCenter) - baseline);
            QProxyStyle::drawItemText(painter, rect, flags, palette, enabled, text, role);
            painter->restore();
            return;
        }
        QProxyStyle::drawItemText(painter, rect, flags, palette, enabled, text, role);
    }

    QIcon standardIcon(StandardPixmap id, const QStyleOption *option, const QWidget *widget) const override
    {
        switch (id) {
        case SP_LineEditClearButton:
        case SP_TitleBarCloseButton:
        case SP_DockWidgetCloseButton: return Studio::icon("close");
        case SP_TitleBarNormalButton: return Studio::icon("new_window");
        case SP_MessageBoxWarning: return Studio::icon("warning");
        case SP_MessageBoxCritical: return Studio::icon("error");
        case SP_MessageBoxInformation: return Studio::icon("info");
        case SP_MessageBoxQuestion: return Studio::icon("help");
        case SP_DirIcon:
        case SP_DirClosedIcon: return Studio::icon("folder");
        case SP_DirOpenIcon: return Studio::icon("folder_open");
        case SP_FileIcon: return Studio::icon("draft");
        default: return QProxyStyle::standardIcon(id, option, widget);
        }
    }

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter,
                       const QWidget *widget) const override
    {
        if (element == PE_IndicatorCheckBox || element == PE_IndicatorRadioButton ||
            element == PE_IndicatorItemViewItemCheck) {
            const bool radio = element == PE_IndicatorRadioButton;
            const bool on = option->state & (State_On | State_NoChange);
            const bool enabled = option->state & State_Enabled;
            const auto &pal = option->palette;
            const auto accent = enabled ? pal.link().color() : pal.color(QPalette::Disabled, QPalette::Text);
            const auto outline = enabled && (option->state & (State_MouseOver | State_HasFocus))
                ? accent : pal.placeholderText().color();
            const auto r = QRectF(option->rect).adjusted(.75, .75, -.75, -.75);
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(QPen(on ? accent : outline, 1.25));
            painter->setBrush(on ? QBrush(accent) : pal.base());
            painter->drawRoundedRect(r, radio ? r.width() / 2 : 3, radio ? r.height() / 2 : 3);
            if (on) {
                const auto ink = pal.base().color();
                painter->setPen(QPen(ink, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                const auto c = r.center();
                if (radio) {
                    painter->setBrush(ink);
                    painter->drawEllipse(c, 2.1, 2.1);
                } else if (option->state & State_NoChange) {
                    painter->drawLine(c - QPointF(3, 0), c + QPointF(3, 0));
                } else {
                    painter->drawPolyline(QPolygonF{c + QPointF(-3.6, 0), c + QPointF(-1, 2.6), c + QPointF(3.8, -2.6)});
                }
            }
            painter->restore();
            return;
        }
        if (element == PE_IndicatorTabClose) {
            if (option->state & State_MouseOver) {
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);
                painter->setPen(Qt::NoPen);
                painter->setBrush(option->palette.mid());
                painter->drawRoundedRect(option->rect, 4, 4);
                painter->restore();
            }
            Studio::icon("close").paint(painter, option->rect);
            return;
        }
        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }
};
}

QFormLayout *Studio::form(QWidget *parent)
{
    auto layout = new QFormLayout(parent);
    layout->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    layout->setFormAlignment(Qt::AlignTop);
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    layout->setHorizontalSpacing(16);
    layout->setVerticalSpacing(QSettings().value("compact", false).toBool() ? 7 : 10);
    return layout;
}

QVBoxLayout *Studio::dialogLayout(QWidget *parent)
{
    auto layout = new QVBoxLayout(parent);
    const bool compact = QSettings().value("compact", false).toBool();
    const int inset = compact ? 12 : 18;
    layout->setContentsMargins(inset, inset, inset, inset);
    layout->setSpacing(compact ? 8 : 12);
    return layout;
}

QLabel *Studio::heading(const QString &text)
{
    auto label = new QLabel(text);
    label->setTextFormat(Qt::PlainText);
    label->setProperty("heading", true);
    label->setObjectName("SectionHeading");
    auto font = label->font();
    if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() + 1);
    label->setFont(font);
    return label;
}

void Studio::fieldError(QWidget *field, const QString &message)
{
    field->setAccessibleDescription(message);
    if (field->property("invalid").toBool() == !message.isEmpty()) return;
    field->setProperty("invalid", !message.isEmpty());
    field->style()->unpolish(field);
    field->style()->polish(field);
    field->update();
}

QIcon Studio::icon(const QString &name)
{
    static QHash<QString, QIcon> symbols;
    if (!symbols.contains(name)) {
        symbols.insert(name, QIcon(new Symbol(name)));
    }
    return symbols.value(name);
}

QIcon Studio::fileIcon(const QFileInfo &file)
{
    if (file.isDir()) {
        return icon("folder");
    }
    static const QHash<QString, QString> types{
        {"apk", "package_2"}, {"apks", "package_2"}, {"apkm", "package_2"},
        {"xapk", "package_2"}, {"aab", "package_2"}, {"smali", "integration_instructions"}, {"java", "code"},
        {"kt", "code"}, {"xml", "code"}, {"json", "data_object"}, {"js", "data_object"},
        {"yml", "tune"}, {"yaml", "tune"}, {"properties", "tune"}, {"png", "image"},
        {"jpg", "image"}, {"jpeg", "image"}, {"gif", "image"}, {"webp", "image"},
        {"dex", "memory"}, {"so", "memory"}, {"jar", "deployed_code"}, {"txt", "description"}
    };
    return icon(types.value(file.suffix().toLower(), "draft"));
}

QToolButton *Studio::selector(QWidget *parent)
{
    auto button = new LabelButton(parent);
    button->setProperty("selector", true);
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setIconSize(QSize(18, 18));
    button->setFocusPolicy(Qt::StrongFocus);
    return button;
}

QToolButton *Studio::button(QAction *action, QWidget *parent, bool withText)
{
    QToolButton *button = withText ? new LabelButton(parent) : new QToolButton(parent);
    button->setDefaultAction(action);
    button->setToolButtonStyle(withText ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
    button->setAccessibleName(action->iconText());
    button->setFocusPolicy(Qt::StrongFocus);
    button->setAutoRaise(true);
    return button;
}

bool Studio::dark()
{
    return qApp->palette().color(QPalette::Base).lightness() < 128;
}

QColor Studio::muted() { return qApp->palette().color(QPalette::PlaceholderText); }
QColor Studio::error() { return dark() ? QColor("#ff9297") : QColor("#b62b37"); }

QFont Studio::editorFont()
{
    QSettings settings;
    auto font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
#ifdef Q_OS_WIN
    font.setFamily("Consolas");
#endif
    font.setFamily(settings.value("editor_font", font.family()).toString());
    font.setPointSize(settings.value("editor_font_size", 11).toInt());
    font.setStyleHint(QFont::Monospace);
    font.setFixedPitch(true);
    return font;
}

void Studio::initialize()
{
    const bool systemDark = qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    qApp->setStyle(new StudioStyle);
#ifdef Q_OS_WIN
    auto ui = qApp->font();
    if (ui.pointSize() > 0 && ui.pointSize() < 10) {
        ui.setPointSize(10);
        qApp->setFont(ui);
    }
#endif
    applyTheme(QSettings().value("dark_theme", systemDark).toBool());
    QObject::connect(qApp->styleHints(),&QStyleHints::colorSchemeChanged,qApp,[](Qt::ColorScheme scheme) {
        if (!QSettings().contains("dark_theme") && scheme!=Qt::ColorScheme::Unknown)
            applyTheme(scheme==Qt::ColorScheme::Dark);
    });
}

QMap<QString, QString> Studio::themeColors(bool dark, int accent)
{
    // Use a deeper green on light surfaces to keep small icons and links legible.
    const QString green = "#3ddc84";
    QMap<QString, QString> colors{
        {"@chrome", dark ? "#25282a" : "#f1f3f4"}, {"@panel", dark ? "#222426" : "#f8f9fa"},
        {"@base", dark ? "#191b1d" : "#ffffff"}, {"@text", dark ? "#e3e6e4" : "#242925"},
        {"@muted", dark ? "#b2bac0" : "#57646c"}, {"@disabled", dark ? "#81898d" : "#858f96"},
        {"@edge", dark ? "#363b3d" : "#dce1e4"}, {"@border", dark ? "#4c5357" : "#c4ccd0"},
        {"@hover", dark ? "#32373a" : "#e9edef"}, {"@selection", dark ? "#284939" : "#d4f4e2"},
        {"@error", dark ? "#ff9297" : "#b62b37"},
        {"@scheme", dark ? "dark" : "light"},
        {"@accent", dark ? green : "#006b39"}, {"@primary", dark ? green : "#00743d"},
        {"@onPrimary", dark ? "#092b19" : "#ffffff"}, {"@actionHover", dark ? "#62e69d" : "#005e32"}
    };
    auto overlay = QColor(colors["@base"]);
    overlay.setAlpha(212);
    colors["@dropOverlay"] = overlay.name(QColor::HexArgb);
    if (accent>0 && accent<=3) {
        const QColor tint = (dark ? QStringList{"","#aab6ff","#55dbc9","#ffca73"} :
                                      QStringList{"","#424eb2","#006a62","#885200"}).at(accent);
        colors["@accent"] = colors["@primary"] = tint.name();
        colors["@actionHover"] = (dark ? tint.lighter(110) : tint.darker(115)).name();
        colors["@selection"] = (dark ? tint.darker(310) : QColor::fromHsl(tint.hslHue(),110,224)).name();
        colors["@onPrimary"] = dark ? "#141614" : "#ffffff";
    }
    return colors;
}

void Studio::applyTheme(bool dark)
{
    auto hints = qApp->styleHints();
    if (QSettings().contains("dark_theme")) hints->setColorScheme(dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
    else hints->setColorScheme(Qt::ColorScheme::Unknown);
    const auto colors = themeColors(dark, QSettings().value("accent").toInt());
    qApp->setProperty("reducedMotion", QSettings().value("reduce_motion", false).toBool());
    QPalette palette = qApp->style()->standardPalette();
    palette.setColor(QPalette::Window, QColor(colors["@chrome"]));
    palette.setColor(QPalette::Button, QColor(colors["@panel"]));
    palette.setColor(QPalette::Base, QColor(colors["@base"]));
    palette.setColor(QPalette::AlternateBase, QColor(colors["@panel"]));
    palette.setColor(QPalette::ToolTipBase, QColor(colors["@base"]));
    palette.setColor(QPalette::Mid, QColor(colors["@border"]));
    palette.setColor(QPalette::Midlight, QColor(colors["@edge"]));
    palette.setColor(QPalette::Light, QColor(colors["@edge"]));
    palette.setColor(QPalette::Dark, QColor(colors["@border"]));
    palette.setColor(QPalette::Shadow, QColor(colors["@border"]));
    palette.setColor(QPalette::Highlight, QColor(colors["@selection"]));
    palette.setColor(QPalette::PlaceholderText, QColor(colors["@muted"]));
    palette.setColor(QPalette::BrightText, dark ? QColor("#ff9297") : QColor("#b62b37"));
    palette.setColor(QPalette::Link, QColor(colors["@accent"]));
    palette.setColor(QPalette::LinkVisited, QColor(colors["@accent"]));
    palette.setColor(QPalette::Accent, QColor(colors["@accent"]));
    for (auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText,
                      QPalette::ToolTipText, QPalette::HighlightedText}) {
        palette.setColor(role, QColor(colors["@text"]));
        palette.setColor(QPalette::Disabled, role, QColor(colors["@disabled"]));
    }
    qApp->setPalette(palette);
    QFile sheet(":/studio.qss");
    if (sheet.open(QIODevice::ReadOnly)) {
        auto style = QString::fromUtf8(sheet.readAll());
        if (QSettings().value("compact", false).toBool()) {
            style += R"(
QToolBar { padding: 2px 4px; spacing: 1px; }
QToolBar#ToolWindows { padding: 3px; spacing: 3px; }
QToolBar#ToolWindows QToolButton { padding: 4px; }
QTreeView::item, QListView::item { padding: 2px; }
QLineEdit, QComboBox, QSpinBox { padding: 3px 7px; }
QComboBox, QSpinBox { padding-right: 26px; }
QListWidget#SettingsNav::item { padding: 6px 8px; }
QCheckBox, QRadioButton { padding: 2px 0; }
QWidget#TaskBar QPushButton { padding: 3px 9px; }
QPushButton { padding: 3px 9px; }
QTabWidget#Editors > QTabBar::tab { padding: 6px 8px 2px; }
QTabWidget#InspectorTabs QTabBar::tab { padding: 5px 9px 3px; }
QHeaderView::section { padding: 4px; }
)";
        }
        for (auto it = colors.cbegin(); it != colors.cend(); ++it) {
            style.replace(it.key(), it.value());
        }
        qApp->setStyleSheet(style);
    }
}
