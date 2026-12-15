#include "fission/ui/MarkingMenu.h"

#include <QAction>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QTimer>

#include <cmath>
#include <numbers>

namespace fission::ui {
namespace {

constexpr double kRadius = 105.0;   // ring of slots
constexpr double kDeadZone = 22.0;  // clicking inside this cancels
constexpr double kSlotHeight = 26.0;
constexpr double kRowHeight = 24.0;
constexpr double kListGap = 34.0;   // below the ring
constexpr int kMargin = 4;

const QColor kSlotFill(52, 55, 60, 235);
const QColor kSlotText(240, 240, 240);
const QColor kHighlight(6, 150, 215); // Fusion's selection blue
const QColor kListFill(245, 245, 245);
const QColor kListText(30, 30, 30);
const QColor kDisabled(150, 150, 150);

QString stripMnemonic(QString text) {
    text.replace("&&", QString(QChar(0x1)));
    text.remove('&');
    text.replace(QChar(0x1), "&");
    return text;
}

} // namespace

MarkingMenu::MarkingMenu(QWidget* parent) : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint) {
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose);
    setMouseTracking(true);
    setObjectName("MarkingMenu");
}

MarkingMenu::Item MarkingMenu::fromAction(QAction* action, const QString& text) {
    Item item;
    item.text = text.isEmpty() ? stripMnemonic(action->text()) : text;
    item.enabled = action->isEnabled();
    item.run = [action] { action->trigger(); };
    return item;
}

void MarkingMenu::setSlot(Slot slot, Item item) { m_slots.at(static_cast<std::size_t>(slot)) = std::move(item); }

void MarkingMenu::addItem(Item item) { m_items.push_back(std::move(item)); }

void MarkingMenu::addSeparator() {
    if (!m_items.empty() && !m_items.back().separator) {
        Item sep;
        sep.separator = true;
        m_items.push_back(sep);
    }
}

// Lays the ring and list out around (0, 0), then shifts everything into the widget.
void MarkingMenu::layoutItems() {
    if (!m_items.empty() && m_items.back().separator) {
        m_items.pop_back();
    }
    QFont boldFont = font();
    boldFont.setBold(true);
    const QFontMetricsF fm(font());
    const QFontMetricsF bfm(boldFont);

    QRectF bounds(-kDeadZone, -kDeadZone, 2 * kDeadZone, 2 * kDeadZone);
    for (std::size_t i = 0; i < m_slots.size(); ++i) {
        if (!m_slots[i]) {
            m_slotRects[i] = {};
            continue;
        }
        const double w = fm.horizontalAdvance(m_slots[i]->text) + 24.0;
        const double angle = static_cast<double>(i) * std::numbers::pi / 4.0; // clockwise from north
        const QPointF c(std::sin(angle) * kRadius, -std::cos(angle) * kRadius);
        // Side slots hang outwards from the ring so long labels don't cross the middle.
        double x = c.x() - w / 2.0;
        if (c.x() > 1.0) {
            x = c.x() - 20.0;
        } else if (c.x() < -1.0) {
            x = c.x() - w + 20.0;
        }
        m_slotRects[i] = QRectF(x, c.y() - kSlotHeight / 2.0, w, kSlotHeight);
        bounds = bounds.united(m_slotRects[i]);
    }

    double listWidth = 160.0;
    for (const Item& item : m_items) {
        listWidth = std::max(listWidth, (item.bold ? bfm : fm).horizontalAdvance(item.text) + 32.0);
    }
    m_itemRects.clear();
    double y = kRadius + kListGap;
    for (const Item& item : m_items) {
        const double h = item.separator ? 7.0 : kRowHeight;
        m_itemRects.emplace_back(-listWidth / 2.0, y, listWidth, h);
        y += h;
    }
    if (!m_items.empty()) {
        m_listRect = QRectF(-listWidth / 2.0, kRadius + kListGap - 4.0, listWidth, y - (kRadius + kListGap) + 8.0);
        bounds = bounds.united(m_listRect);
    }

    bounds.adjust(-kMargin, -kMargin, kMargin, kMargin);
    const QPointF shift = -bounds.topLeft();
    for (QRectF& r : m_slotRects) {
        if (!r.isNull()) {
            r.translate(shift);
        }
    }
    for (QRectF& r : m_itemRects) {
        r.translate(shift);
    }
    m_listRect.translate(shift);
    m_centre = shift;
    resize(static_cast<int>(std::ceil(bounds.width())), static_cast<int>(std::ceil(bounds.height())));
}

void MarkingMenu::popupAt(QPoint globalPos) {
    layoutItems();
    QPoint topLeft = globalPos - m_centre.toPoint();
    // Keep it on screen; the centre then sits off the cursor, which is fine.
    if (const QScreen* screen = QGuiApplication::screenAt(globalPos)) {
        const QRect area = screen->availableGeometry();
        topLeft.setX(std::clamp(topLeft.x(), area.left(), std::max(area.left(), area.right() - width())));
        topLeft.setY(std::clamp(topLeft.y(), area.top(), std::max(area.top(), area.bottom() - height())));
    }
    move(topLeft);
    show();
    setFocus();
    m_hover = target(mapFromGlobal(QCursor::pos()).toPointF());
}

