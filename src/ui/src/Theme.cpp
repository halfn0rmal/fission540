#include "fission/ui/Theme.h"

#include <QApplication>
#include <QFont>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QPolygonF>
#include <QRadialGradient>
#include <QStyleFactory>

#include <cmath>
#include <functional>
#include <numbers>
#include <tuple>

namespace fission::ui {
namespace {

// Palette shared by the icons.
const QColor kInk(70, 74, 80);        // geometry
const QColor kBlue(6, 150, 215);      // points, highlights
const QColor kLightBlue(170, 214, 240);
const QColor kOrange(232, 137, 43);   // constraints, construction
const QColor kRed(214, 64, 52);
const QColor kGreen(47, 158, 68);
const QColor kFace(214, 219, 226);
const QColor kFaceDark(176, 184, 194);

using Draw = std::function<void(QPainter&)>;

QPen pen(const QColor& c, double w = 2.0, Qt::PenStyle style = Qt::SolidLine) {
    QPen p(c, w, style, Qt::RoundCap, Qt::RoundJoin);
    if (style == Qt::DashLine) {
        p.setDashPattern({2.0, 1.6});
    }
    return p;
}

void dot(QPainter& p, QPointF c, double r = 2.6, const QColor& fill = kBlue) {
    p.setPen(QPen(Qt::white, 1.0));
    p.setBrush(fill);
    p.drawEllipse(c, r, r);
    p.setBrush(Qt::NoBrush);
}

void arrowHead(QPainter& p, QPointF tip, QPointF from, double size = 4.5, const QColor& c = kInk) {
    const QPointF d = tip - from;
    const double len = std::hypot(d.x(), d.y());
    if (len < 1e-6) {
        return;
    }
    const QPointF u = d / len;
    const QPointF n(-u.y(), u.x());
    QPolygonF head;
    head << tip << tip - u * size + n * size * 0.55 << tip - u * size - n * size * 0.55;
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawPolygon(head);
    p.setBrush(Qt::NoBrush);
}

// An isometric block: top face, two side faces, outlined.
void block(QPainter& p, QPointF base, double w, double h, const QColor& top) {
    const QPointF ex(w * 0.5, w * 0.28);
    const QPointF ey(-w * 0.5, w * 0.28);
    const QPointF up(0, -h);
    const QPointF b = base;                 // front-bottom corner
    const QPolygonF left{b, b - ey, b - ey + up, b + up};
    const QPolygonF right{b, b - ex, b - ex + up, b + up};
    const QPolygonF lid{b + up, b - ex + up, b - ex - ey + up, b - ey + up};
    p.setPen(pen(kInk, 1.4));
    p.setBrush(kFaceDark);
    p.drawPolygon(left);
    p.setBrush(kFace);
    p.drawPolygon(right);
    p.setBrush(top);
    p.drawPolygon(lid);
    p.setBrush(Qt::NoBrush);
}

const QHash<QString, Draw>& drawings() {
    static const QHash<QString, Draw> table = [] {
        QHash<QString, Draw> d;

        // --- sketch geometry ---
        d["line"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawLine(QPointF(6, 25), QPointF(26, 7));
            dot(p, {6, 25});
            dot(p, {26, 7});
        };
        d["rectangle"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawRect(QRectF(5, 8, 22, 16));
            dot(p, {5, 24});
            dot(p, {27, 8});
        };
        d["centerRectangle"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawRect(QRectF(5, 8, 22, 16));
            p.setPen(pen(kInk, 1.2, Qt::DashLine));
            p.drawLine(QPointF(5, 24), QPointF(27, 8));
            dot(p, {16, 16});
            dot(p, {27, 8});
        };
        d["polygon"] = [](QPainter& p) {
            QPolygonF hex;
            for (int i = 0; i < 6; ++i) {
                const double t = std::numbers::pi / 6.0 + i * std::numbers::pi / 3.0;
                hex << QPointF(16 + 11.5 * std::cos(t), 16 + 11.5 * std::sin(t));
            }
            p.setPen(pen(kInk));
            p.drawPolygon(hex);
            dot(p, {16, 16});
            dot(p, hex[0]);
        };
        d["slot"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawRoundedRect(QRectF(3, 10, 26, 12), 6, 6);
            dot(p, {9, 16});
            dot(p, {23, 16});
        };
        d["sketchFillet"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawLine(QPointF(5, 27), QPointF(5, 15));
            p.drawLine(QPointF(17, 5), QPointF(27, 5));
            p.setPen(pen(kBlue, 2.4));
            QPainterPath round;
            round.moveTo(5, 15);
            round.quadTo(5, 5, 17, 5);
            p.drawPath(round);
            p.setPen(pen(kInk, 1.0, Qt::DashLine));
            p.drawLine(QPointF(5, 15), QPointF(5, 5));
            p.drawLine(QPointF(5, 5), QPointF(17, 5));
        };
        d["mirror"] = [](QPainter& p) {
            p.setPen(pen(kOrange, 1.4, Qt::DashLine));
            p.drawLine(QPointF(16, 3), QPointF(16, 29));
            p.setPen(pen(kInk, 1.8));
            p.drawPolygon(QPolygonF{{13, 8}, {13, 24}, {4, 24}});
            p.setPen(pen(kBlue, 1.8));
            p.drawPolygon(QPolygonF{{19, 8}, {19, 24}, {28, 24}});
        };
        d["circle"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawEllipse(QPointF(16, 16), 10.5, 10.5);
            dot(p, {16, 16}, 2.2);
        };
        d["arc"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawArc(QRectF(5, 8, 22, 22), 0 * 16, 180 * 16);
            dot(p, {5, 19});
            dot(p, {27, 19});
            dot(p, {16, 8});
        };
        d["point"] = [](QPainter& p) {
            p.setPen(pen(kInk, 1.2, Qt::DashLine));
            p.drawLine(QPointF(16, 6), QPointF(16, 26));
            p.drawLine(QPointF(6, 16), QPointF(26, 16));
            dot(p, {16, 16}, 3.4);
        };
        d["project"] = [](QPainter& p) {
            // A block above a plane, its outline dropped onto the plane.
            QPolygonF plane{{3, 25}, {16, 30}, {29, 25}, {16, 20}};
            p.setPen(pen(kInk, 1.0));
            p.setBrush(QColor(255, 236, 200));
            p.drawPolygon(plane);
            p.setBrush(Qt::NoBrush);
            block(p, {16, 13}, 13, 6, kFace);
            p.setPen(pen(kOrange, 1.1, Qt::DashLine));
            p.drawLine(QPointF(9.5, 9.4), QPointF(9.5, 21.4));
            p.drawLine(QPointF(22.5, 9.4), QPointF(22.5, 21.4));
            p.setPen(pen(kBlue, 1.8));
            p.drawPolygon(QPolygonF{{9.5, 25}, {16, 27.6}, {22.5, 25}, {16, 22.4}});
        };
        d["dimension"] = [](QPainter& p) {
            p.setPen(pen(kInk, 1.4));
            p.drawLine(QPointF(5, 9), QPointF(5, 25));
            p.drawLine(QPointF(27, 9), QPointF(27, 25));
            p.setPen(pen(kBlue, 1.4));
            p.drawLine(QPointF(7, 18), QPointF(25, 18));
            arrowHead(p, {6, 18}, {16, 18}, 4.5, kBlue);
            arrowHead(p, {26, 18}, {16, 18}, 4.5, kBlue);
            p.setPen(kInk);
            QFont f = p.font();
            f.setPixelSize(8);
            f.setBold(true);
            p.setFont(f);
            p.drawText(QRectF(8, 6, 16, 10), Qt::AlignCenter, "10");
        };

        // --- modify ---
        d["trim"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawLine(QPointF(11, 4), QPointF(11, 28));
            p.drawLine(QPointF(21, 4), QPointF(21, 28));
            p.drawLine(QPointF(4, 16), QPointF(11, 16));
            p.drawLine(QPointF(21, 16), QPointF(28, 16));
            p.setPen(pen(kRed, 1.6, Qt::DashLine));
            p.drawLine(QPointF(12.5, 16), QPointF(19.5, 16));
            p.setPen(pen(kRed, 1.4));
            p.drawLine(QPointF(14, 11), QPointF(18, 7));
            p.drawLine(QPointF(14, 7), QPointF(18, 11));
        };
        d["extend"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawLine(QPointF(26, 4), QPointF(26, 28));
            p.drawLine(QPointF(4, 16), QPointF(13, 16));
            p.setPen(pen(kBlue, 1.6, Qt::DashLine));
            p.drawLine(QPointF(14, 16), QPointF(21, 16));
            arrowHead(p, {25, 16}, {14, 16}, 5, kBlue);
        };
        d["construction"] = [](QPainter& p) {
            p.setPen(pen(kOrange, 2.0, Qt::DashLine));
            p.drawLine(QPointF(5, 26), QPointF(27, 6));
            dot(p, {5, 26}, 2.4, kOrange);
            dot(p, {27, 6}, 2.4, kOrange);
        };
        d["delete"] = [](QPainter& p) {
            p.setPen(pen(kRed, 3.0));
            p.drawLine(QPointF(9, 9), QPointF(23, 23));
            p.drawLine(QPointF(23, 9), QPointF(9, 23));
        };
        d["undo"] = [](QPainter& p) {
            QPainterPath path;
            path.moveTo(25, 23);
            path.cubicTo(25, 12, 18, 10, 9, 12);
            p.setPen(pen(kInk, 2.2));
            p.drawPath(path);
            arrowHead(p, {6, 12.8}, {12, 11.5}, 7);
        };
        d["redo"] = [](QPainter& p) {
            QPainterPath path;
            path.moveTo(7, 23);
            path.cubicTo(7, 12, 14, 10, 23, 12);
            p.setPen(pen(kInk, 2.2));
            p.drawPath(path);
            arrowHead(p, {26, 12.8}, {20, 11.5}, 7);
        };

        // --- constraints: geometry in ink, the constraint mark in orange ---
        d["coincident"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawLine(QPointF(4, 24), QPointF(16, 14));
            p.drawLine(QPointF(16, 14), QPointF(28, 22));
            dot(p, {16, 14}, 3.6, kOrange);
        };
        d["collinear"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawLine(QPointF(4, 24), QPointF(13, 17));
            p.drawLine(QPointF(19, 12.4), QPointF(28, 5.4));
            p.setPen(pen(kOrange, 1.2, Qt::DashLine));
            p.drawLine(QPointF(13, 17), QPointF(19, 12.4));
        };
        d["concentric"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawEllipse(QPointF(16, 16), 11, 11);
            p.drawEllipse(QPointF(16, 16), 5.5, 5.5);
            dot(p, {16, 16}, 2.2, kOrange);
        };
        d["midpoint"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawLine(QPointF(4, 22), QPointF(28, 22));
            p.drawLine(QPointF(16, 6), QPointF(16, 22));
            p.setPen(Qt::NoPen);
            p.setBrush(kOrange);
            p.drawPolygon(QPolygonF{{16, 17}, {20.5, 22}, {16, 27}, {11.5, 22}});
            p.setBrush(Qt::NoBrush);
        };
        d["fix"] = [](QPainter& p) {
            p.setPen(pen(kOrange, 2.0));
            p.drawRoundedRect(QRectF(8, 14, 16, 13), 2, 2);
            p.drawArc(QRectF(11, 5, 10, 16), 0, 180 * 16);
            p.setPen(Qt::NoPen);
            p.setBrush(kOrange);
            p.drawEllipse(QPointF(16, 20.5), 2, 2);
            p.setBrush(Qt::NoBrush);
        };
        d["parallel"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawLine(QPointF(5, 21), QPointF(19, 5));
            p.drawLine(QPointF(13, 27), QPointF(27, 11));
            p.setPen(pen(kOrange, 1.6));
            p.drawLine(QPointF(13, 17), QPointF(16.5, 20));
        };
        d["perpendicular"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawLine(QPointF(6, 26), QPointF(28, 26));
            p.drawLine(QPointF(10, 4), QPointF(10, 26));
            p.setPen(pen(kOrange, 1.6));
            p.drawLine(QPointF(10, 19), QPointF(17, 19));
            p.drawLine(QPointF(17, 19), QPointF(17, 26));
        };
        d["horizontal"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawLine(QPointF(4, 20), QPointF(28, 20));
            dot(p, {4, 20}, 2.2);
            dot(p, {28, 20}, 2.2);
            p.setPen(pen(kOrange, 1.6));
            QFont f = p.font();
            f.setPixelSize(11);
            f.setBold(true);
            p.setFont(f);
            p.setPen(kOrange);
            p.drawText(QRectF(10, 2, 12, 14), Qt::AlignCenter, "H");
        };
        d["vertical"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawLine(QPointF(12, 4), QPointF(12, 28));
            dot(p, {12, 4}, 2.2);
            dot(p, {12, 28}, 2.2);
            QFont f = p.font();
            f.setPixelSize(11);
            f.setBold(true);
            p.setFont(f);
            p.setPen(kOrange);
            p.drawText(QRectF(16, 9, 12, 14), Qt::AlignCenter, "V");
        };
        d["tangent"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawEllipse(QPointF(16, 18), 8, 8);
            p.drawLine(QPointF(3, 10), QPointF(29, 10));
            dot(p, {16, 10}, 2.6, kOrange);
        };
        d["equal"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawLine(QPointF(4, 8), QPointF(28, 8));
            p.drawLine(QPointF(4, 26), QPointF(28, 26));
            p.setPen(pen(kOrange, 2.0));
            p.drawLine(QPointF(10, 14.5), QPointF(22, 14.5));
            p.drawLine(QPointF(10, 19.5), QPointF(22, 19.5));
        };
        d["symmetric"] = [](QPainter& p) {
            p.setPen(pen(kOrange, 1.4, Qt::DashLine));
            p.drawLine(QPointF(16, 3), QPointF(16, 29));
            p.setPen(pen(kInk));
            p.drawArc(QRectF(2, 8, 14, 16), 90 * 16, 180 * 16);
            p.drawArc(QRectF(16, 8, 14, 16), 270 * 16, 180 * 16);
            dot(p, {9, 24}, 2.2);
            dot(p, {23, 24}, 2.2);
        };

        // --- solid ---
        d["sketch"] = [](QPainter& p) {
            QPolygonF plane{{2, 20}, {16, 27}, {30, 20}, {16, 13}};
            p.setPen(pen(kInk, 1.2));
            p.setBrush(QColor(255, 236, 200));
            p.drawPolygon(plane);
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 1.8));
            p.drawPolygon(QPolygonF{{9, 20}, {16, 23.5}, {23, 20}, {16, 16.5}});
            // pencil
            p.save();
            p.translate(20, 4);
            p.rotate(45);
            p.setPen(pen(kInk, 1.0));
            p.setBrush(kOrange);
            p.drawRect(QRectF(0, -2, 11, 4));
            p.setBrush(kInk);
            p.drawPolygon(QPolygonF{{11, -2}, {14.5, 0}, {11, 2}});
            p.restore();
        };
        d["extrude"] = [](QPainter& p) {
            block(p, {14, 28}, 18, 9, kLightBlue);
            p.setPen(pen(kBlue, 2.0));
            p.drawLine(QPointF(25, 22), QPointF(25, 8));
            arrowHead(p, {25, 3}, {25, 10}, 6, kBlue);
        };
        d["box"] = [](QPainter& p) { block(p, {16, 29}, 22, 12, kLightBlue); };
        d["cylinder"] = [](QPainter& p) {
            // An upright cylinder: shaded side, light top.
            p.setPen(pen(kInk, 1.4));
            p.setBrush(kFace);
            QPainterPath side;
            side.moveTo(7, 8);
            side.lineTo(7, 25);
            side.arcTo(QRectF(7, 21, 18, 8), 180, 180);
            side.lineTo(25, 8);
            side.closeSubpath();
            p.drawPath(side);
            p.setBrush(kLightBlue);
            p.drawEllipse(QRectF(7, 4, 18, 8));
            p.setBrush(Qt::NoBrush);
        };
        d["sphere"] = [](QPainter& p) {
            // A ball with an equator and a highlight.
            QRadialGradient shade(QPointF(12, 11), 15);
            shade.setColorAt(0, QColor(236, 244, 250));
            shade.setColorAt(1, kLightBlue);
            p.setPen(pen(kInk, 1.4));
            p.setBrush(shade);
            p.drawEllipse(QPointF(16, 16), 11.5, 11.5);
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 1.1, Qt::DashLine));
            p.drawEllipse(QRectF(4.5, 12.5, 23, 7));
        };
        d["torus"] = [](QPainter& p) {
            // A ring seen from above at a slant: outer and inner ellipses.
            p.setPen(pen(kInk, 1.4));
            p.setBrush(kLightBlue);
            QPainterPath ring;
            ring.addEllipse(QRectF(3, 8, 26, 16));
            ring.addEllipse(QRectF(11, 13, 10, 5));
            ring.setFillRule(Qt::OddEvenFill);
            p.drawPath(ring);
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 1.1));
            p.drawArc(QRectF(7, 11, 18, 10), 200 * 16, 140 * 16);
        };
        d["revolve"] = [](QPainter& p) {
            // A vase-like solid of revolution beside its dashed axis, with a turning arrow.
            p.setPen(pen(kOrange, 1.4, Qt::DashLine));
            p.drawLine(QPointF(16, 3), QPointF(16, 29));
            QPainterPath body;
            body.moveTo(9, 27);
            body.cubicTo(5, 20, 12, 15, 10, 9);
            body.lineTo(22, 9);
            body.cubicTo(20, 15, 27, 20, 23, 27);
            body.closeSubpath();
            p.setPen(pen(kInk, 1.4));
            p.setBrush(kLightBlue);
            p.drawPath(body);
            p.setBrush(kFace);
            p.drawEllipse(QRectF(10, 6.5, 12, 5));
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 1.8));
            p.drawArc(QRectF(4, 21, 24, 9), 200 * 16, 140 * 16);
            arrowHead(p, {27.5, 24.5}, {25, 28.5}, 5, kBlue);
        };
        d["plane"] = [](QPainter& p) {
            // Two parallel planes in perspective, the upper one offset by an arrow.
            const QPolygonF lower{{3, 25}, {12, 19}, {29, 19}, {20, 25}};
            const QPolygonF upper{{3, 12}, {12, 6}, {29, 6}, {20, 12}};
            p.setPen(pen(kInk, 1.2));
            p.setBrush(kFace);
            p.drawPolygon(lower);
            p.setBrush(QColor(245, 190, 110));
            p.drawPolygon(upper);
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 1.8));
            p.drawLine(QPointF(16, 21), QPointF(16, 13));
            arrowHead(p, {16, 9.5}, {16, 14}, 4.5, kBlue);
        };
        d["anglePlane"] = [](QPainter& p) {
            // A flat plane and a second one hinged on its edge, tilted up.
            p.setPen(pen(kInk, 1.2));
            p.setBrush(kFace);
            p.drawPolygon(QPolygonF{{3, 26}, {12, 20}, {29, 20}, {20, 26}});
            p.setBrush(QColor(245, 190, 110));
            p.drawPolygon(QPolygonF{{12, 20}, {29, 20}, {25, 5}, {8, 5}});
            p.setPen(pen(kBlue, 2.0));
            p.drawLine(QPointF(10, 20), QPointF(31, 20));
            p.setPen(pen(kBlue, 1.3));
            p.drawArc(QRectF(-1, 11, 18, 18), 90 * 16, 60 * 16);
        };
        d["tangentPlane"] = [](QPainter& p) {
            // A cylinder end-on with a plane touching its top.
            p.setPen(pen(kInk, 1.3));
            p.setBrush(kFace);
            p.drawEllipse(QRectF(8, 12, 16, 16));
            p.setBrush(QColor(245, 190, 110));
            p.drawPolygon(QPolygonF{{2, 12}, {9, 7}, {30, 7}, {23, 12}});
            p.setPen(Qt::NoPen);
            p.setBrush(kBlue);
            p.drawEllipse(QPointF(16, 12), 2.0, 2.0);
        };
        d["midplane"] = [](QPainter& p) {
            // Two planes with the middle one highlighted.
            p.setPen(pen(kInk, 1.1));
            p.setBrush(kFace);
            p.drawPolygon(QPolygonF{{3, 28}, {11, 23}, {29, 23}, {21, 28}});
            p.drawPolygon(QPolygonF{{3, 9}, {11, 4}, {29, 4}, {21, 9}});
            p.setBrush(QColor(245, 190, 110));
            p.setPen(pen(kInk, 1.2, Qt::DashLine));
            p.drawPolygon(QPolygonF{{3, 18.5}, {11, 13.5}, {29, 13.5}, {21, 18.5}});
        };
        d["threePointPlane"] = [](QPainter& p) {
            p.setPen(pen(kInk, 1.2));
            p.setBrush(QColor(245, 190, 110));
            const QPolygonF tri{{4, 25}, {28, 22}, {14, 6}};
            p.drawPolygon(QPolygonF{{2, 27}, {11, 21}, {30, 21}, {21, 27}});
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 1.2, Qt::DashLine));
            p.drawPolygon(tri);
            p.setPen(Qt::NoPen);
            p.setBrush(kBlue);
            for (const QPointF& q : tri) {
                p.drawEllipse(q, 2.4, 2.4);
            }
        };
        d["cylinderAxis"] = [](QPainter& p) {
            // A cylinder with its axis running through it.
            p.setPen(pen(kInk, 1.2));
            p.setBrush(kFace);
            p.drawRect(QRectF(9, 9, 14, 16));
            p.drawEllipse(QRectF(9, 22, 14, 5));
            p.setBrush(QColor(225, 229, 234));
            p.drawEllipse(QRectF(9, 6.5, 14, 5));
            p.setPen(pen(QColor(205, 120, 30), 2.0, Qt::DashLine));
            p.drawLine(QPointF(16, 1), QPointF(16, 31));
        };
        d["twoPointAxis"] = [](QPainter& p) {
            p.setPen(pen(QColor(205, 120, 30), 2.0, Qt::DashLine));
            p.drawLine(QPointF(3, 29), QPointF(29, 3));
            p.setPen(Qt::NoPen);
            p.setBrush(kBlue);
            p.drawEllipse(QPointF(9, 23), 3.0, 3.0);
            p.drawEllipse(QPointF(23, 9), 3.0, 3.0);
        };
        d["edgeAxis"] = [](QPainter& p) {
            block(p, {16, 29}, 22, 10, kFace);
            p.setPen(pen(QColor(205, 120, 30), 2.0, Qt::DashLine));
            p.drawLine(QPointF(1, 19), QPointF(31, 19));
        };
        d["properties"] = [](QPainter& p) {
            // A body with a list of figures beside it.
            block(p, {12, 28}, 16, 10, kFace);
            p.setPen(pen(kInk, 1.2));
            p.setBrush(QColor(250, 250, 250));
            p.drawRoundedRect(QRectF(17, 4, 13, 17), 1.5, 1.5);
            p.setPen(pen(kBlue, 1.4));
            for (const double y : {8.5, 12.5, 16.5}) {
                p.drawLine(QPointF(19.5, y), QPointF(27.5, y));
            }
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(220, 60, 60));
            p.drawEllipse(QPointF(12, 21), 2.0, 2.0);
        };
        d["hole"] = [](QPainter& p) {
            block(p, {16, 29}, 22, 10, kFace);
            // The hole on the top face, and its axis going down.
            p.setPen(pen(kInk, 1.3));
            p.setBrush(QColor(120, 128, 138));
            p.drawEllipse(QRectF(11, 10.5, 10, 5.6));
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 1.4, Qt::DashLine));
            p.drawLine(QPointF(16, 2), QPointF(16, 11));
            arrowHead(p, {16, 12}, {16, 7}, 4, kBlue);
        };
        d["rectPattern"] = [](QPainter& p) {
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    const QRectF r(4 + i * 9.0, 4 + j * 9.0, 6, 6);
                    p.setPen(pen(i == 0 && j == 0 ? kBlue : kInk, 1.3));
                    p.setBrush(i == 0 && j == 0 ? kLightBlue : kFace);
                    p.drawRect(r);
                }
            }
            p.setBrush(Qt::NoBrush);
        };
        d["circPattern"] = [](QPainter& p) {
            p.setPen(pen(kOrange, 1.0, Qt::DashLine));
            p.drawEllipse(QPointF(16, 16), 10, 10);
            for (int i = 0; i < 6; ++i) {
                const double t = i * std::numbers::pi / 3.0 - std::numbers::pi / 2.0;
                const QPointF c(16 + 10 * std::cos(t), 16 + 10 * std::sin(t));
                p.setPen(pen(i == 0 ? kBlue : kInk, 1.3));
                p.setBrush(i == 0 ? kLightBlue : kFace);
                p.drawEllipse(c, 3.2, 3.2);
            }
            p.setBrush(Qt::NoBrush);
            dot(p, {16, 16}, 2.0, kOrange);
        };
        d["fillet"] = [](QPainter& p) {
            // A block corner rounded off, the round highlighted.
            QPainterPath solid;
            solid.moveTo(5, 28);
            solid.lineTo(5, 6);
            solid.lineTo(15, 6);
            solid.quadTo(27, 6, 27, 18);
            solid.lineTo(27, 28);
            solid.closeSubpath();
            p.setPen(pen(kInk, 1.4));
            p.setBrush(kFace);
            p.drawPath(solid);
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 2.6));
            QPainterPath round;
            round.moveTo(15, 6);
            round.quadTo(27, 6, 27, 18);
            p.drawPath(round);
        };
        d["chamfer"] = [](QPainter& p) {
            const QPolygonF solid{{5, 28}, {5, 6}, {17, 6}, {27, 16}, {27, 28}};
            p.setPen(pen(kInk, 1.4));
            p.setBrush(kFace);
            p.drawPolygon(solid);
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 2.6));
            p.drawLine(QPointF(17, 6), QPointF(27, 16));
        };
        d["shell"] = [](QPainter& p) {
            // An open box seen from above: outer block with the inside cut away.
            block(p, {16, 29}, 22, 12, kFace);
            const QPointF b(16, 17); // top front corner
            const QPolygonF inner{b + QPointF(0, -2.2), b + QPointF(-7.6, -6.4), b + QPointF(0, -10.6),
                                  b + QPointF(7.6, -6.4)};
            p.setPen(pen(kInk, 1.2));
            p.setBrush(QColor(140, 150, 162));
            p.drawPolygon(inner);
            p.setBrush(Qt::NoBrush);
        };
        d["ellipse"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawEllipse(QPointF(16, 16), 12.5, 7.5);
            p.setPen(pen(kOrange, 1.0, Qt::DashLine));
            p.drawLine(QPointF(16, 16), QPointF(28.5, 16));
            p.drawLine(QPointF(16, 16), QPointF(16, 8.5));
            dot(p, {16, 16});
            dot(p, {28.5, 16});
        };
        d["twoPointCircle"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawEllipse(QPointF(16, 16), 10.5, 10.5);
            p.setPen(pen(kOrange, 1.0, Qt::DashLine));
            p.drawLine(QPointF(8.6, 23.4), QPointF(23.4, 8.6));
            dot(p, {8.6, 23.4});
            dot(p, {23.4, 8.6});
        };
        d["threePointCircle"] = [](QPainter& p) {
            p.setPen(pen(kInk));
            p.drawEllipse(QPointF(16, 16), 10.5, 10.5);
            dot(p, {5.5, 16});
            dot(p, {23.4, 8.6});
            dot(p, {21.3, 25.1});
        };
        d["centerArc"] = [](QPainter& p) {
            p.setPen(pen(kInk, 2.0));
            p.drawArc(QRectF(5, 5, 22, 22), 0, 120 * 16);
            p.setPen(pen(kOrange, 1.0, Qt::DashLine));
            p.drawLine(QPointF(16, 16), QPointF(27, 16));
            p.drawLine(QPointF(16, 16), QPointF(10.5, 6.5));
            dot(p, {16, 16});
            dot(p, {27, 16});
            dot(p, {10.5, 6.5});
        };
        d["tangentArc"] = [](QPainter& p) {
            p.setPen(pen(kInk, 2.0));
            p.drawLine(QPointF(3, 24), QPointF(14, 24));
            QPainterPath arc;
            arc.moveTo(14, 24);
            arc.cubicTo(24, 24, 28, 16, 26, 6);
            p.drawPath(arc);
            dot(p, {14, 24});
            dot(p, {26, 6});
        };
        d["threePointRectangle"] = [](QPainter& p) {
            p.setPen(pen(kInk, 2.0));
            p.drawPolygon(QPolygonF{{4, 20}, {18, 6}, {28, 16}, {14, 30}});
            dot(p, {4, 20});
            dot(p, {18, 6});
            dot(p, {28, 16});
        };
        d["pipe"] = [](QPainter& p) {
            // A bent tube with its round open end.
            QPainterPath path;
            path.moveTo(6, 27);
            path.lineTo(6, 16);
            path.quadTo(6, 7, 15, 7);
            path.lineTo(27, 7);
            p.setPen(pen(kFaceDark, 8.0));
            p.drawPath(path);
            p.setPen(pen(kFace, 5.5));
            p.drawPath(path);
            p.setPen(pen(kBlue, 1.5));
            p.setBrush(kLightBlue);
            p.drawEllipse(QPointF(6, 27), 4.2, 1.8);
            p.setBrush(Qt::NoBrush);
        };
        d["coil"] = [](QPainter& p) {
            // A spring: slanted loops.
            p.setPen(pen(kInk, 1.8));
            for (int i = 0; i < 4; ++i) {
                const double y = 6 + i * 6.0;
                p.drawEllipse(QRectF(7, y, 18, 6));
            }
            p.setPen(pen(kBlue, 1.8));
            p.drawLine(QPointF(16, 2), QPointF(16, 30));
        };
        d["thread"] = [](QPainter& p) {
            // A threaded shaft: a grey rod with slanted crests.
            p.setPen(pen(kInk, 1.2));
            p.setBrush(QColor(170, 178, 188));
            p.drawRect(QRectF(10, 4, 12, 24));
            p.setPen(pen(kInk, 1.6));
            for (int i = 0; i < 5; ++i) {
                const double y = 6.5 + i * 4.6;
                p.drawLine(QPointF(8, y + 1.6), QPointF(24, y - 1.6));
            }
            p.setBrush(Qt::NoBrush);
        };
        d["appearance"] = [](QPainter& p) {
            // A shaded sphere over a paint swatch.
            QRadialGradient g(QPointF(13, 11), 12);
            g.setColorAt(0.0, QColor(255, 255, 255));
            g.setColorAt(0.35, QColor(120, 170, 230));
            g.setColorAt(1.0, QColor(30, 70, 140));
            p.setPen(pen(kInk, 1.0));
            p.setBrush(g);
            p.drawEllipse(QPointF(16, 15), 11, 11);
            p.setBrush(QColor(232, 137, 43));
            p.drawRoundedRect(QRectF(19, 21, 10, 8), 2, 2);
            p.setBrush(Qt::NoBrush);
        };
        d["section"] = [](QPainter& p) {
            // A block cut open, the cut face hatched.
            block(p, {14, 29}, 18, 12, kFace);
            p.setPen(pen(kRed, 1.3));
            p.setBrush(QColor(240, 180, 170));
            const QPolygonF cut{{14, 17}, {23, 12}, {23, 24}, {14, 29}};
            p.drawPolygon(cut);
            p.setBrush(Qt::NoBrush);
            for (int i = 0; i < 4; ++i) {
                p.drawLine(QPointF(14, 20 + i * 3.0), QPointF(23, 15 + i * 3.0));
            }
            p.setPen(pen(kOrange, 1.2, Qt::DashLine));
            p.drawPolyline(QPolygonF{{24, 4}, {24, 27}});
        };
        d["draft"] = [](QPainter& p) {
            // A block whose side leans in, with the pull arrow.
            p.setPen(pen(kInk, 1.3));
            p.setBrush(kFace);
            p.drawPolygon(QPolygonF{{4, 28}, {22, 28}, {18, 10}, {4, 10}});
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 2.2));
            p.drawLine(QPointF(22, 28), QPointF(18, 10));
            p.setPen(pen(kOrange, 1.0, Qt::DashLine));
            p.drawLine(QPointF(22, 28), QPointF(22, 8));
            p.setPen(pen(kBlue, 1.6));
            p.drawLine(QPointF(27, 26), QPointF(27, 8));
            arrowHead(p, {27, 4}, {27, 9}, 4.0, kBlue);
        };
        d["measure"] = [](QPainter& p) {
            // A ruler with a dimension arrow over it.
            p.setPen(pen(kInk, 1.3));
            p.setBrush(QColor(240, 210, 120));
            p.drawRect(QRectF(3, 17, 26, 9));
            p.setBrush(Qt::NoBrush);
            for (int i = 0; i < 6; ++i) {
                const double x = 6 + i * 4.0;
                p.drawLine(QPointF(x, 17), QPointF(x, i % 2 == 0 ? 22 : 20));
            }
            p.setPen(pen(kBlue, 1.6));
            p.drawLine(QPointF(6, 9), QPointF(26, 9));
            arrowHead(p, {4, 9}, {9, 9}, 4.0, kBlue);
            arrowHead(p, {28, 9}, {23, 9}, 4.0, kBlue);
        };
        d["combine"] = [](QPainter& p) {
            // Two overlapping blocks merging.
            block(p, {12, 29}, 14, 10, kFace);
            block(p, {20, 25}, 14, 10, kLightBlue);
        };
        d["splitBody"] = [](QPainter& p) {
            // A block with a cutting plane through it.
            block(p, {16, 29}, 22, 12, kFace);
            p.setPen(pen(kOrange, 1.6));
            p.setBrush(QColor(245, 170, 50, 110));
            p.drawPolygon(QPolygonF{{9, 4}, {9, 22}, {23, 30}, {23, 12}});
            p.setBrush(Qt::NoBrush);
        };
        d["scale"] = [](QPainter& p) {
            // A small block and a bigger outline, with a diagonal arrow.
            p.setPen(pen(kInk, 1.4, Qt::DashLine));
            p.drawRect(QRectF(4, 4, 24, 24));
            p.setPen(pen(kInk, 1.4));
            p.setBrush(kFace);
            p.drawRect(QRectF(4, 16, 12, 12));
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 1.8));
            p.drawLine(QPointF(14, 18), QPointF(25, 7));
            arrowHead(p, {27, 5}, {22, 10}, 4.5, kBlue);
        };
        d["sweep"] = [](QPainter& p) {
            // A tube following a curved path from a profile circle.
            QPainterPath path;
            path.moveTo(7, 26);
            path.cubicTo(7, 12, 14, 7, 27, 7);
            p.setPen(pen(kFaceDark, 7.0));
            p.drawPath(path);
            p.setPen(pen(kFace, 4.5));
            p.drawPath(path);
            p.setPen(pen(kOrange, 1.0, Qt::DashLine));
            p.drawPath(path);
            p.setPen(pen(kBlue, 1.6));
            p.setBrush(kLightBlue);
            p.drawEllipse(QPointF(7, 26), 4.5, 2.2);
            p.setBrush(Qt::NoBrush);
        };
        d["loft"] = [](QPainter& p) {
            // A square below blending into a smaller one above.
            p.setPen(pen(kInk, 1.2));
            p.setBrush(kFace);
            p.drawPolygon(QPolygonF{{5, 26}, {27, 26}, {21, 8}, {11, 8}});
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 1.6));
            p.setBrush(kLightBlue);
            p.drawPolygon(QPolygonF{{5, 26}, {16, 29}, {27, 26}, {16, 23}});
            p.drawPolygon(QPolygonF{{11, 8}, {16, 9.5}, {21, 8}, {16, 6.5}});
            p.setBrush(Qt::NoBrush);
        };
        d["orbit"] = [](QPainter& p) {
            // A globe with an arrow round it.
            p.setPen(pen(kInk, 1.4));
            p.drawEllipse(QPointF(16, 16), 9, 9);
            p.drawEllipse(QRectF(11, 7, 10, 18));
            p.setPen(pen(kBlue, 1.8));
            QPainterPath arc;
            arc.arcMoveTo(QRectF(3, 9, 26, 14), 200);
            arc.arcTo(QRectF(3, 9, 26, 14), 200, 220);
            p.drawPath(arc);
            arrowHead(p, {27.5, 13}, {25, 18.5}, 4.2, kBlue);
        };
        d["pan"] = [](QPainter& p) {
            // An open hand: palm and fingers.
            p.setPen(pen(kInk, 1.4));
            p.setBrush(kFace);
            QPainterPath hand;
            hand.addRoundedRect(QRectF(9, 15, 14, 12), 4, 4);
            p.drawPath(hand);
            for (int i = 0; i < 4; ++i) {
                p.drawRoundedRect(QRectF(9.5 + i * 3.4, 6 + (i == 0 || i == 3 ? 3 : 0), 3, 11), 1.5, 1.5);
            }
            p.drawRoundedRect(QRectF(4.5, 16, 6, 3), 1.5, 1.5);
            p.setBrush(Qt::NoBrush);
        };
        d["zoom"] = [](QPainter& p) {
            p.setPen(pen(kInk, 1.8));
            p.drawEllipse(QPointF(13, 13), 8, 8);
            p.setPen(pen(kInk, 3.0));
            p.drawLine(QPointF(19, 19), QPointF(27, 27));
            p.setPen(pen(kBlue, 1.8));
            p.drawLine(QPointF(9, 13), QPointF(17, 13));
            p.drawLine(QPointF(13, 9), QPointF(13, 17));
        };
        d["lookAt"] = [](QPainter& p) {
            // A face seen square on, with an eye-line arrow onto it.
            p.setPen(pen(kInk, 1.4));
            p.setBrush(kLightBlue);
            p.drawRect(QRectF(13, 6, 15, 20));
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 1.8));
            p.drawLine(QPointF(3, 16), QPointF(11, 16));
            arrowHead(p, {13, 16}, {8, 16}, 4.2, kBlue);
        };
        d["display"] = [](QPainter& p) {
            // A monitor.
            p.setPen(pen(kInk, 1.6));
            p.setBrush(kFace);
            p.drawRoundedRect(QRectF(4, 6, 24, 16), 2, 2);
            p.setBrush(kLightBlue);
            p.drawRect(QRectF(7, 9, 18, 10));
            p.setBrush(Qt::NoBrush);
            p.drawLine(QPointF(16, 22), QPointF(16, 26));
            p.drawLine(QPointF(10, 27), QPointF(22, 27));
        };
        d["parameters"] = [](QPainter& p) {
            // "fx" over a small table.
            p.setPen(pen(kInk, 1.2));
            p.setBrush(kFace);
            p.drawRect(QRectF(4, 14, 24, 14));
            p.drawLine(QPointF(4, 21), QPointF(28, 21));
            p.drawLine(QPointF(13, 14), QPointF(13, 28));
            p.setBrush(Qt::NoBrush);
            QFont f = p.font();
            f.setPixelSize(12);
            f.setItalic(true);
            f.setBold(true);
            p.setFont(f);
            p.setPen(kBlue);
            p.drawText(QRectF(4, 0, 24, 14), Qt::AlignCenter, "fx");
        };
        d["offset"] = [](QPainter& p) {
            // A rounded rectangle and its offset copy around it.
            p.setPen(pen(kInk, 1.8));
            p.drawRoundedRect(QRectF(10, 12, 12, 9), 2.5, 2.5);
            p.setPen(pen(kBlue, 1.8));
            p.drawRoundedRect(QRectF(4, 6, 24, 21), 6, 6);
        };
        d["spline"] = [](QPainter& p) {
            QPainterPath curve;
            curve.moveTo(4, 24);
            curve.cubicTo(9, 4, 16, 6, 17, 16);
            curve.cubicTo(18, 26, 25, 26, 28, 8);
            p.setPen(pen(kInk, 2.0));
            p.drawPath(curve);
            dot(p, {4, 24});
            dot(p, {17, 16});
            dot(p, {28, 8});
        };
        d["pressPull"] = [](QPainter& p) {
            // A block whose top face is pulled up, the face lit and an arrow both ways.
            block(p, {14, 30}, 20, 10, kFace);
            const QPointF t(14, 20);
            const QPolygonF top{t, t + QPointF(-10, -5), t + QPointF(0, -10), t + QPointF(10, -5)};
            p.setPen(pen(kBlue, 1.3));
            p.setBrush(kLightBlue);
            p.drawPolygon(top);
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 1.8));
            p.drawLine(QPointF(27, 7), QPointF(27, 21));
            arrowHead(p, {27, 3.5}, {27, 9}, 4.2, kBlue);
            arrowHead(p, {27, 24.5}, {27, 19}, 4.2, kBlue);
        };
        d["rib"] = [](QPainter& p) {
            // An L bracket seen side on, the corner filled by a lit triangular rib.
            p.setPen(pen(kInk, 1.3));
            p.setBrush(kFace);
            p.drawPolygon(QPolygonF{{4, 4}, {10, 4}, {10, 22}, {28, 22}, {28, 28}, {4, 28}});
            p.setPen(pen(kBlue, 1.3));
            p.setBrush(kLightBlue);
            p.drawPolygon(QPolygonF{{10, 9}, {10, 22}, {23, 22}});
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kOrange, 1.8));
            p.drawLine(QPointF(10, 9), QPointF(23, 22));
        };
        d["web"] = [](QPainter& p) {
            // A tray seen from above, crossed by thin lit walls.
            p.setPen(pen(kInk, 1.3));
            p.setBrush(kFace);
            p.drawRect(QRectF(4, 6, 24, 20));
            p.setBrush(QColor(140, 150, 162));
            p.drawRect(QRectF(7, 9, 18, 14));
            p.setPen(Qt::NoPen);
            p.setBrush(kLightBlue);
            p.drawRect(QRectF(15, 9, 2.2, 14));
            p.drawRect(QRectF(7, 15, 18, 2.2));
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 1.0));
            p.drawRect(QRectF(15, 9, 2.2, 14));
            p.drawRect(QRectF(7, 15, 18, 2.2));
        };
        d["thicken"] = [](QPainter& p) {
            // A curved sheet (lit) given a thickness beneath it, an arrow across the thickness.
            QPainterPath top;
            top.moveTo(3, 15);
            top.cubicTo(11, 5, 19, 25, 29, 13);
            QPainterPath slab = top;
            slab.lineTo(29, 21);
            slab.cubicTo(19, 33, 11, 13, 3, 23);
            slab.closeSubpath();
            p.setPen(pen(kInk, 1.2));
            p.setBrush(kFace);
            p.drawPath(slab);
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kBlue, 2.0));
            p.drawPath(top);
            p.setPen(pen(kBlue, 1.4));
            p.drawLine(QPointF(16, 16.5), QPointF(16, 24));
            arrowHead(p, {16, 26.5}, {16, 22}, 3.6, kBlue);
        };
        d["move"] = [](QPainter& p) {
            // A four-way move cross over a small block.
            block(p, {16, 25}, 12, 6, kFace);
            p.setPen(pen(kBlue, 1.8));
            p.drawLine(QPointF(16, 6), QPointF(16, 26));
            p.drawLine(QPointF(6, 16), QPointF(26, 16));
            arrowHead(p, {16, 3}, {16, 8}, 4.2, kBlue);
            arrowHead(p, {16, 29}, {16, 24}, 4.2, kBlue);
            arrowHead(p, {3, 16}, {8, 16}, 4.2, kBlue);
            arrowHead(p, {29, 16}, {24, 16}, 4.2, kBlue);
        };
        d["mirrorBody"] = [](QPainter& p) {
            // A body and its reflection across a dashed plane.
            p.setPen(pen(kInk, 1.3));
            p.setBrush(kFace);
            p.drawPolygon(QPolygonF{{4, 26}, {4, 10}, {9, 6}, {13, 6}, {13, 26}});
            p.setPen(pen(kBlue, 1.3));
            p.setBrush(kLightBlue);
            p.drawPolygon(QPolygonF{{28, 26}, {28, 10}, {23, 6}, {19, 6}, {19, 26}});
            p.setBrush(Qt::NoBrush);
            p.setPen(pen(kOrange, 1.4, Qt::DashLine));
            p.drawLine(QPointF(16, 3), QPointF(16, 29));
        };
        d["import"] = [](QPainter& p) {
            p.setPen(pen(kInk, 1.8));
            p.drawPolyline(QPolygonF{{5, 18}, {5, 27}, {27, 27}, {27, 18}});
            p.setPen(pen(kBlue, 2.2));
            p.drawLine(QPointF(16, 4), QPointF(16, 17));
            arrowHead(p, {16, 23}, {16, 15}, 7, kBlue);
        };
        d["finish"] = [](QPainter& p) {
            p.setPen(Qt::NoPen);
            p.setBrush(kGreen);
            p.drawEllipse(QPointF(16, 16), 13, 13);
            p.setPen(pen(Qt::white, 3.2));
            p.drawPolyline(QPolygonF{{9.5, 16.5}, {14, 21}, {22.5, 11.5}});
        };
        d["fit"] = [](QPainter& p) {
            p.setPen(pen(kInk, 2.0));
            for (const auto& [x, y, sx, sy] : {std::tuple{5, 5, 1, 1}, std::tuple{27, 5, -1, 1},
                                               std::tuple{5, 27, 1, -1}, std::tuple{27, 27, -1, -1}}) {
                p.drawLine(QPointF(x, y), QPointF(x + 6 * sx, y));
                p.drawLine(QPointF(x, y), QPointF(x, y + 6 * sy));
            }
            block(p, {16, 23}, 12, 6, kLightBlue);
        };
        d["home"] = [](QPainter& p) {
            p.setPen(pen(kInk, 2.0));
            p.setBrush(kFace);
            p.drawPolygon(QPolygonF{{5, 15}, {16, 5}, {27, 15}, {24, 15}, {24, 27}, {8, 27}, {8, 15}});
            p.setBrush(kLightBlue);
            p.drawRect(QRectF(13.5, 19, 5, 8));
            p.setBrush(Qt::NoBrush);
        };

        // --- browser ---
        d["folder"] = [](QPainter& p) {
            p.setPen(pen(QColor(150, 120, 50), 1.2));
            p.setBrush(QColor(240, 200, 100));
            p.drawPolygon(QPolygonF{{3, 8}, {12, 8}, {15, 11}, {29, 11}, {29, 26}, {3, 26}});
            p.setBrush(Qt::NoBrush);
        };
        d["origin"] = [](QPainter& p) {
            p.setPen(pen(kRed, 2.0));
            p.drawLine(QPointF(10, 22), QPointF(27, 22));
            p.setPen(pen(kGreen, 2.0));
            p.drawLine(QPointF(10, 22), QPointF(10, 5));
            p.setPen(pen(kBlue, 2.0));
            p.drawLine(QPointF(10, 22), QPointF(4, 28));
            dot(p, {10, 22}, 2.6, kInk);
        };
        d["body"] = [](QPainter& p) { block(p, {16, 29}, 22, 12, kFace); };
        return d;
    }();
    return table;
}

} // namespace

