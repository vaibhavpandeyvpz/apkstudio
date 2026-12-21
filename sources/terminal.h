#pragma once

#include <QProcess>
#include <QWidget>
#include <functional>

class QLineEdit;
class QPlainTextEdit;

class Terminal final : public QWidget
{
public:
    explicit Terminal(std::function<QString()> directory);
    ~Terminal() override;
    void focusInput();
protected:
    bool eventFilter(QObject *object, QEvent *event) override;
private:
    void start();
    void stop();
    void writeOutput(const QString &text);
    std::function<QString()> m_Directory;
    QProcess m_Shell;
    QLineEdit *m_Input;
    QPlainTextEdit *m_Output;
    QStringList m_History;
    int m_Index = 0;
#ifdef Q_OS_WIN
    void *m_Job = nullptr;
#endif
};
