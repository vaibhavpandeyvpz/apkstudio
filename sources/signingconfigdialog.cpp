#include <QVBoxLayout>
#include "signingconfigdialog.h"

SigningConfigDialog::SigningConfigDialog(QWidget *parent)
    : QDialog(parent)
{
    auto layout = new QVBoxLayout(this);
    layout->addWidget(m_Widget = new SigningConfigWidget(this));
    layout->addWidget(buildButtonBox());
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);
    setAttribute(Qt::WA_DeleteOnClose);
    setMinimumSize(320, 160);
    setWindowTitle(tr("Sign APK"));
}

QWidget *SigningConfigDialog::buildButtonBox()
{
    m_ButtonBox = new QDialogButtonBox(this);
    m_ButtonBox->addButton(tr("Sign"), QDialogButtonBox::AcceptRole);
    m_ButtonBox->addButton(QDialogButtonBox::Cancel);
    connect(m_ButtonBox, &QDialogButtonBox::accepted, m_Widget, &SigningConfigWidget::save);
    connect(m_ButtonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_ButtonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    return m_ButtonBox;
}
