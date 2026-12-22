#pragma once

#include <QDir>
#include <QImage>
#include <QMap>
#include <QSet>
#include <QStringList>

namespace Application {

struct Tag {
    QString name, text;
    QMap<QString, QString> attributes;
    int line = 0, parent = -1;
    int start = 0, content = 0, close = 0, end = 0;
    bool simple = true;
    QString attr(const QString &key) const { return attributes.value("android:" + key); }
};

struct Value {
    QString path, qualifier, type, key, text;
    int line, start, end;
    bool editable;
};

struct Policy {
    QString path, scope, title, detail;
    int line;
};

struct Project {
    QString root, id, labelRef, icon, roundIcon, prefix;
    int app = -1;
    QList<Tag> manifest;
    QList<Value> values;
    QList<Policy> policies;
    QMap<QString, QStringList> images;
    QMap<QString, QString> settings;
    QMap<QString, QByteArray> originals;
    QStringList warnings;
    int valueIndex(const QString &ref, const QString &qualifier = {}) const;
    QString label() const;
    QStringList variants(const QString &ref) const;
};

struct Branding {
    QImage source;
    QColor background = QColor("#ffffff");
    int padding = 10;
    bool fill = false, adaptive = false, round = false, monochrome = false;
};

struct Edits {
    QString label, package;
    bool translations = false, syncLauncher = false;
    Branding icon;
    QMap<QString, QImage> replacements;
    QMap<QString, QString> settings;
    QMap<int, QString> values;
    QMap<QString, QMap<QString, QString>> translationsToAdd;
    QMap<int, QMap<QString, QString>> attributes;
    QSet<int> removedPermissions;
    QStringList permissions;
    int launcher = -1;
};

struct Change {
    QByteArray before, after;
    bool existed = true, remove = false;
};

struct Plan {
    QString root;
    QMap<QString, Change> changes;
    QStringList warnings;
    bool restoring = false;
};

bool load(const QString &folder, Project &project, QString &error);
bool plan(const Project &project, const Edits &edits, Plan &out, QString &error);
bool restorePlan(const QString &folder, Plan &out, QString &error);
bool hasBackup(const QString &folder);
bool apply(const QList<Plan> &plans, QString &error);
QImage render(const Branding &icon, int size, bool layer = false, bool mono = false);
QImage readImage(const QString &path, QString &error);
bool read(const QString &root, const QString &path, QByteArray &bytes, QString &error);
bool safePath(const QString &root, const QString &path);
bool stage(const Project &project, Plan &plan, const QString &path, const QByteArray &bytes, QString &error);
bool parseXml(const QString &source, QList<Tag> &tags, QString &error);
bool icons(const Project &project, const Edits &edits, Plan &plan, QMap<QString, QString> &attrs, QString &error);
bool renamePackage(const Project &project, const QString &name, Plan &plan, QString &error);
}
