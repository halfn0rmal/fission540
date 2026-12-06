#include "fission/ui/ExtrudePanel.h"

#include <QComboBox>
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
    m_distance = addLength(tr("Distance"), initial.distance);
    m_distance2 = addLength(tr("Distance 2"), initial.distance2);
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

} // namespace fission::ui
