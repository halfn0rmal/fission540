#pragma once

#include "fission/core/Expression.h"

#include <QDialog>
#include <QStringList>

#include <map>
#include <string>

class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QSpinBox;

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
    // Where number fields find user parameters for typed expressions (set once by the app).
    static void setParameterLookup(core::ValueLookup lookup);

    QDoubleSpinBox* addLength(const QString& label, double value, double minimum = -1.0e6);
    QDoubleSpinBox* addAngle(const QString& label, double value);
    // A plain number with no unit (a scale factor, a count of turns).
    QDoubleSpinBox* addNumber(const QString& label, double value, double minimum = -1.0e6);
    QComboBox* addChoice(const QString& label, const QStringList& items, int current = 0);
    QSpinBox* addCount(const QString& label, int value, int minimum = 1, int maximum = 500);
    // Number fields holding expressions (by their label), for features to keep linked to
    // parameters; and putting them back when a feature is edited.
    [[nodiscard]] std::map<std::string, std::string> expressions() const;
    void setExpressions(const std::map<std::string, std::string>& expressions);
    // Shows or hides the row holding `field` (options that only apply to some choices).
    void setRowVisible(QWidget* field, bool visible);
    void setMessage(const QString& message);
    // Places the panel at the top right of `area` (global coordinates) and shows it.
    void showBeside(const QRect& area);
    // Grows to fit longer text, keeping its right edge where it was.
    void refit();

signals:
    void changed();

private:
    void addRow(const QString& label, QWidget* field);

    QFormLayout* m_form;
    QLabel* m_message;
};

} // namespace fission::ui
