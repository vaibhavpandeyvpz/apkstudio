#include "resourcepreview.h"
#include <QBuffer>
#include <QImageReader>
#include <QPainter>
#include <QSvgRenderer>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QRegularExpression>

namespace ResourcePreview {
static QString resolve(QString value, const QMap<QString,QString> &values)
{
    for (int n = 0; n < 12 && values.contains(value); ++n) value = values.value(value);
    return value;
}

QColor color(QString value, const QMap<QString,QString> &values)
{
    value = resolve(value.trimmed(), values);
    if (value=="@android:color/black") return Qt::black;
    if (value=="@android:color/white") return Qt::white;
    if (value=="@android:color/transparent") return Qt::transparent;
    if (value.startsWith('#') && value.size() == 5) {
        auto s = value.mid(1);
        value = "#";
        for (auto c : s) value += QString(2, c);
    }
    return QColor(value);
}

QImage render(const QByteArray &bytes, const QMap<QString,QString> &values, int size)
{
    if (bytes.isEmpty() || bytes.size() > 12 * 1024 * 1024) return {};
    if (!bytes.left(200).trimmed().startsWith('<') && !bytes.startsWith("\xef\xbb\xbf")) {
        QBuffer buf;
        buf.setData(bytes);
        buf.open(QIODevice::ReadOnly);
        QImageReader reader(&buf);
        const auto dim = reader.size();
        if (!dim.isValid() || qint64(dim.width()) * dim.height() > 24000000 || reader.format().startsWith("svg")) return {};
        reader.setScaledSize(dim.scaled(size, size, Qt::KeepAspectRatio));
        return reader.read();
    }
    if (bytes.size() > 1024*1024) return {};
    QXmlStreamReader xml(bytes);
    if (!xml.readNextStartElement()) return {};
    auto attr = [&](const QString &name) { return resolve(xml.attributes().value("android:" + name).toString(),values); };
    const auto root = xml.name().toString();
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    if (root == "vector") {
        const double width = attr("viewportWidth").toDouble(), height = attr("viewportHeight").toDouble();
        if (!(width > 0 && height > 0 && width <= 65536 && height <= 65536)) return {};
        QByteArray svg;
        QXmlStreamWriter out(&svg);
        out.writeStartElement("svg");
        out.writeDefaultNamespace("http://www.w3.org/2000/svg");
        out.writeAttribute("viewBox", QString("0 0 %1 %2").arg(width).arg(height));
        int paths = 0;
        while (!xml.atEnd()) {
            xml.readNext();
            if (!xml.isStartElement() || xml.name() != QStringLiteral("path")) continue;
            if (++paths > 500) return {};
            out.writeStartElement("path");
            out.writeAttribute("d", attr("pathData"));
            for (const QString part : {"fill", "stroke"}) {
                auto ink = color(attr(part+"Color"),values);
                if (part == "fill" && !ink.isValid() && !attr("fillColor").isEmpty()) ink = Qt::gray;
                out.writeAttribute(part, ink.isValid() ? ink.name() : "none");
                if (ink.isValid()) {
                    auto alpha = attr(part+"Alpha");
                    out.writeAttribute(part+"-opacity",QString::number(ink.alphaF() * (alpha.isEmpty() ? 1 : alpha.toDouble())));
                }
            }
            out.writeAttribute("stroke-width",QString::number(attr("strokeWidth").toDouble()));
            if (attr("fillType") == "evenOdd") out.writeAttribute("fill-rule","evenodd");
            out.writeEndElement();
        }
        out.writeEndElement();
        if (!paths || xml.hasError()) return {};
        QSvgRenderer renderer(svg);
        if (!renderer.isValid()) return {};
        QPainter p(&image);
        renderer.render(&p);
        return image;
    }
    if (root == "shape" || root == "selector") {
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && color(attr("color"),values).isValid()) {
                image.fill(color(attr("color"),values));
                return image;
            }
        }
        return {};
    }
    if (!root.endsWith("Layout") && !root.endsWith("View") && root != "merge" && root != "layout"
        && attr("layout_width").isEmpty()) return {};
    // A structural preview only. Do not instantiate Android widgets or execute project code.
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    std::function<void(QRectF,int)> draw = [&](QRectF box, int depth) {
        if (depth >= 24 || box.width() < 6 || box.height() < 6) { xml.skipCurrentElement(); return; }
        const auto name = xml.name().toString().section('.',-1);
        auto bg = color(attr("background"),values);
        if (!bg.isValid()) bg = name.contains("Button") ? Qt::lightGray : Qt::white;
        painter.setPen(Qt::gray);
        painter.setBrush(bg);
        painter.drawRoundedRect(box, 3,3);
        auto ink = color(attr("textColor"),values);
        painter.setPen(ink.isValid() ? ink : bg.lightness() > 125 ? Qt::black : Qt::white);
        auto title = attr("text");
        if (title.isEmpty()) title = attr("hint");
        if (title.isEmpty()) title = name;
        painter.drawText(box.adjusted(4,2,-4,-2), Qt::AlignTop|Qt::AlignHCenter,
                         painter.fontMetrics().elidedText(title,Qt::ElideRight,int(box.width())-8));
        const bool horizontal = name == "LinearLayout" && attr("orientation") != "vertical";
        auto area = box.adjusted(5,23,-5,-5);
        while (xml.readNextStartElement()) {
            auto child = area;
            const QString dimension = attr(horizontal ? "layout_width" : "layout_height");
            const auto available = horizontal ? area.width() : area.height();
            double extent = dimension == "match_parent" || dimension == "fill_parent" ? available :
                            dimension.chopped(2).toDouble();
            if (extent <= 0) extent = horizontal ? 100 : xml.name().endsWith(QStringLiteral("Layout")) ? 110 : 38;
            extent = qMin(available,extent);
            if (horizontal) { child.setWidth(extent); area.setLeft(child.right()+4); }
            else { child.setHeight(extent); area.setTop(child.bottom()+4); }
            draw(child,depth+1);
        }
    };
    draw(QRectF(0,0,size-1,size-1),0);
    return image;
}
}
