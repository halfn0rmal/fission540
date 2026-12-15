#pragma once

#include "fission/core/Parameters.h"

#include <QDialog>

class QLabel;
class QTableWidget;

namespace fission::ui {

// Fusion's Change Parameters: a table of user parameters (name, expression, value,
// comment). Values update as expressions are typed; OK is refused while any fails.
class ParametersDialog : public QDialog {
    Q_OBJECT

public:
    ParametersDialog(QWidget* parent, const std::vector<core::Parameter>& parameters);

    [[nodiscard]] std::vector<core::Parameter> parameters() const;

private:
    void addRow(const core::Parameter& p);
    void reevaluate();
    void tryAccept();

    QTableWidget* m_table;
    QLabel* m_message;
    bool m_updating = false;
};

} // namespace fission::ui
