#pragma once

#include <QString>
#include <QWidget>

#include <array>
#include <functional>
#include <optional>
#include <vector>

class QAction;

namespace fission::ui {

// Fusion 360's right-click menu: up to eight commands in a ring around the cursor, picked
// by clicking one or just clicking in its direction, and a plain list of further commands
// (the overflow menu) underneath. Closes on any click; Esc or a click in the middle cancels.
class MarkingMenu : public QWidget {
    Q_OBJECT

public:
    enum Slot { North, NorthEast, East, SouthEast, South, SouthWest, West, NorthWest };

    struct Item {
        QString text;
        std::function<void()> run;
        bool enabled = true;
        bool bold = false;
        bool separator = false;
    };

    explicit MarkingMenu(QWidget* parent);

    // From an action: its text (without '&' markers), enabled state, and trigger().
    static Item fromAction(QAction* action, const QString& text = {});

    void setSlot(Slot slot, Item item);
    void addItem(Item item);
    void addSeparator();

    // Shows the menu centred on `globalPos`; deletes itself when closed.
    void popupAt(QPoint globalPos);
    // Where the list item with this text is, in the menu's coordinates (empty if none).
    // For tests and accessibility tools.
    [[nodiscard]] QRect itemRect(const QString& text) const;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    // What a position picks: a slot (0-7) or an overflow row (8 + index).
    [[nodiscard]] std::optional<int> target(QPointF pos) const;
    void layoutItems();
    void activate(int target);

    std::array<std::optional<Item>, 8> m_slots;
    std::vector<Item> m_items;
    std::array<QRectF, 8> m_slotRects;
    std::vector<QRectF> m_itemRects;
    QRectF m_listRect;
    QPointF m_centre; // in widget coordinates
    std::optional<int> m_hover;
};

} // namespace fission::ui
