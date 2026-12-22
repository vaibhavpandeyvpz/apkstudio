#include <QSaveFile>
#include <QFile>
#include <limits>
#include <QHexView/model/buffer/qmemorybuffer.h>
#include <QVBoxLayout>
#include "hexedit.h"

HexEdit::HexEdit(QWidget *parent)
    : QWidget(parent)
{
    auto layout = new QVBoxLayout();
    layout->addWidget(m_HexView = new QHexView(this));
    layout->setContentsMargins(0, 0, 0, 0);
    setLayout(layout);
}

QString HexEdit::filePath()
{
    return m_FilePath;
}

bool HexEdit::isModified() const
{
    return m_HexView->isModified();
}

bool HexEdit::open(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > std::numeric_limits<int>::max()) return false;
    const auto bytes = file.readAll();
    if (file.error() != QFile::NoError || bytes.size() != file.size()) return false;
    auto document = QHexDocument::fromMemory<QMemoryBuffer>(bytes);
    auto previous = m_HexView->hexDocument();
    m_HexView->setDocument(document);
    if (previous && previous->parent() == m_HexView) previous->deleteLater();
    m_FilePath = path;
    return true;
}

bool HexEdit::save()
{
    QSaveFile file(m_FilePath);
    auto document = m_HexView->hexDocument();
    if (!file.open(QIODevice::WriteOnly) || !document->saveTo(&file)
            || file.pos() != document->length() || !file.commit()) {
        return false;
    }
    document->clearModified();
    return true;
}
