#pragma once

#include <QIcon>
#include <QFont>
#include <QMap>

class QFileInfo;
class QFormLayout;
class QLabel;
class QVBoxLayout;
class QToolButton;
class QAction;
class QTabBar;
class QTabWidget;

namespace Studio {
void initialize();
QFormLayout *form(QWidget *parent = nullptr);
QVBoxLayout *dialogLayout(QWidget *parent);
QLabel *heading(const QString &text);
void fieldError(QWidget *field, const QString &message);
void applyTheme(bool dark);
QMap<QString, QString> themeColors(bool dark, int accent);
QTabWidget *tabs(const QString &name = QStringLiteral("InspectorTabs"), QWidget *parent = nullptr);
void trackTabs(QTabBar *bar);
void copyText(QWidget *source, const QString &text);
bool dark();
QColor muted();
QColor error();
QFont editorFont();
QIcon icon(const QString &name);
QIcon fileIcon(const QFileInfo &file);
QToolButton *selector(QWidget *parent);
QToolButton *button(QAction *action, QWidget *parent, bool withText = false);
}
