#pragma once

#include "fission/features/ExtrudeFeature.h"

#include <QDialog>

class QComboBox;
class QDoubleSpinBox;
class QLabel;

namespace fission::ui {

// Extrude options, shown beside the viewport while profiles are picked in it.
// Non-modal: the owner listens to `changed` to update the preview.
class ExtrudePanel : public QDialog {
    Q_OBJECT

public:
    ExtrudePanel(QWidget* parent, const features::ExtrudeFeature::Params& initial);

    // Everything but the sketch and profiles, which the owner tracks.
    void applyTo(features::ExtrudeFeature::Params& params) const;
    void setProfileCount(int count);
    void setMessage(const QString& message);

signals:
    void changed();

private:
    void updateEnabled();

    QLabel* m_profiles;
    QComboBox* m_extent;
    QDoubleSpinBox* m_distance;
    QDoubleSpinBox* m_distance2;
    QComboBox* m_operation;
    QLabel* m_message;
};

} // namespace fission::ui
