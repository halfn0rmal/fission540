#include "fission/ui/FeaturePanel.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace fission::ui {

FeaturePanel::FeaturePanel(QWidget* parent, const QString& title)
    : QDialog(parent, Qt::Tool), m_form(new QFormLayout()), m_message(new QLabel()) {
    setWindowTitle(title);
    setModal(false);
    setObjectName("featurePanel");

    auto* header = new QLabel(title.toUpper());
    header->setObjectName("featurePanelTitle");

    m_form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_form->setHorizontalSpacing(14);
    m_form->setVerticalSpacing(6);
    m_form->setContentsMargins(12, 8, 12, 4);

    m_message->setWordWrap(true);
    m_message->setObjectName("featurePanelMessage");
    m_message->hide();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 10);
    layout->setSpacing(4);
    layout->addWidget(header);
    layout->addLayout(m_form);
    auto* messageRow = new QVBoxLayout();
    messageRow->setContentsMargins(12, 0, 12, 0);
    messageRow->addWidget(m_message);
    layout->addLayout(messageRow);
    auto* buttonRow = new QVBoxLayout();
    buttonRow->setContentsMargins(12, 6, 12, 0);
    buttonRow->addWidget(buttons);
    layout->addLayout(buttonRow);
    setMinimumWidth(280);
}

void FeaturePanel::addRow(const QString& label, QWidget* field) { m_form->addRow(label, field); }

QLabel* FeaturePanel::addSelection(const QString& label) {
    auto* value = new QLabel();
    value->setObjectName("featurePanelSelection");
    addRow(label, value);
    return value;
}

QDoubleSpinBox* FeaturePanel::addLength(const QString& label, double value, double minimum) {
    auto* box = new QDoubleSpinBox();
    box->setRange(minimum, 1.0e6);
    box->setDecimals(3);
    box->setSuffix(" mm");
    box->setValue(value);
    box->setKeyboardTracking(false);
    box->setMinimumWidth(120);
    connect(box, &QDoubleSpinBox::valueChanged, this, &FeaturePanel::changed);
    addRow(label, box);
    return box;
}

QDoubleSpinBox* FeaturePanel::addAngle(const QString& label, double value) {
    auto* box = new QDoubleSpinBox();
    box->setRange(-360.0, 360.0);
    box->setDecimals(2);
    box->setSuffix(QString::fromUtf8(" \xC2\xB0"));
    box->setValue(value);
    box->setKeyboardTracking(false);
    box->setMinimumWidth(120);
    connect(box, &QDoubleSpinBox::valueChanged, this, &FeaturePanel::changed);
    addRow(label, box);
    return box;
}

QComboBox* FeaturePanel::addChoice(const QString& label, const QStringList& items, int current) {
    auto* box = new QComboBox();
    box->addItems(items);
    box->setCurrentIndex(current);
    connect(box, &QComboBox::currentIndexChanged, this, &FeaturePanel::changed);
    addRow(label, box);
    return box;
}

QSpinBox* FeaturePanel::addCount(const QString& label, int value, int minimum, int maximum) {
    auto* box = new QSpinBox();
    box->setRange(minimum, maximum);
    box->setValue(value);
    box->setKeyboardTracking(false);
    box->setMinimumWidth(120);
    connect(box, &QSpinBox::valueChanged, this, &FeaturePanel::changed);
    addRow(label, box);
    return box;
}

void FeaturePanel::setRowVisible(QWidget* field, bool visible) {
    m_form->setRowVisible(field, visible);
    adjustSize();
}

void FeaturePanel::setMessage(const QString& message) {
    m_message->setText(message);
    m_message->setVisible(!message.isEmpty());
    adjustSize();
}

void FeaturePanel::showBeside(const QRect& area) {
    adjustSize();
    move(area.right() - width() - 16, area.top() + 110);
    show();
}

} // namespace fission::ui
