#ifndef HEXEDIT_H
#define HEXEDIT_H

#include <QWidget>
#include <QHexView/qhexview.h>

class HexEdit : public QWidget
{
    Q_OBJECT
private:
    QString m_FilePath;
    QHexView *m_HexView;
public:
    explicit HexEdit(QWidget *parent = nullptr);
    QString filePath();
    bool isModified() const;
    bool open(const QString &path);
    bool save();
};

#endif // HEXEDIT_H
