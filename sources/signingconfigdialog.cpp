#include "studio.h"
#include <QVBoxLayout>
#include "signingconfigdialog.h"

SigningConfigDialog::SigningConfigDialog(QWidget *parent)
    : QDialog(parent)
{
    auto layout = Studio::dialogLayout(this);
    layout->addWidget(m_Widget = new SigningConfigWidget(this));
    m_Widget->layout()->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(buildButtonBox());
    setMinimumWidth(580);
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
