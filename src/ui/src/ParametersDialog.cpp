#include "fission/ui/ParametersDialog.h"

#include "fission/core/Expression.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <set>

namespace fission::ui {
namespace {

enum Column { Name, Expression, Value, Comment };

QString formatValue(double v) {
    QString s = QString::number(v, 'f', 3);
    while (s.contains('.') && (s.endsWith('0') || s.endsWith('.'))) {
        s.chop(1);
    }
    return s;
}

} // namespace

ParametersDialog::ParametersDialog(QWidget* parent, const std::vector<core::Parameter>& parameters)
    : QDialog(parent) {
    setWindowTitle(tr("Parameters"));
    setObjectName("parametersDialog");
    auto* layout = new QVBoxLayout(this);
    auto* intro = new QLabel(tr("User parameters. Type a parameter's name (or an expression such as "
                                "<i>width / 2 + 1 in</i>) into a sketch dimension to drive it."),
                             this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    m_table = new QTableWidget(0, 4, this);
    m_table->setHorizontalHeaderLabels({tr("Name"), tr("Expression"), tr("Value"), tr("Comment")});
    m_table->horizontalHeader()->setSectionResizeMode(Comment, QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setColumnWidth(Name, 110);
    m_table->setColumnWidth(Expression, 150);
    m_table->setColumnWidth(Value, 80);
    layout->addWidget(m_table, 1);

    auto* row = new QHBoxLayout;
    auto* add = new QPushButton(tr("+ Add"), this);
    auto* remove = new QPushButton(tr("Remove"), this);
    row->addWidget(add);
    row->addWidget(remove);
    row->addStretch(1);
    layout->addLayout(row);

    m_message = new QLabel(this);
    m_message->setObjectName("featurePanelMessage");
    m_message->setWordWrap(true);
    layout->addWidget(m_message);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttons);

    connect(add, &QPushButton::clicked, this, [this] {
        // A fresh, unused name.
        std::set<QString> used;
        for (int r = 0; r < m_table->rowCount(); ++r) {
            used.insert(m_table->item(r, Name)->text());
        }
        int n = m_table->rowCount() + 1;
        while (used.count(QString("d%1").arg(n)) != 0) {
            ++n;
        }
        addRow({QString("d%1").arg(n).toStdString(), "10", "", 0.0, ""});
        reevaluate();
        m_table->editItem(m_table->item(m_table->rowCount() - 1, Name));
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        const int r = m_table->currentRow();
        if (r >= 0) {
            m_table->removeRow(r);
            reevaluate();
        }
    });
    connect(m_table, &QTableWidget::itemChanged, this, [this] { reevaluate(); });
    connect(buttons, &QDialogButtonBox::accepted, this, &ParametersDialog::tryAccept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    for (const core::Parameter& p : parameters) {
        addRow(p);
    }
    reevaluate();
    resize(620, 360);
}

void ParametersDialog::addRow(const core::Parameter& p) {
    m_updating = true;
    const int r = m_table->rowCount();
    m_table->insertRow(r);
    m_table->setItem(r, Name, new QTableWidgetItem(QString::fromStdString(p.name)));
    m_table->setItem(r, Expression, new QTableWidgetItem(QString::fromStdString(p.expression)));
    auto* value = new QTableWidgetItem;
    value->setFlags(value->flags() & ~Qt::ItemIsEditable);
    m_table->setItem(r, Value, value);
    m_table->setItem(r, Comment, new QTableWidgetItem(QString::fromStdString(p.comment)));
    m_updating = false;
}

std::vector<core::Parameter> ParametersDialog::parameters() const {
    std::vector<core::Parameter> out;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        core::Parameter p;
        p.name = m_table->item(r, Name)->text().trimmed().toStdString();
        p.expression = m_table->item(r, Expression)->text().trimmed().toStdString();
        p.comment = m_table->item(r, Comment)->text().toStdString();
        out.push_back(p);
    }
    return out;
}

void ParametersDialog::reevaluate() {
    if (m_updating) {
        return;
    }
    m_updating = true;
    core::Parameters ps;
    ps.setList(parameters());
    QString problem;
    std::set<std::string> seen;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const core::Parameter& p = ps.list()[static_cast<std::size_t>(r)];
        QString error = QString::fromStdString(p.error);
        if (!core::isValidName(p.name)) {
            error = tr("'%1' is not a valid name").arg(QString::fromStdString(p.name));
        } else if (!seen.insert(p.name).second) {
            error = tr("'%1' is used twice").arg(QString::fromStdString(p.name));
        }
        QTableWidgetItem* value = m_table->item(r, Value);
        value->setText(error.isEmpty() ? formatValue(p.value) : tr("error"));
        value->setForeground(error.isEmpty() ? QColor(40, 40, 40) : QColor(192, 48, 48));
        value->setToolTip(error);
        if (problem.isEmpty() && !error.isEmpty()) {
            problem = QString::fromStdString(p.name) + ": " + error;
        }
    }
    m_message->setText(problem);
    m_updating = false;
}

void ParametersDialog::tryAccept() {
    reevaluate();
    if (!m_message->text().isEmpty()) {
        return;
    }
    accept();
}

} // namespace fission::ui
