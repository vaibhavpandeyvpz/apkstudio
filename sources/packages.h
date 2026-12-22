#pragma once

#include "tooltask.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>

namespace Packages {
struct Part {
    QString path, name, package, version, split, certificate, signer;
    QJsonObject details;
    QByteArray icon;
};
struct Installed {
    QString package, version, path;
    bool system = false, disabled = false;
    QString user, installed, updated, versionName;
};

bool validId(const QString &name);
QString kind(const QString &split);
QString validate(const QList<Part> &parts, bool verify);
QJsonArray parseSigningReport(const QString &report, Part &part);
bool inspect(const QString &path, Part &part, QString &error, bool verify = true);
bool unpack(const QString &archive, const QString &directory, QStringList &paths, QString &error);
bool load(const QStringList &paths, QList<Part> &parts, const ToolTask::Progress &progress, QString &error);
bool merge(const QList<Part> &parts, const QString &output, const ToolTask::Progress &progress, QString &error);
bool install(const QString &serial, const QList<Part> &parts, QString &error);
QList<Installed> parseAppList(const QString &output, bool system, const QString &user);
void applyAppMetadata(QList<Installed> &rows, const QString &output);
bool apps(const QString &serial, bool system, QList<Installed> &rows, QString &error);
bool inventory(const QString &serial, QList<Installed> &rows, QString &error);
Part appDetails(const QString &serial, const Installed &app, QString &error);
bool devicePaths(const QString &serial, const QString &package, QStringList &paths, QString &error, const QString &profile = {});
bool pull(const QString &serial, const QString &package, const QString &folder,
          const ToolTask::Progress &progress, QString &error, const QString &profile = {});
bool launch(const QString &serial, const QString &package, QString &error);
bool deviceAction(const QString &serial, const Installed &app, const QString &operation, QString &error);
bool decodeDex(const QString &input, const QString &folder, QString &error);
bool buildDex(const QString &folder, const QString &output, QString &error);
bool saveNew(const QString &path, const QByteArray &bytes, QString &error);
int cli(QStringList args);
}
