#pragma once

#include "applicationproject.h"
#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;
class QStackedWidget;
class QTreeWidget;

class ApplicationDialog : public QDialog
{
public:
    ApplicationDialog(const Application::Project &project, const QStringList &projects, QWidget *parent);
    QList<Application::Plan> applied;
    bool build = false;
    QString sourcePath;
    int sourceLine = 0;

private:
    const Application::Project &p;
    QStringList projects;
    Application::Edits edits;
    QListWidget *navigation;
    QStackedWidget *pages;
    QLabel *notice, *preview, *previewName, *imageInfo;
    QLineEdit *label, *package;
    QMap<QString, QLineEdit *> fields;
    QCheckBox *allNames, *syncLauncher, *adaptive, *mono, *round, *fill, *transparent;
    QSlider *padding;
    QComboBox *launcher;
    QPushButton *background;
    QColor color = Qt::white;
    QImage original;
    QTreeWidget *resources = nullptr;
    QComboBox *type, *locale;
    QLineEdit *filter;
    QLabel *resourceHint;
    int limit = 300;

    QWidget *general();
    QWidget *branding();
    QWidget *resourceEditor();
    QWidget *manifestEditor();
    QWidget *network();
    QWidget *refactor();
    void updatePreview();
    void refreshResources();
    void preset(bool save);
    void review(bool commit, bool rebuild = false, bool undo = false, bool batch = false);
    bool showPreview(const QList<Application::Plan> &plans, const QString &verb);
    Application::Edits collect() const;
    void goTo(const QString &path, int line);
    void message(const QString &text);
};
