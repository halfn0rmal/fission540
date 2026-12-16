#include "fission/ui/FeaturePanel.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "fission/core/Expression.h"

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

namespace {

core::ValueLookup& lookup() {
    static core::ValueLookup current;
    return current;
}

// A number field that also takes an expression ("wall * 2", "1 in"), evaluated with the
// design's parameters when entered, as Fusion's value boxes do.
class ExpressionSpinBox : public QDoubleSpinBox {
public:
    using QDoubleSpinBox::QDoubleSpinBox;

protected:
    [[nodiscard]] QString stripped(const QString& text) const {
        QString t = text.trimmed();
        if (!suffix().isEmpty() && t.endsWith(suffix().trimmed())) {
            t.chop(suffix().trimmed().size());
        }
        return t.trimmed();
    }
    QValidator::State validate(QString& text, int& /*pos*/) const override {
        const QString t = stripped(text);
        if (t.isEmpty()) {
            return QValidator::Intermediate;
        }
        // Anything may be on its way to an expression; Enter decides.
        return core::evaluate(t.toStdString(), lookup()) ? QValidator::Acceptable : QValidator::Intermediate;
    }
    double valueFromText(const QString& text) const override {
        const auto v = core::evaluate(stripped(text).replace(',', '.').toStdString(), lookup());
        return v ? *v : value();
    }
    void fixup(QString& text) const override { text = textFromValue(value()); }
};

} // namespace

void FeaturePanel::setParameterLookup(core::ValueLookup lookupFn) { lookup() = std::move(lookupFn); }

QDoubleSpinBox* FeaturePanel::addLength(const QString& label, double value, double minimum) {
    auto* box = new ExpressionSpinBox();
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
    auto* box = new ExpressionSpinBox();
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
