#include "studio.h"
#include <QAction>
#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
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
// Keep the vectors in the application. Rasterize at the target screen's pixel
// density, including when the window moves between monitors or changes theme.
class Symbol final : public QIconEngine
{
public:
    explicit Symbol(const QString &name) : m_Name(name) {}
    QIconEngine *clone() const override { return new Symbol(m_Name); }

    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
    {
        p->drawPixmap(rect, scaledPixmap(rect.size(), mode, state, p->device()->devicePixelRatioF()));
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

// Qt centers text using the full line box, which leaves short toolbar
// labels below the icon. Align their capitals with the center of the SVG.
class LabelButton final : public QToolButton
{
public:
    using QToolButton::QToolButton;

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
        option.icon = {};
        option.text.clear();
        painter.drawComplexControl(QStyle::CC_ToolButton, option);

        const auto size = option.iconSize;
        const QFontMetricsF metrics(font(), painter.device());
        const int gap = 5;
        const int width = size.width() + gap + qCeil(metrics.horizontalAdvance(text));
        const int left = property("launch").toBool() ? 13 : (rect().width() - width) / 2;
        const int center = height() / 2;
        QRect image(left, center - size.height() / 2, size.width(), size.height());
        image = QStyle::visualRect(layoutDirection(), rect(), image);
        icon.paint(&painter, image, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled,
                   isChecked() ? QIcon::On : QIcon::Off);
        painter.setPen(option.palette.buttonText().color());
        const int x = isRightToLeft() ? rect().width() - left - width : left + size.width() + gap;
        painter.drawText(QPointF(x, center + metrics.capHeight() / 2), text);
    }
};

class StudioStyle final : public QProxyStyle
{
public:
    StudioStyle() : QProxyStyle("Fusion") {}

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
        if (element == PE_IndicatorTabClose) {
            if (option->state & State_MouseOver) {
                painter->fillRect(option->rect, option->palette.alternateBase());
            }
            Studio::icon("close").paint(painter, option->rect);
            return;
        }
        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }
};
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
        {"apk", "package_2"}, {"smali", "integration_instructions"}, {"java", "code"},
        {"kt", "code"}, {"xml", "code"}, {"json", "data_object"}, {"js", "data_object"},
        {"yml", "tune"}, {"yaml", "tune"}, {"properties", "tune"}, {"png", "image"},
        {"jpg", "image"}, {"jpeg", "image"}, {"gif", "image"}, {"webp", "image"},
        {"dex", "memory"}, {"so", "memory"}, {"jar", "deployed_code"}, {"txt", "description"}
    };
    return icon(types.value(file.suffix().toLower(), "draft"));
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
}

void Studio::applyTheme(bool dark)
{
    qApp->styleHints()->setColorScheme(dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
    // Use a deeper green on light surfaces to keep small icons and links legible.
    const QString green = "#3ddc84";
    const QMap<QString, QString> colors{
        {"@chrome", dark ? "#2b2e2c" : "#f3f5f4"}, {"@panel", dark ? "#252826" : "#f8faf9"},
        {"@base", dark ? "#1e201f" : "#ffffff"}, {"@text", dark ? "#e3e6e4" : "#242925"},
        {"@muted", dark ? "#abb4ae" : "#59645e"}, {"@disabled", dark ? "#777f7a" : "#939c96"},
        {"@edge", dark ? "#393e3b" : "#dce2de"}, {"@border", dark ? "#4d5550" : "#c3cdc7"},
        {"@hover", dark ? "#383c3a" : "#e8eeeb"}, {"@selection", dark ? "#284939" : "#d4f4e2"},
        {"@accent", dark ? green : "#006b39"}, {"@primary", dark ? green : "#00743d"},
        {"@onPrimary", dark ? "#092b19" : "#ffffff"}, {"@actionHover", dark ? "#62e69d" : "#005e32"}
    };
    QPalette palette = qApp->style()->standardPalette();
    palette.setColor(QPalette::Window, QColor(colors["@chrome"]));
    palette.setColor(QPalette::Button, QColor(colors["@panel"]));
    palette.setColor(QPalette::Base, QColor(colors["@base"]));
    palette.setColor(QPalette::AlternateBase, QColor(colors["@panel"]));
    palette.setColor(QPalette::ToolTipBase, QColor(colors["@base"]));
    palette.setColor(QPalette::Mid, QColor(colors["@border"]));
    palette.setColor(QPalette::Midlight, QColor(colors["@edge"]));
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
        for (auto it = colors.cbegin(); it != colors.cend(); ++it) {
            style.replace(it.key(), it.value());
        }
        qApp->setStyleSheet(style);
    }
}
