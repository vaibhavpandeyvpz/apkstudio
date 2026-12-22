#include "applicationproject.h"
#include <QBuffer>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <QSvgRenderer>
#include <QXmlStreamReader>

namespace Application {
QImage readImage(const QString &path, QString &error)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    if (path.endsWith(".svg", Qt::CaseInsensitive) || reader.format() == "svg") {
        QSvgRenderer svg(path);
        if (!svg.isValid() || svg.defaultSize().isEmpty()) {
            error = QObject::tr("Invalid SVG image.");
            return {};
        }
        QImage image(svg.defaultSize().scaled(1024, 1024, Qt::KeepAspectRatio), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        svg.render(&painter);
        return image;
    }
    auto image = reader.read();
    if (image.isNull()) error = reader.errorString();
    return image;
}

static QImage fit(const QImage &source, QSize size, int padding, bool fill)
{
    QImage result(size, QImage::Format_ARGB32_Premultiplied);
    if (result.isNull() || source.isNull()) return {};
    result.fill(Qt::transparent);
    auto inner = size * ((100 - 2 * padding) / 100.0);
    const auto scaled = source.scaled(inner, fill ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QPainter painter(&result);
    painter.setClipRect(QRect(QPoint((size.width() - inner.width()) / 2, (size.height() - inner.height()) / 2), inner));
    painter.drawImage((size.width() - scaled.width()) / 2, (size.height() - scaled.height()) / 2, scaled);
    return result;
}

QImage render(const Branding &icon, int size, bool layer, bool mono)
{
    // A 108 dp adaptive layer includes the outer area reserved for motion.
    const int padding = layer ? 17 + icon.padding * 2 / 3 : icon.padding;
    auto image = fit(icon.source, {size, size}, padding, icon.fill);
    if (image.isNull()) return {};
    QPainter painter(&image);
    if (mono) {
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(image.rect(), Qt::white);
    } else if (!layer) {
        painter.setCompositionMode(QPainter::CompositionMode_DestinationOver);
        painter.fillRect(image.rect(), icon.background);
    }
    return image;
}

static bool encode(const Project &p, Plan &out, const QString &path, const QImage &image, QString &error)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, QFileInfo(path).suffix().toLatin1());
    if (!writer.write(image)) {
        error = QObject::tr("Cannot encode %1. %2").arg(path, writer.errorString());
        return false;
    }
    return stage(p, out, path, bytes, error);
}

bool icons(const Project &p, const Edits &edits, Plan &out, QMap<QString, QString> &attrs, QString &error)
{
    for (auto it = edits.replacements.cbegin(); it != edits.replacements.cend(); ++it) {
        const auto path = it.key();
        if (!safePath(p.root, path) || path.endsWith(".9.png") || path.endsWith(".xml")) {
            error = QObject::tr("Use the source editor for XML or nine-patch images.");
            return false;
        }
        const auto existing = readImage(p.root + '/' + path, error);
        if (existing.isNull() || !encode(p, out, path, fit(*it, existing.size(), 0, false), error)) return false;
    }
    const auto &icon = edits.icon;
    if (icon.source.isNull()) return true;
    // Use isolated resource names. Application artwork can also be used by
    // notifications, widgets or other activities and must not be overwritten.
    const auto type = p.icon.startsWith("@mipmap/") ? QString("mipmap") : QString("drawable");
    QString key = "studio_launcher";
    int n = 1;
    auto occupied = [&](const QString &base) {
        return QFileInfo::exists(p.root + "/res/values/" + base + ".xml")
            || p.valueIndex("@color/" + base + "_bg") >= 0 || p.images.contains("@" + type + "/" + base) || p.images.contains("@" + type + "/" + base + "_round")
            || p.images.contains("@drawable/" + base + "_fg") || p.images.contains("@drawable/" + base + "_mono");
    };
    while (occupied(key)) key = "studio_launcher_" + QString::number(++n);
    attrs["icon"] = "@" + type + "/" + key;
    const bool round = icon.round || !p.roundIcon.isEmpty();
    if (round) attrs["roundIcon"] = attrs.value("icon") + "_round";
    const QMap<QString, int> sizes{{"ldpi", 36}, {"mdpi", 48}, {"hdpi", 72}, {"xhdpi", 96}, {"xxhdpi", 144}, {"xxxhdpi", 192}};
    for (auto it = sizes.cbegin(); it != sizes.cend(); ++it) {
        const auto base = "res/" + type + "-" + it.key() + "/" + key;
        auto legacy = render(icon, *it);
        if (!encode(p, out, base + ".png", legacy, error)) return false;
        if (round) {
            QImage mask(legacy.size(), QImage::Format_ARGB32_Premultiplied);
            mask.fill(Qt::transparent);
            QPainter painter(&mask);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(Qt::white);
            painter.drawEllipse(QRectF(mask.rect()));
            painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
            painter.drawImage(0, 0, legacy);
            painter.end();
            if (!encode(p, out, base + "_round.png", mask, error)) return false;
        }
    }
    if (icon.adaptive) {
        const auto base = "res/drawable-xxxhdpi/" + key;
        const auto color = "<resources>\n    <color name=\"" + key + "_bg\">" + icon.background.name(QColor::HexRgb)
            + "</color>\n</resources>\n";
        if (!stage(p, out, "res/values/" + key + ".xml", color.toUtf8(), error)) return false;
        if (!encode(p, out, base + "_fg.png", render(icon, 432, true), error)) return false;
        if (icon.monochrome && !encode(p, out, base + "_mono.png", render(icon, 432, true, true), error)) return false;
        for (int version : {26, 33}) {
            if (version == 33 && !icon.monochrome) continue;
            const auto dir = "res/" + type + "-anydpi-v" + QString::number(version) + "/";
            QString xml = "<adaptive-icon xmlns:android=\"http://schemas.android.com/apk/res/android\">\n"
                          "    <background android:drawable=\"@color/" + key + "_bg\"/>\n"
                          "    <foreground android:drawable=\"@drawable/" + key + "_fg\"/>\n";
            if (version == 33) xml += "    <monochrome android:drawable=\"@drawable/" + key + "_mono\"/>\n";
            xml += "</adaptive-icon>\n";
            if (!stage(p, out, dir + key + ".xml", xml.toUtf8(), error)) return false;
            if (round && !stage(p, out, dir + key + "_round.xml", xml.toUtf8(), error)) return false;
        }
    }
    if (icon.monochrome && !icon.source.hasAlphaChannel())
        out.warnings << QObject::tr("The monochrome layer uses transparency. Opaque artwork produces a solid silhouette.");
    return true;
}
}
