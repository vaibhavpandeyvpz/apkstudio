#pragma once

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPushButton;

class BuildDialog : public QDialog
{
    Q_OBJECT
public:
    BuildDialog(const QString &folder, int apktoolMajor, QWidget *parent = nullptr, bool deploy = false);
    QStringList arguments() const;
private:
    void loadPreset(int index);
    void savePreset();
    void removePreset();

    QComboBox *m_Presets;
    QCheckBox *m_Force;
    QCheckBox *m_Debug;
    QCheckBox *m_NoCrunch;
    QLineEdit *m_Extra;
    QPushButton *m_Remove;
    int m_Major;
};
