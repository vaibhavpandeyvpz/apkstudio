#pragma once

#include <QDialog>
#include <QFutureWatcher>
#include "processutils.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

class FrameworkDialog : public QDialog
{
    Q_OBJECT
public:
    explicit FrameworkDialog(int major, QWidget *parent = nullptr);
    static QStringList arguments(int major, bool clear, bool all, const QString &tag);
private:
    void run(bool clear);
    void updateControls();
    void reject() override;

    int m_Major;
    QComboBox *m_Scope;
    QLineEdit *m_Tag;
    QPlainTextEdit *m_Output;
    QLabel *m_Status;
    QPushButton *m_List;
    QPushButton *m_Clear;
    QFutureWatcher<ProcessResult> m_Work;
    bool m_Clearing = false;
};
