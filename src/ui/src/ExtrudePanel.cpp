#include "fission/ui/ExtrudePanel.h"

#include <QComboBox>

#include <algorithm>
#include <QDoubleSpinBox>
#include <QLabel>

namespace fission::ui {

using features::BodyOperation;
using features::ExtrudeFeature;

namespace {

int indexOf(const QComboBox* box, int value) { return std::max(0, box->findData(value)); }

} // namespace

ExtrudePanel::ExtrudePanel(QWidget* parent, const ExtrudeFeature::Params& initial)
    : FeaturePanel(parent, tr("Extrude")) {
    m_profiles = addSelection(tr("Profiles"));
    m_extent = addChoice(tr("Direction"), {});
    m_extent->addItem(tr("One side"), static_cast<int>(ExtrudeFeature::Extent::OneSide));
    m_extent->addItem(tr("Symmetric"), static_cast<int>(ExtrudeFeature::Extent::Symmetric));
    m_extent->addItem(tr("Two sides"), static_cast<int>(ExtrudeFeature::Extent::TwoSides));
    m_extentType = addChoice(tr("Extent"), {tr("Distance"), tr("To object"), tr("All")},
                             static_cast<int>(initial.extentType));
    m_target = addSelection(tr("Object"));
    m_distance = addLength(tr("Distance"), initial.distance);
    m_distance2 = addLength(tr("Distance 2"), initial.distance2);
    m_taper = addAngle(tr("Taper angle"), initial.taper);
    m_taper->setRange(-89.0, 89.0);
    m_thin = addChoice(tr("Thin extrude"), {tr("Off"), tr("On")}, initial.thin ? 1 : 0);
    m_thickness = addLength(tr("Wall thickness"), initial.thickness, 0.001);
    m_thinSide = addChoice(tr("Wall"), {tr("Inside"), tr("Outside"), tr("Center")}, static_cast<int>(initial.thinSide));
    m_operation = addChoice(tr("Operation"), {});
    m_operation->addItem(tr("Join"), static_cast<int>(BodyOperation::Join));
    m_operation->addItem(tr("Cut"), static_cast<int>(BodyOperation::Cut));
    m_operation->addItem(tr("Intersect"), static_cast<int>(BodyOperation::Intersect));
    m_operation->addItem(tr("New body"), static_cast<int>(BodyOperation::NewBody));
    {
        const QSignalBlocker a(m_extent);
        const QSignalBlocker b(m_operation);
        m_extent->setCurrentIndex(indexOf(m_extent, static_cast<int>(initial.extent)));
        m_operation->setCurrentIndex(indexOf(m_operation, static_cast<int>(initial.operation)));
    }
    connect(this, &FeaturePanel::changed, this, &ExtrudePanel::updateEnabled);
    updateEnabled();
    setProfileCount(static_cast<int>(initial.profiles.size()));
    setTarget(initial.toFace ? tr("Face") : QString());
}

void ExtrudePanel::updateEnabled() {
    const auto type = static_cast<ExtrudeFeature::ExtentType>(std::max(0, m_extentType->currentIndex()));
    setRowVisible(m_distance2, m_extent->currentData().toInt() == static_cast<int>(ExtrudeFeature::Extent::TwoSides));
    setRowVisible(m_target, type == ExtrudeFeature::ExtentType::ToObject);
    // All goes the way the distance's sign says; only its sign matters then.
    setRowVisible(m_distance, type != ExtrudeFeature::ExtentType::ToObject);
    const bool thin = m_thin->currentIndex() == 1;
    setRowVisible(m_thickness, thin);
    setRowVisible(m_thinSide, thin);
    adjustSize();
}

void ExtrudePanel::setTarget(const QString& name) {
    m_target->setText(name.isEmpty() ? tr("Click a face or plane") : name);
}

void ExtrudePanel::applyTo(ExtrudeFeature::Params& params) const {
    params.extent = static_cast<ExtrudeFeature::Extent>(m_extent->currentData().toInt());
    params.distance = m_distance->value();
    params.distance2 = m_distance2->value();
    params.operation = static_cast<BodyOperation>(m_operation->currentData().toInt());
    params.extentType = static_cast<ExtrudeFeature::ExtentType>(std::max(0, m_extentType->currentIndex()));
    params.taper = m_taper->value();
    params.thin = m_thin->currentIndex() == 1;
    params.thickness = m_thickness->value();
    params.thinSide = static_cast<ExtrudeFeature::ThinSide>(std::max(0, m_thinSide->currentIndex()));
}

void ExtrudePanel::setProfileCount(int count) {
    m_profiles->setText(count == 0 ? tr("Click profiles in the view") : tr("%n selected", nullptr, count));
}

} // namespace fission::ui