QRect MarkingMenu::itemRect(const QString& text) const {
    for (std::size_t i = 0; i < m_items.size() && i < m_itemRects.size(); ++i) {
        if (!m_items[i].separator && m_items[i].text == text) {
            return m_itemRects[i].toRect();
        }
    }
    return {};
}

std::optional<int> MarkingMenu::target(QPointF pos) const {
    for (std::size_t i = 0; i < m_itemRects.size(); ++i) {
        if (m_itemRects[i].contains(pos)) {
            if (m_items[i].separator || !m_items[i].enabled) {
                return std::nullopt;
            }
            return 8 + static_cast<int>(i);
        }
    }
    if (m_listRect.contains(pos)) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < m_slotRects.size(); ++i) {
        if (m_slots[i] && m_slotRects[i].contains(pos)) {
            return m_slots[i]->enabled ? std::optional<int>(static_cast<int>(i)) : std::nullopt;
        }
    }
    // Otherwise the direction from the middle picks the slot, as Fusion's gestures do.
    const QPointF d = pos - m_centre;
    if (std::hypot(d.x(), d.y()) < kDeadZone) {
        return std::nullopt;
    }
    const double angle = std::atan2(d.x(), -d.y()); // clockwise from north
    int slot = static_cast<int>(std::lround(angle / (std::numbers::pi / 4.0)));
    slot = (slot + 8) % 8;
    if (m_slots[static_cast<std::size_t>(slot)] && m_slots[static_cast<std::size_t>(slot)]->enabled) {
        return slot;
    }
    return std::nullopt;
}

void MarkingMenu::activate(int which) {
    std::function<void()> run;
    if (which < 8) {
        run = m_slots.at(static_cast<std::size_t>(which))->run;
    } else {
        run = m_items.at(static_cast<std::size_t>(which - 8)).run;
    }
    close();
    // Run after the popup has gone, so the command sees normal input again.
    if (run) {
        QTimer::singleShot(0, std::move(run));
    }
}

void MarkingMenu::mouseMoveEvent(QMouseEvent* event) {
    const auto hover = target(event->position());
    if (hover != m_hover) {
        m_hover = hover;
        update();
    }
}

void MarkingMenu::mouseReleaseEvent(QMouseEvent* event) {
    if (!rect().contains(event->position().toPoint())) {
        close();
        return;
    }
    if (const auto t = target(event->position())) {
        activate(*t);
    } else if (!m_listRect.contains(event->position())) {
        close(); // the middle, or a direction with nothing in it
    }
}

void MarkingMenu::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        close();
        return;
    }
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && m_hover) {
        activate(*m_hover);
        return;
    }
    QWidget::keyPressEvent(event);
}

void MarkingMenu::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QFont boldFont = font();
    boldFont.setBold(true);

    // The middle: a ring with a wedge pointing at the highlighted slot.
    p.setPen(QPen(QColor(40, 40, 40, 200), 1.5));
    p.setBrush(QColor(255, 255, 255, 170));
    p.drawEllipse(m_centre, kDeadZone - 6.0, kDeadZone - 6.0);
    if (m_hover && *m_hover < 8) {
        p.setPen(Qt::NoPen);
        p.setBrush(kHighlight);
        const double r = kDeadZone - 6.0;
        const QRectF box(m_centre.x() - r, m_centre.y() - r, 2 * r, 2 * r);
        // Qt angles: counter-clockwise from 3 o'clock, in 1/16 degree.
        const double centreDeg = 90.0 - *m_hover * 45.0;
        QPainterPath wedge(m_centre);
        wedge.arcTo(box, centreDeg - 22.5, 45.0);
        wedge.closeSubpath();
        p.drawPath(wedge);
    }

    for (std::size_t i = 0; i < m_slots.size(); ++i) {
        if (!m_slots[i]) {
            continue;
        }
        const bool hot = m_hover && *m_hover == static_cast<int>(i);
        p.setPen(Qt::NoPen);
        p.setBrush(hot ? kHighlight : kSlotFill);
        p.drawRoundedRect(m_slotRects[i], 4, 4);
        p.setPen(m_slots[i]->enabled ? kSlotText : kDisabled);
        p.setFont(m_slots[i]->bold ? boldFont : font());
        p.drawText(m_slotRects[i], Qt::AlignCenter, m_slots[i]->text);
    }

    if (m_items.empty()) {
        return;
    }
    p.setPen(QPen(QColor(0, 0, 0, 60), 1));
    p.setBrush(kListFill);
    p.drawRoundedRect(m_listRect, 3, 3);
    for (std::size_t i = 0; i < m_items.size(); ++i) {
        const Item& item = m_items[i];
        const QRectF r = m_itemRects[i];
        if (item.separator) {
            p.setPen(QColor(0, 0, 0, 50));
            p.drawLine(QPointF(r.left() + 8, r.center().y()), QPointF(r.right() - 8, r.center().y()));
            continue;
        }
        const bool hot = m_hover && *m_hover == 8 + static_cast<int>(i);
        if (hot) {
            p.setPen(Qt::NoPen);
            p.setBrush(kHighlight);
            p.drawRect(r.adjusted(2, 0, -2, 0));
        }
        p.setPen(!item.enabled ? kDisabled : (hot ? Qt::white : kListText));
        p.setFont(item.bold ? boldFont : font());
        p.drawText(r.adjusted(14, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, item.text);
    }
}

} // namespace fission::ui
