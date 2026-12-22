#include <QScrollBar>
#include "imageviewerwidget.h"

ImageViewerWidget::ImageViewerWidget(QWidget *parent) :
    QScrollArea(parent), m_Scale(1.0)
{
    m_FlickCharm = new FlickCharm(this);
    m_FlickCharm->activateOn(this);
    m_Image = new QLabel(this);
    m_Image->setBackgroundRole(QPalette::Base);
    m_Image->setScaledContents(true);
    m_Image->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    setObjectName("ImageViewer");
    m_Image->setObjectName("ImageCanvas");
    setFrameShape(QFrame::NoFrame);
    setAlignment(Qt::AlignCenter);
    setBackgroundRole(QPalette::AlternateBase);
    setWidget(m_Image);
    viewport()->setCursor(Qt::OpenHandCursor);
}

QString ImageViewerWidget::filePath()
{
    return m_FilePath;
}

bool ImageViewerWidget::open(const QString &path)
{
    const QPixmap image(path);
    if (image.isNull()) {
        return false;
    }
    m_FilePath = path;
    m_Image->setPixmap(image);
    zoomReset();
    return true;
}

void ImageViewerWidget::keyPressEvent(QKeyEvent *event)
{
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        if ((event->key() == Qt::Key_Minus) || (event->key() == Qt::Key_ZoomOut)) {
            zoomOut();
        } else if ((event->key() == Qt::Key_Plus) || (event->key() == Qt::Key_Equal) || (event->key() == Qt::Key_ZoomIn)) {
            zoomIn();
        }
    }
    QScrollArea::keyPressEvent(event);
}

void ImageViewerWidget::zoomIn()
{
    zoomInOut(1.25);
}

void ImageViewerWidget::zoomInOut(const double f)
{
    const auto size = m_Image->pixmap().size();
    if (size.isEmpty()) return;
    const auto longest = qMax(size.width(), size.height());
    const auto next = qBound(qMin(1.0, 16.0 / longest), m_Scale * f, qMax(1.0, qMin(64.0, 32768.0 / longest)));
    const auto factor = next / m_Scale;
    m_Scale = next;
    m_Image->resize((m_Scale * size).expandedTo(QSize(1, 1)));
    QScrollBar *hbar = horizontalScrollBar();
    QScrollBar *vbar = verticalScrollBar();
    int hs = int(factor * hbar->value() + ((factor - 1) * hbar->pageStep() / 2));
    int vs = int(factor * vbar->value() + ((factor - 1) * vbar->pageStep() / 2));
    hbar->setValue(hs);
    vbar->setValue(vs);
}

void ImageViewerWidget::zoomOut()
{
    zoomInOut(1.0 / 1.25);
}

void ImageViewerWidget::zoomReset()
{
    m_Scale = 1.0;
    m_Image->adjustSize();
    zoomInOut(1.0);
    QScrollBar *hbar = horizontalScrollBar();
    QScrollBar *vbar = verticalScrollBar();
    hbar->setValue(int(hbar->maximum() / 2));
    vbar->setValue(int(vbar->maximum() / 2));
}
