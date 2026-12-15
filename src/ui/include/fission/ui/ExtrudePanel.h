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
    // What To Object extrudes to ("Face", a plane's name), or empty.
    void setTarget(const QString& name);

private:
    void updateEnabled();

    QLabel* m_profiles;
    QComboBox* m_extent;
    QComboBox* m_extentType;
    QLabel* m_target;
    QDoubleSpinBox* m_distance;
    QDoubleSpinBox* m_distance2;
    QDoubleSpinBox* m_taper;
    QComboBox* m_thin;
    QDoubleSpinBox* m_thickness;
    QComboBox* m_thinSide;
    QComboBox* m_operation;
};

} // namespace fission::ui
