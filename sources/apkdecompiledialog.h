#ifndef APKDECOMPILEDIALOG_H
#define APKDECOMPILEDIALOG_H

#include <QCheckBox>
#include <QDialog>
#include <QComboBox>
#include <QSpinBox>
#include <QDialogButtonBox>
#include <QLineEdit>
#include "apkdecompileworker.h"

class ApkDecompileDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ApkDecompileDialog(const QString &apk, QWidget *parent = nullptr, int apktoolMajor = 0);
    QString apk() const;
    QString folder() const;
    DecompileOptions options() const;
signals:
    void inspectRequested();
private:
    int m_Major;
    QCheckBox *m_NoDebug;
    QCheckBox *m_NoAssets;
    QCheckBox *m_KeepBroken;
    QCheckBox *m_ManifestOnly;
    QCheckBox *m_DexScope = nullptr;
    QComboBox *m_ResourceMode;
    QSpinBox *m_Jobs;
    QDialogButtonBox *m_ButtonBox;
    QCheckBox *m_CheckJava;
    QCheckBox *m_CheckDeobfuscate;
    QCheckBox *m_CheckShowBadCode;
    QCheckBox *m_CheckSnapshot;
    QLineEdit *m_EditJadxArguments;
    QCheckBox *m_CheckResources;
    QCheckBox *m_CheckSmali;
    QLineEdit *m_EditApk;
    QLineEdit *m_EditFolder;
    QLineEdit *m_EditFrameworkTag;
    QLineEdit *m_EditExtraArguments;
    QWidget *buildButtonBox();
    QLayout *buildForm(const QString &apk);
private slots:
    void handleBrowseFolder();
};

#endif // APKDECOMPILEDIALOG_H
