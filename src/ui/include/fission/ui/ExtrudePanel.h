#pragma once

#include "fission/features/ExtrudeFeature.h"
#include "fission/ui/FeaturePanel.h"

class QComboBox;
class QDoubleSpinBox;
class QLabel;

namespace fission::ui {

// Extrude options, shown beside the viewport while profiles are picked in it.
// Non-modal: the owner listens to `changed` to update the preview.
class ExtrudePanel : public FeaturePanel {
    Q_OBJECT

public:
    ExtrudePanel(QWidget* parent, const features::ExtrudeFeature::Params& initial);

    // Everything but the sketch and profiles, which the owner tracks.
    void applyTo(features::ExtrudeFeature::Params& params) const;
    void setProfileCount(int count);

private:
    void updateEnabled();

    QLabel* m_profiles;
    QComboBox* m_extent;
    QDoubleSpinBox* m_distance;
    QDoubleSpinBox* m_distance2;
    QComboBox* m_operation;
};

} // namespace fission::ui
