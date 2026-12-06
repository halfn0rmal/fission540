#pragma once

#include <QDialog>
#include <QStringList>

class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;

namespace fission::ui {

// A Fusion-style command dialog: rows of inputs beside the viewport while the user picks
// geometry in it, with OK / Cancel. Non-modal; `changed` fires on every edit so the owner
// can update its preview.
class FeaturePanel : public QDialog {
    Q_OBJECT

public:
    FeaturePanel(QWidget* parent, const QString& title);

    // A row showing what is picked in the view ("3 selected").
    QLabel* addSelection(const QString& label);
    QDoubleSpinBox* addLength(const QString& label, double value, double minimum = -1.0e6);
    QDoubleSpinBox* addAngle(const QString& label, double value);
    QComboBox* addChoice(const QString& label, const QStringList& items, int current = 0);
    void setMessage(const QString& message);
    // Places the panel at the top right of `area` (global coordinates) and shows it.
    void showBeside(const QRect& area);

signals:
    void changed();

private:
    void addRow(const QString& label, QWidget* field);

    QFormLayout* m_form;
    QLabel* m_message;
};

} // namespace fission::ui
