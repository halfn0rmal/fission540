#include "fission/ui/ExtrudePanel.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>

namespace fission::ui {

using features::BodyOperation;
using features::ExtrudeFeature;

namespace {

QDoubleSpinBox* makeLength(double value) {
    auto* box = new QDoubleSpinBox();
    box->setRange(-1.0e6, 1.0e6);
    box->setDecimals(3);
    box->setSuffix(" mm");
    box->setValue(value);
    box->setKeyboardTracking(false);
    return box;
}

} // namespace

ExtrudePanel::ExtrudePanel(QWidget* parent, const ExtrudeFeature::Params& initial)
    : QDialog(parent, Qt::Tool), m_profiles(new QLabel()), m_extent(new QComboBox()),
      m_distance(makeLength(initial.distance)), m_distance2(makeLength(initial.distance2)),
      m_operation(new QComboBox()), m_message(new QLabel()) {
    setWindowTitle(tr("Extrude"));
    setModal(false);

    m_extent->addItem(tr("One side"), static_cast<int>(ExtrudeFeature::Extent::OneSide));
    m_extent->addItem(tr("Symmetric"), static_cast<int>(ExtrudeFeature::Extent::Symmetric));
    m_extent->addItem(tr("Two sides"), static_cast<int>(ExtrudeFeature::Extent::TwoSides));
    m_extent->setCurrentIndex(m_extent->findData(static_cast<int>(initial.extent)));

    m_operation->addItem(tr("Join"), static_cast<int>(BodyOperation::Join));
    m_operation->addItem(tr("Cut"), static_cast<int>(BodyOperation::Cut));
    m_operation->addItem(tr("Intersect"), static_cast<int>(BodyOperation::Intersect));
    m_operation->addItem(tr("New body"), static_cast<int>(BodyOperation::NewBody));
    m_operation->setCurrentIndex(m_operation->findData(static_cast<int>(initial.operation)));

    m_message->setWordWrap(true);
    m_message->setStyleSheet("color: #c03030;");

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* form = new QFormLayout(this);
    form->addRow(tr("Profiles"), m_profiles);
    form->addRow(tr("Direction"), m_extent);
    form->addRow(tr("Distance"), m_distance);
    form->addRow(tr("Distance 2"), m_distance2);
    form->addRow(tr("Operation"), m_operation);
    form->addRow(m_message);
    form->addRow(buttons);

    auto emitChanged = [this] {
        updateEnabled();
        emit changed();
    };
    connect(m_extent, &QComboBox::currentIndexChanged, this, emitChanged);
    connect(m_operation, &QComboBox::currentIndexChanged, this, emitChanged);
    connect(m_distance, &QDoubleSpinBox::valueChanged, this, emitChanged);
    connect(m_distance2, &QDoubleSpinBox::valueChanged, this, emitChanged);
    updateEnabled();
    setProfileCount(static_cast<int>(initial.profiles.size()));
}

void ExtrudePanel::updateEnabled() {
    m_distance2->setEnabled(m_extent->currentData().toInt() == static_cast<int>(ExtrudeFeature::Extent::TwoSides));
}

void ExtrudePanel::applyTo(ExtrudeFeature::Params& params) const {
    params.extent = static_cast<ExtrudeFeature::Extent>(m_extent->currentData().toInt());
    params.distance = m_distance->value();
    params.distance2 = m_distance2->value();
    params.operation = static_cast<BodyOperation>(m_operation->currentData().toInt());
}

void ExtrudePanel::setProfileCount(int count) {
    m_profiles->setText(count == 0 ? tr("Click profiles in the view") : tr("%n selected", nullptr, count));
}

void ExtrudePanel::setMessage(const QString& message) { m_message->setText(message); }

} // namespace fission::ui
