#pragma once

#include <QDialog>
#include <QFutureWatcher>
#include "smalinavigation.h"
#include "sourceinsight.h"

class QLabel;
class QTreeWidget;
class QTreeWidgetItem;
class QListView;
class QPushButton;
class QSortFilterProxyModel;

class SmaliNavigationDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SmaliNavigationDialog(Smali::Lookup lookup, QWidget *parent);
    void showLocations(const QString &root, const QString &title, const Insight::Hits &hits);
    void showDiagnostics(const QList<Smali::Diagnostic> &problems);
    void showSymbols(const QString &path, const QString &source);
    void search(const QString &root, const QHash<QString, QString> &buffers, const QString &symbol, const Smali::Overview &data = {});
    SearchMatch selectedMatch() const;
private:
    void setMatches(const QList<SearchMatch> &matches, const QStringList &descriptions = {});
    void refreshSelection();

    Smali::Lookup m_Lookup;
    QString m_Root;
    QList<SearchMatch> m_Matches;
    QFutureWatcher<QList<SearchMatch>> m_Watcher;
    QSortFilterProxyModel *m_Filter;
    QListView *m_List;
    QLabel *m_Status;
    QPushButton *m_Open;
};

class TypeHierarchyDialog : public QDialog
{
public:
    TypeHierarchyDialog(const Smali::Overview &data, const QString &type, QWidget *parent);
    SearchMatch selectedMatch() const;
private:
    void expand(QTreeWidgetItem *item);
    QTreeWidget *m_Tree;
    Smali::Overview m_Data;
};

class CallHierarchyDialog : public QDialog
{
    Q_OBJECT
public:
    CallHierarchyDialog(const QString &root, const QHash<QString, QString> &buffers,
                        const QString &method, QWidget *parent, const Smali::Overview &data = {});
    SearchMatch selectedMatch() const;
private:
    void expand(QTreeWidgetItem *item);
    QTreeWidget *m_Tree;
    QFutureWatcher<Smali::CallGraph> m_Watcher;
    Smali::CallGraph m_Graph;
    QString m_Root;
};
