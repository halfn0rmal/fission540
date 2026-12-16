#include "fission/ui/FeaturePanel.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "fission/core/Expression.h"

#include <algorithm>
#include <cmath>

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
    ExpressionSpinBox() {
        connect(this, &QDoubleSpinBox::valueChanged, this, [this] { refreshUnit(); });
        connect(this, &QAbstractSpinBox::editingFinished, this, [this] { refreshUnit(); });
    }

    // The unit shown after plain numbers; an expression is shown alone, as in Fusion
    // ("wall / 4", not "wall / 4 mm"), with its value in the tooltip.
    void setUnit(const QString& unit) {
        m_unit = unit;
        refreshUnit();
    }

    // What was typed, if it was an expression and still gives the value shown.
    [[nodiscard]] QString expression() const {
        if (m_typed.isEmpty() || core::isPlainNumber(m_typed.toStdString())) {
            return {};
        }
        const auto v = core::evaluate(m_typed.toStdString(), lookup());
        return v && std::abs(*v - value()) <= 1e-9 * std::max(1.0, std::abs(*v)) ? m_typed : QString();
    }
    void setExpression(const QString& text) {
        if (const auto v = core::evaluate(text.toStdString(), lookup())) {
            m_typed = text;
            setValue(*v);
            refreshUnit();
            lineEdit()->setText(prefix() + textFromValue(value()) + suffix());
        }
    }

    void refreshUnit() {
        const bool linked = !expression().isEmpty();
        const QString want = linked ? QString() : m_unit;
        setToolTip(linked ? QStringLiteral("= %1%2").arg(QDoubleSpinBox::textFromValue(value()), m_unit) : QString());
        if (suffix() != want) {
            setSuffix(want);
        }
    }

protected:
    [[nodiscard]] QString stripped(const QString& text) const {
        QString t = text.trimmed();
        const QString unit = m_unit.trimmed();
        if (!unit.isEmpty() && t.endsWith(unit)) {
            t.chop(unit.size());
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
        const QString t = stripped(text).replace(',', '.');
        const auto v = core::evaluate(t.toStdString(), lookup());
        if (v) {
            m_typed = t; // kept so the box goes on showing it, as Fusion's do
        }
        return v ? *v : value();
    }
    QString textFromValue(double v) const override {
        const QString e = expression();
        if (!e.isEmpty() && std::abs(v - value()) <= 1e-12) {
            return e;
        }
        return QDoubleSpinBox::textFromValue(v);
    }
    void fixup(QString& text) const override { text = textFromValue(value()); }

private:
    mutable QString m_typed;
    QString m_unit;
};

} // namespace

void FeaturePanel::setParameterLookup(core::ValueLookup lookupFn) { lookup() = std::move(lookupFn); }

QDoubleSpinBox* FeaturePanel::addLength(const QString& label, double value, double minimum) {
    auto* box = new ExpressionSpinBox();
    box->setRange(minimum, 1.0e6);
    box->setDecimals(3);
    box->setUnit(" mm");
    box->setProperty("field", label);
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
    box->setUnit(QString::fromUtf8(" \xC2\xB0"));
    box->setProperty("field", label);
    box->setValue(value);
    box->setKeyboardTracking(false);
    box->setMinimumWidth(120);
    connect(box, &QDoubleSpinBox::valueChanged, this, &FeaturePanel::changed);
    addRow(label, box);
    return box;
}

QDoubleSpinBox* FeaturePanel::addNumber(const QString& label, double value, double minimum) {
    QDoubleSpinBox* box = addLength(label, value, minimum);
    static_cast<ExpressionSpinBox*>(box)->setUnit(QString());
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

std::map<std::string, std::string> FeaturePanel::expressions() const {
    std::map<std::string, std::string> out;
    for (const QDoubleSpinBox* spin : findChildren<QDoubleSpinBox*>()) {
        const auto* box = dynamic_cast<const ExpressionSpinBox*>(spin);
        if (box == nullptr) {
            continue;
        }
        const QString e = box->expression();
        if (!e.isEmpty() && !box->isHidden() && box->isEnabled()) {
            out[box->property("field").toString().toStdString()] = e.toStdString();
        }
    }
    return out;
}

void FeaturePanel::setExpressions(const std::map<std::string, std::string>& expressions) {
    for (QDoubleSpinBox* spin : findChildren<QDoubleSpinBox*>()) {
        auto* box = dynamic_cast<ExpressionSpinBox*>(spin);
        if (box == nullptr) {
            continue;
        }
        const auto it = expressions.find(box->property("field").toString().toStdString());
        if (it != expressions.end()) {
            const QSignalBlocker block(box);
            box->setExpression(QString::fromStdString(it->second));
        }
    }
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

void FeaturePanel::refit() {
    const int right = x() + width();
    const QSize want = sizeHint();
    if (want.width() > width() || want.height() > height()) {
        resize(std::max(want.width(), width()), std::max(want.height(), height()));
        move(right - width(), y());
    }
}

} // namespace fission::ui