QIcon icon(const QString& name) {
    static QHash<QString, QIcon> cache;
    if (const auto it = cache.constFind(name); it != cache.constEnd()) {
        return *it;
    }
    const auto& table = drawings();
    const auto it = table.constFind(name);
    if (it == table.constEnd()) {
        return {};
    }
    QIcon result;
    for (const int px : {16, 24, 32, 48, 64}) {
        QPixmap pixmap(px, px);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::TextAntialiasing);
        p.scale(px / 32.0, px / 32.0);
        (*it)(p);
        p.end();
        result.addPixmap(pixmap);
    }
    cache.insert(name, result);
    return result;
}

void applyTheme(QApplication& app) {
    QApplication::setStyle(QStyleFactory::create("Fusion"));

    QPalette pal;
    pal.setColor(QPalette::Window, QColor(240, 240, 240));
    pal.setColor(QPalette::WindowText, QColor(51, 51, 51));
    pal.setColor(QPalette::Base, Qt::white);
    pal.setColor(QPalette::AlternateBase, QColor(246, 246, 246));
    pal.setColor(QPalette::Text, QColor(51, 51, 51));
    pal.setColor(QPalette::Button, QColor(246, 246, 246));
    pal.setColor(QPalette::ButtonText, QColor(51, 51, 51));
    pal.setColor(QPalette::Highlight, kBlue);
    pal.setColor(QPalette::HighlightedText, Qt::white);
    pal.setColor(QPalette::ToolTipBase, QColor(255, 255, 255));
    pal.setColor(QPalette::ToolTipText, QColor(51, 51, 51));
    pal.setColor(QPalette::PlaceholderText, QColor(150, 150, 150));
    pal.setColor(QPalette::Disabled, QPalette::WindowText, QColor(160, 160, 160));
    pal.setColor(QPalette::Disabled, QPalette::Text, QColor(160, 160, 160));
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(160, 160, 160));
    QApplication::setPalette(pal);

    QFont font = QApplication::font();
    font.setPixelSize(12);
    QApplication::setFont(font);

    app.setStyleSheet(R"(
QMainWindow::separator { background: #d6d6d6; width: 1px; height: 1px; }
QMenuBar { background: #f7f7f7; border-bottom: 1px solid #dcdcdc; padding: 1px 4px; }
QMenuBar::item { padding: 3px 9px; background: transparent; }
QMenuBar::item:selected { background: #e3eef7; }
QMenu { background: #ffffff; border: 1px solid #c8c8c8; padding: 3px 0; }
QMenu::item { padding: 4px 26px 4px 26px; }
QMenu::item:selected { background: #0696d7; color: white; }
QMenu::item:disabled { color: #a0a0a0; }
QMenu::separator { height: 1px; background: #e2e2e2; margin: 3px 8px; }
QMenu::icon { padding-left: 6px; }

QToolBar[ribbon="true"] { background: #fbfbfb; border: none; border-bottom: 1px solid #d4d4d4; padding: 0; spacing: 0; }
QWidget#ribbonTabs { background: #eeeeee; border-bottom: 1px solid #dadada; }
QLabel[ribbonTab="true"] { color: #6b6b6b; font-size: 11px; font-weight: 600; padding: 4px 12px 3px 12px; }
QLabel[ribbonTab="active"] { color: #0696d7; font-size: 11px; font-weight: 600; padding: 4px 12px 1px 12px;
                             background: #fbfbfb; border-bottom: 2px solid #0696d7; }
QToolButton[ribbonTool="true"] { border: 1px solid transparent; border-radius: 3px; padding: 3px; background: transparent; }
QToolButton[ribbonTool="true"]:hover { background: #e5f1fb; border-color: #b9dcf3; }
QToolButton[ribbonTool="true"]:checked { background: #cfe7f7; border-color: #8cc6ea; }
QToolButton[ribbonTool="true"]:disabled { background: transparent; }
QToolButton[ribbonGroup="true"] { border: none; color: #555555; font-size: 10px; font-weight: 600; padding: 0 4px 2px 4px; background: transparent; }
QToolButton[ribbonGroup="true"]:hover { color: #0696d7; }
QToolButton[ribbonGroup="true"]::menu-indicator { image: none; width: 0; }
QToolButton[ribbonGroup="finish"] { border: none; color: #2f9e44; font-size: 10px; font-weight: 700; padding: 0 4px 2px 4px; background: transparent; }
QFrame[ribbonDivider="true"] { color: #e0e0e0; }
QToolButton#workspace { border: 1px solid #c9c9c9; border-radius: 3px; background: #ffffff; padding: 3px 8px;
                        font-weight: 600; font-size: 11px; color: #333; }
QToolButton#workspace::menu-indicator { subcontrol-position: right center; right: 4px; }

QDockWidget { titlebar-close-icon: none; font-size: 11px; }
QDockWidget::title { background: #f0f0f0; padding: 4px 8px; border-bottom: 1px solid #dddddd; }
QTreeWidget { background: #ffffff; border: none; outline: 0; }
QTreeWidget::item { padding: 2px 0; }
QTreeWidget::item:hover { background: #eef6fc; }
QTreeWidget::item:selected { background: #cfe7f7; color: #222; }
QTreeWidget::indicator { width: 10px; height: 10px; border: 1px solid #9a9a9a; border-radius: 2px; background: #ffffff; }
QTreeWidget::indicator:checked { background: #0696d7; border-color: #0478ad; }
QListWidget#timeline { background: #f3f3f3; border: none; border-top: 1px solid #d4d4d4; outline: 0; }
QListWidget#timeline::item { border: 1px solid transparent; border-radius: 3px; padding: 1px; }
QListWidget#timeline::item:hover { background: #e5f1fb; border-color: #b9dcf3; }
QListWidget#timeline::item:selected { background: #cfe7f7; border-color: #8cc6ea; }
QWidget#timelineBar { background: #f3f3f3; border-top: 1px solid #d4d4d4; }
QToolButton[timelineControl="true"] { border: none; padding: 2px; border-radius: 2px; color: #555; font-size: 11px; }
QToolButton[timelineControl="true"]:hover { background: #e2e2e2; }

QStatusBar { background: #f7f7f7; border-top: 1px solid #dcdcdc; color: #555; font-size: 11px; }
QStatusBar::item { border: none; }
QToolTip { background: #ffffff; color: #333333; border: 1px solid #c0c0c0; padding: 4px; }
QDialog { background: #f5f5f5; }
QDialog#featurePanel { background: #fafafa; }
QFrame#navSeparator { color: #d3d7dc; margin: 5px 3px; }
QLabel#featurePanelTitle { background: #eceef1; border-bottom: 1px solid #d5d9de; padding: 7px 12px; font-size: 11px; font-weight: 700; color: #3a3f45; }
QLabel#featurePanelSelection { color: #0696d7; }
QLabel#featurePanelMessage { color: #c03030; }
)");
}

} // namespace fission::ui
