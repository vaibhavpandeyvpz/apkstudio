#include <QSaveFile>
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
    auto document = QHexDocument::fromFile(path);
    if (!document) {
        return false;
    }
    m_HexView->setDocument(document);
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
