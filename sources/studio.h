#pragma once

#include <QIcon>
#include <QFont>

class QFileInfo;
class QToolButton;
class QAction;

namespace Studio {
void initialize();
void applyTheme(bool dark);
bool dark();
QColor muted();
QColor error();
QFont editorFont();
QIcon icon(const QString &name);
QIcon fileIcon(const QFileInfo &file);
QToolButton *selector(QWidget *parent);
QToolButton *button(QAction *action, QWidget *parent, bool withText = false);
}
