#include "fission/ui/SketchEditor.h"

#include "fission/ui/FeaturePanel.h"

#include "fission/features/SketchFeature.h"
#include "fission/sketch/Edit.h"
#include "fission/sketch/Shapes.h"
#include "fission/viewer/OcctViewport.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QLabel>
#include <QSpinBox>
#include <QKeyEvent>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <tuple>
#include <map>
#include <numbers>

namespace fission::ui {

using sketch::Constraint;
using sketch::ConstraintType;
using sketch::GeomType;
using sketch::Ref;
using sketch::Role;
using sketch::Vec2;

namespace {

const QColor kUnderConstrained(25, 90, 200);
const QColor kFullyConstrained(20, 20, 20);
const QColor kConstruction(205, 120, 40);
const QColor kExternal(150, 60, 150);
const QColor kSelected(255, 115, 0);
const QColor kHover(255, 175, 60);
const QColor kProfile(255, 205, 130);
const QColor kPreview(60, 140, 230);

constexpr double kPointPickPx = 8.0;
constexpr double kEdgePickPx = 6.0;
constexpr double kLabelPickPx = 14.0;

double dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
double cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }

Vec2 normalised(Vec2 v) {
    const double l = sketch::length(v);
    return l > 0.0 ? v * (1.0 / l) : Vec2{1.0, 0.0};
}

Vec2 leftNormal(Vec2 d) {
    const Vec2 n = normalised(d);
    return {-n.y, n.x};
}

// An arc as the editor builds it: centre and its counter-clockwise ends.
struct ArcPlan {
    Vec2 c;
    Vec2 a;
    Vec2 b;
    bool startAtA = true; // whether the first click is the arc's start (else its end)
};

// The arc from `p` leaving along `t` and passing through `q`, if it bends at all.
std::optional<ArcPlan> tangentArc(Vec2 p, Vec2 t, Vec2 q) {
    const Vec2 n = leftNormal(t);
    const Vec2 d = q - p;
    const double denom = 2.0 * dot(d, n);
    if (std::abs(denom) < 1e-9 * std::max(1.0, sketch::length(d))) {
        return std::nullopt;
    }
    const double r = dot(d, d) / denom; // signed: positive turns left
    const Vec2 c = p + n * r;
    if (r > 0.0) {
        return ArcPlan{c, p, q, true}; // turning left: counter-clockwise from p
    }
    return ArcPlan{c, q, p, false};
}

// The arc round `c` from `start` towards where `towards` lies (the shorter way round).
ArcPlan centreArc(Vec2 c, Vec2 start, Vec2 towards) {
    const Vec2 end = c + normalised(towards - c) * sketch::length(start - c);
    if (cross(start - c, towards - c) >= 0.0) {
        return {c, start, end, true};
    }
    return {c, end, start, false};
}

kernel::PlanarCurve arcCurve(const ArcPlan& a) {
    kernel::PlanarCurve k;
    k.kind = kernel::PlanarCurve::Kind::Arc;
    k.cx = a.c.x;
    k.cy = a.c.y;
    k.r = sketch::length(a.a - a.c);
    k.x0 = a.a.x;
    k.y0 = a.a.y;
    k.x1 = a.b.x;
    k.y1 = a.b.y;
    return k;
}

// Whether angle `t` lies on the counter-clockwise sweep from `a0` to `a1`.
bool onSweep(double t, double a0, double a1) {
    constexpr double twoPi = 2.0 * std::numbers::pi;
    auto norm = [](double x) {
        x = std::fmod(x, twoPi);
        return x < 0.0 ? x + twoPi : x;
    };
    return norm(t - a0) <= norm(a1 - a0) + 1e-12;
}

// Nearest point on a geometry's curve.
Vec2 nearestOnEdge(const sketch::Geometry& g, Vec2 p) {
    switch (g.type) {
    case GeomType::Line: {
        const Vec2 d = g.b - g.a;
        const double l2 = dot(d, d);
        const double t = l2 > 0.0 ? std::clamp(dot(p - g.a, d) / l2, 0.0, 1.0) : 0.0;
        return g.a + d * t;
    }
    case GeomType::Circle:
    case GeomType::Arc: {
        const double r = g.radius();
        const Vec2 dir = normalised(p - g.c);
        const Vec2 onCircle = g.c + dir * r;
        if (g.type == GeomType::Circle) {
            return onCircle;
        }
        const double t = std::atan2(p.y - g.c.y, p.x - g.c.x);
        const double a0 = std::atan2(g.a.y - g.c.y, g.a.x - g.c.x);
        const double a1 = std::atan2(g.b.y - g.c.y, g.b.x - g.c.x);
        if (onSweep(t, a0, a1)) {
            return onCircle;
        }
        return sketch::length(p - g.a) < sketch::length(p - g.b) ? g.a : g.b;
    }
    case GeomType::Spline:
    case GeomType::Ellipse:
    case GeomType::EllipticalArc: {
        const auto pts = g.type == GeomType::Spline ? sketch::sampleSpline(g.splinePoints(), g.closed)
                                                    : sketch::samplePath(g, 360);
        Vec2 best = g.a;
        double bestDist = 1e300;
        for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
            const Vec2 d = pts[i + 1] - pts[i];
            const double l2 = dot(d, d);
            const double t = l2 > 0.0 ? std::clamp(dot(p - pts[i], d) / l2, 0.0, 1.0) : 0.0;
            const Vec2 q = pts[i] + d * t;
            const double dist = sketch::length(q - p);
            if (dist < bestDist) {
                bestDist = dist;
                best = q;
            }
        }
        return best;
    }
    case GeomType::Point:
        return g.a;
    }
    return g.a;
}

// The minor radius an ellipse gets when a click at `p` sets it: p's distance from the
// major axis.
double ellipseMinor(Vec2 centre, Vec2 majorEnd, Vec2 p) {
    const Vec2 d = majorEnd - centre;
    const double l = sketch::length(d);
    if (l <= 0.0) {
        return 0.0;
    }
    return std::abs(d.x * (p.y - centre.y) - d.y * (p.x - centre.x)) / l;
}

// Circle through three points, if they are not collinear.
std::optional<Vec2> circumcentre(Vec2 a, Vec2 b, Vec2 c) {
    const double d = 2.0 * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
    if (std::abs(d) < 1e-12) {
        return std::nullopt;
    }
    const double a2 = dot(a, a);
    const double b2 = dot(b, b);
    const double c2 = dot(c, c);
    return Vec2{(a2 * (b.y - c.y) + b2 * (c.y - a.y) + c2 * (a.y - b.y)) / d,
                (a2 * (c.x - b.x) + b2 * (a.x - c.x) + c2 * (b.x - a.x)) / d};
}

// The circle through two points (ends of a diameter) or three: centre and radius.
std::optional<std::pair<Vec2, double>> circleThrough(const std::vector<Vec2>& pts) {
    if (pts.size() == 2) {
        const Vec2 c = (pts[0] + pts[1]) * 0.5;
        return std::pair{c, sketch::length(pts[1] - c)};
    }
    if (pts.size() == 3) {
        if (const auto c = circumcentre(pts[0], pts[1], pts[2])) {
            return std::pair{*c, sketch::length(pts[0] - *c)};
        }
    }
    return std::nullopt;
}

QString formatLength(double v) {
    QString s = QString::number(v, 'f', 3);
    while (s.contains('.') && (s.endsWith('0') || s.endsWith('.'))) {
        s.chop(1);
    }
    return s;
}

QString constraintGlyph(ConstraintType t) {
    switch (t) {
    case ConstraintType::Horizontal:
        return "H";
    case ConstraintType::Vertical:
        return "V";
    case ConstraintType::Parallel:
        return "//";
    case ConstraintType::Perpendicular:
        return "Perp";
    case ConstraintType::Tangent:
        return "Tan";
    case ConstraintType::Equal:
        return "=";
    case ConstraintType::Midpoint:
        return "Mid";
    case ConstraintType::Concentric:
        return "Conc";
    case ConstraintType::Collinear:
        return "Col";
    case ConstraintType::Symmetric:
        return "Sym";
    case ConstraintType::Fix:
        return "Fix";
    default:
        return {};
    }
}

QString toolHint(SketchEditor::Tool tool, std::size_t clicks) {
    using T = SketchEditor::Tool;
    switch (tool) {
    case T::Select:
        return QObject::tr("Select geometry to constrain or delete; drag to move. Double-click a dimension to edit it.");
    case T::Line:
        return clicks == 0 ? QObject::tr("Line: click the start point")
                           : QObject::tr("Line: click the next point, or type length (Tab: angle) and Enter; Esc to stop");
    case T::Rectangle:
        return clicks == 0 ? QObject::tr("Rectangle: click the first corner")
                           : QObject::tr("Rectangle: click the opposite corner, or type width, Tab, height, Enter");
    case T::Circle:
        return clicks == 0 ? QObject::tr("Circle: click the centre")
                           : QObject::tr("Circle: click to set the size, or type the diameter and Enter");
    case T::Arc:
        return clicks == 0   ? QObject::tr("Arc: click the start point")
               : clicks == 1 ? QObject::tr("Arc: click the end point")
                             : QObject::tr("Arc: click a point the arc passes through");
    case T::Point:
        return QObject::tr("Point: click to place");
    case T::Dimension:
        return QObject::tr("Dimension: click a line, circle or arc and then empty space, or two items");
    case T::Trim:
        return QObject::tr("Trim: click the piece of a curve to remove");
    case T::Extend:
        return QObject::tr("Extend: click near the end of a line or arc to extend it to the next curve");
    case T::Project:
        return QObject::tr("Project: click model edges or faces, or curves of other sketches");
    case T::CenterRectangle:
        return clicks == 0 ? QObject::tr("Center Rectangle: click the centre")
                           : QObject::tr("Center Rectangle: click a corner, or type width, Tab, height, Enter");
    case T::Polygon:
        return clicks == 0 ? QObject::tr("Polygon: click the centre")
                           : QObject::tr("Polygon: click a corner, or type the diameter (Tab: number of sides) and Enter");
    case T::Ellipse:
        return clicks == 0   ? QObject::tr("Ellipse: click the centre")
               : clicks == 1 ? QObject::tr("Ellipse: click the end of the major axis")
                             : QObject::tr("Ellipse: click to set the minor radius");
    case T::TwoPointCircle:
        return clicks == 0 ? QObject::tr("2-Point Circle: click one end of a diameter")
                           : QObject::tr("2-Point Circle: click the other end");
    case T::ThreePointCircle:
        return clicks == 0   ? QObject::tr("3-Point Circle: click a point on the circle")
               : clicks == 1 ? QObject::tr("3-Point Circle: click a second point")
                             : QObject::tr("3-Point Circle: click a third point");
    case T::CenterArc:
        return clicks == 0   ? QObject::tr("Center Point Arc: click the centre")
               : clicks == 1 ? QObject::tr("Center Point Arc: click the start point")
                             : QObject::tr("Center Point Arc: click the end point");
    case T::TangentArc:
        return clicks == 0 ? QObject::tr("Tangent Arc: click the end of a line or arc")
                           : QObject::tr("Tangent Arc: click where the arc ends");
    case T::ThreePointRectangle:
        return clicks == 0   ? QObject::tr("3-Point Rectangle: click the first corner")
               : clicks == 1 ? QObject::tr("3-Point Rectangle: click the second corner (sets the direction)")
                             : QObject::tr("3-Point Rectangle: click to set the width");
    case T::RectangularPattern:
    case T::CircularPattern:
        return {}; // patternHint
    case T::Offset:
        return clicks == 0 ? QObject::tr("Offset: click a curve (its connected chain is offset)")
                           : QObject::tr("Offset: click to place, or type the distance and Enter");
    case T::Spline:
        return clicks == 0 ? QObject::tr("Spline: click the points it passes through")
               : clicks < 2 ? QObject::tr("Spline: click the next point")
                            : QObject::tr("Spline: click more points; Enter or double-click finishes, the first point closes it");
    case T::Slot:
        return clicks == 0   ? QObject::tr("Slot: click the first centre")
               : clicks == 1 ? QObject::tr("Slot: click the second centre, or type the length and Enter")
                             : QObject::tr("Slot: click to set the width, or type it and Enter");
    case T::Fillet:
        return QObject::tr("Fillet: click a corner where two lines meet");
    case T::Mirror:
        return {};
    }
    return {};
}

} // namespace

SketchEditor::SketchEditor(viewer::OcctViewport* viewport, QWidget* dialogParent, kernel::Plane plane,
                           sketch::Sketch sketch)
    : QObject(viewport), m_viewport(viewport), m_dialogParent(dialogParent), m_plane(plane),
      m_sketch(std::move(sketch)) {
    connect(m_viewport, &viewer::OcctViewport::planePressed, this, &SketchEditor::onPressed);
    connect(m_viewport, &viewer::OcctViewport::planeMoved, this, &SketchEditor::onMoved);
    connect(m_viewport, &viewer::OcctViewport::planeReleased, this, &SketchEditor::onReleased);
    connect(m_viewport, &viewer::OcctViewport::planeDoubleClicked, this, &SketchEditor::onDoubleClicked);
    m_viewport->beginPlaneInput(m_plane);
    m_viewport->installEventFilter(this);
    sketch::solve(m_sketch);
    sketchChanged();
}

SketchEditor::~SketchEditor() {
    closePatternPanel();
    m_viewport->removeEventFilter(this);
    m_viewport->endPlaneInput();
    m_viewport->clearLayer("sketch");
    m_viewport->clearLayer("sketch-profiles");
    m_viewport->clearLayer("sketch-preview");
}

double SketchEditor::pixel() const { return m_viewport->planePixelSize(); }

void SketchEditor::setTool(Tool tool) {
    closePatternPanel();
    m_patternObjects.clear();
    m_mirrorObjects.clear();
    m_mirrorPickLine = false;
    if (tool == Tool::RectangularPattern || tool == Tool::CircularPattern) {
        // Curves (and points) selected beforehand are what gets patterned.
        for (const Item& item : m_selection) {
            if (item.kind == Item::Kind::Edge ||
                (item.kind == Item::Kind::Point && m_sketch.geometry(item.ref.geom).type == GeomType::Point)) {
                if (std::find(m_patternObjects.begin(), m_patternObjects.end(), item.ref.geom) ==
                    m_patternObjects.end()) {
                    m_patternObjects.push_back(item.ref.geom);
                }
            }
        }
        m_patternCentre = {0, Role::Start};
    }
    if (tool == Tool::Mirror) {
        // Curves selected beforehand are what gets mirrored; next comes the line.
        for (const Item& item : m_selection) {
            if (item.kind == Item::Kind::Edge ||
                (item.kind == Item::Kind::Point && m_sketch.geometry(item.ref.geom).type == GeomType::Point)) {
                m_mirrorObjects.push_back(item.ref.geom);
            }
        }
        m_mirrorPickLine = !m_mirrorObjects.empty();
    }
    if (m_filletCorner) {
        m_filletCorner.reset();
        m_fields.clear();
    }
    m_slotLength.reset();
    m_offsetChain.clear();
    m_tool = tool;
    m_clicks.clear();
    clearDimensionState();
    resetFields();
    if (tool != Tool::Select && tool != Tool::Mirror && !patterning()) {
        m_selection.clear();
    }
    if (patterning()) {
        openPatternPanel();
    }
    emit toolChanged(tool);
    refresh();
    refreshPreview();
    updateStatus();
}

void SketchEditor::cancel() {
    if (m_filletCorner || !m_mirrorObjects.empty()) {
        m_filletCorner.reset();
        m_fields.clear();
        m_mirrorObjects.clear();
        m_mirrorPickLine = false;
        m_selection.clear();
        refresh();
        refreshPreview();
        updateStatus();
        return;
    }
    if (!m_clicks.empty() || m_dimensionFirst || editingDimensionValue()) {
        m_clicks.clear();
        clearDimensionState();
        resetFields();
        m_selection.clear();
        refresh();
        refreshPreview();
        updateStatus();
        return;
    }
    if (m_tool != Tool::Select) {
        setTool(Tool::Select);
        return;
    }
    m_selection.clear();
    refresh();
}

void SketchEditor::pushUndo() {
    m_undo.push_back(m_sketch);
    m_redo.clear();
    if (m_undo.size() > 200) {
        m_undo.erase(m_undo.begin());
    }
}

void SketchEditor::undo() {
    if (m_undo.empty()) {
        return;
    }
    m_redo.push_back(m_sketch);
    m_sketch = m_undo.back();
    m_undo.pop_back();
    clearDimensionState();
    m_selection.clear();
    m_clicks.clear();
    sketchChanged();
}

void SketchEditor::redo() {
    if (m_redo.empty()) {
        return;
    }
    m_undo.push_back(m_sketch);
    m_sketch = m_redo.back();
    m_redo.pop_back();
    clearDimensionState();
    m_selection.clear();
    sketchChanged();
}

void SketchEditor::sketchChanged() {
    m_analysis = sketch::analyse(m_sketch);
    try {
        m_profiles = kernel::buildProfiles(m_plane, features::SketchFeature::profileCurves(m_sketch));
    } catch (const std::exception&) {
        m_profiles.clear();
    }
    // Drop selections that no longer exist.
    std::erase_if(m_selection, [this](const Item& item) {
        if (item.kind == Item::Kind::Constraint) {
            return item.constraint >= static_cast<int>(m_sketch.constraints().size());
        }
        return item.ref.geom >= m_sketch.geometryCount();
    });
    if (m_dimensionEdit >= static_cast<int>(m_sketch.constraints().size())) {
        clearDimensionState();
    }
    m_hover.reset();
    refresh();
    refreshPreview();
    updateStatus();
}

void SketchEditor::updateStatus() {
    QString text = m_tool == Tool::Dimension || editingDimensionValue() ? dimensionHint()
                   : m_tool == Tool::Mirror                              ? mirrorHint()
                   : patterning()                                        ? patternHint()
                   : m_filletCorner ? tr("Fillet: type the radius and press Enter (or click elsewhere); Esc cancels")
                                    : toolHint(m_tool, m_clicks.size());
    const int dof = m_analysis.degreesOfFreedom;
    text += "    ";
    text += dof == 0 ? tr("Fully constrained") : tr("%n degree(s) of freedom left", nullptr, dof);
    emit statusChanged(text);
}

bool SketchEditor::isSelected(const Item& item) const {
    return std::find(m_selection.begin(), m_selection.end(), item) != m_selection.end();
}

// ---------------------------------------------------------------------------
// Hit testing and snapping

std::optional<SketchEditor::Item> SketchEditor::hitTest(Vec2 p) const {
    const double px = pixel();
    std::optional<Item> best;
    double bestDist = kPointPickPx * px;
    for (int g = 0; g < m_sketch.geometryCount(); ++g) {
        for (Role role : sketch::Sketch::pointRoles(m_sketch.geometry(g).type)) {
            const double d = sketch::length(m_sketch.point({g, role}) - p);
            if (d < bestDist) {
                bestDist = d;
                best = Item{Item::Kind::Point, {g, role}, -1};
            }
        }
    }
    for (int g = 0; g < m_sketch.geometryCount(); ++g) {
        const sketch::Geometry& geo = m_sketch.geometry(g);
        if (geo.type != GeomType::Spline || geo.external) {
            continue;
        }
        for (std::size_t i = 0; i < geo.fit.size(); ++i) {
            const double d = sketch::length(geo.fit[i] - p);
            if (d < bestDist) {
                bestDist = d;
                best = Item{Item::Kind::FitPoint, {g, Role::Edge}, static_cast<int>(i)};
            }
        }
    }
    if (best) {
        return best;
    }
    bestDist = kEdgePickPx * px;
    for (int g = 0; g < m_sketch.geometryCount(); ++g) {
        const sketch::Geometry& geo = m_sketch.geometry(g);
        if (geo.type == GeomType::Point) {
            continue;
        }
        const double d = sketch::length(nearestOnEdge(geo, p) - p);
        if (d < bestDist) {
            bestDist = d;
            best = Item{Item::Kind::Edge, {g, Role::Edge}, -1};
        }
    }
    if (best) {
        return best;
    }
    // Labels sit just beside their geometry, so they come last.
    bestDist = kLabelPickPx * px;
    for (const Label& label : m_labels) {
        const double d = sketch::length(label.pos - p);
        if (d < bestDist) {
            bestDist = d;
            best = Item{Item::Kind::Constraint, {}, label.constraint};
        }
    }
    return best;
}

SketchEditor::Snap SketchEditor::snap(Vec2 p) const {
    Snap s{p, {}, {}};
    const auto hit = hitTest(p);
    if (!hit || hit->kind == Item::Kind::Constraint) {
        return s;
    }
    if (hit->kind == Item::Kind::FitPoint) {
        s.pos = m_sketch.geometry(hit->ref.geom).fit[static_cast<std::size_t>(hit->constraint)];
    } else if (hit->kind == Item::Kind::Point) {
        s.pos = m_sketch.point(hit->ref);
        s.point = hit->ref;
    } else {
        s.pos = nearestOnEdge(m_sketch.geometry(hit->ref.geom), p);
        s.edge = hit->ref;
    }
    return s;
}

std::optional<ConstraintType> SketchEditor::inferAxis(Vec2 from, Vec2& to, const Snap& s) const {
    if (s.point.valid()) {
        return std::nullopt; // the end is pinned to an existing point
    }
    const Vec2 d = to - from;
    const double tolerance = std::tan(3.0 * std::numbers::pi / 180.0);
    if (std::abs(d.x) > 0.0 && std::abs(d.y) <= std::abs(d.x) * tolerance) {
        to.y = from.y;
        return ConstraintType::Horizontal;
    }
    if (std::abs(d.y) > 0.0 && std::abs(d.x) <= std::abs(d.y) * tolerance) {
        to.x = from.x;
        return ConstraintType::Vertical;
    }
    return std::nullopt;
}

void SketchEditor::tryConstrain(const Constraint& c) { sketch::addConstraint(m_sketch, c); }

void SketchEditor::constrainToSnap(Ref newPoint, const Snap& s) {
    Constraint c;
    c.a = newPoint;
    if (s.point.valid()) {
        c.type = ConstraintType::Coincident;
        c.b = s.point;
        tryConstrain(c);
    } else if (s.edge.valid() && s.edge.geom != newPoint.geom) {
        c.type = ConstraintType::PointOnObject;
        c.b = s.edge;
        tryConstrain(c);
    }
}

// ---------------------------------------------------------------------------
// Mouse

void SketchEditor::onPressed(QPointF uv, Qt::MouseButton button, Qt::KeyboardModifiers modifiers) {
    const Vec2 p{uv.x(), uv.y()};
    m_cursor = p;
    if (button == Qt::RightButton) {
        if (!m_clicks.empty() || m_dimensionFirst || valueBoxActive() || !m_mirrorObjects.empty()) {
            cancel(); // ends the line chain, shape or dimension in progress
        } else {
            emit contextMenuRequested();
        }
        return;
    }
    if (editingDimensionValue()) {
        commitDimension(); // clicking away accepts the value, as in Fusion
        return;
    }
    m_leftDown = true;
    switch (m_tool) {
    case Tool::Select:
        selectPress(p, modifiers);
        break;
    case Tool::Dimension:
        dimensionClick(p);
        break;
    case Tool::Trim:
    case Tool::Extend:
        modifyClick(p);
        break;
    case Tool::Project:
        projectClick(p);
        break;
    case Tool::Fillet:
        filletClick(p);
        break;
    case Tool::Mirror:
        mirrorClick(p);
        break;
    case Tool::RectangularPattern:
    case Tool::CircularPattern:
        patternClick(p);
        break;
    default:
        drawClick(p);
        break;
    }
}

std::optional<int> SketchEditor::edgeAt(Vec2 p) const {
    std::optional<int> best;
    double bestDist = kEdgePickPx * pixel();
    for (int g = 0; g < m_sketch.geometryCount(); ++g) {
        const sketch::Geometry& geo = m_sketch.geometry(g);
        if (geo.type == GeomType::Point) {
            continue;
        }
        const double d = sketch::length(nearestOnEdge(geo, p) - p);
        if (d < bestDist) {
            bestDist = d;
            best = g;
        }
    }
    return best;
}

void SketchEditor::modifyClick(Vec2 p) {
    const auto g = edgeAt(p);
    if (!g) {
        return;
    }
    if (m_sketch.geometry(*g).external) {
        emit statusChanged(tr("Projected geometry is fixed; delete it instead"));
        return;
    }
    pushUndo();
    const bool changed = m_tool == Tool::Trim ? sketch::trim(m_sketch, *g, p) : sketch::extend(m_sketch, *g, p);
    if (!changed) {
        m_undo.pop_back();
        emit statusChanged(m_tool == Tool::Extend ? tr("Nothing for that end to reach") : tr("Nothing to trim there"));
        return;
    }
    m_selection.clear();
    sketchChanged();
}

void SketchEditor::projectClick(Vec2 p) {
    // Sketch curves of other sketches win over the model when both are under the cursor.
    kernel::Shape shape;
    for (auto it = m_projectionSources.rbegin(); it != m_projectionSources.rend() && shape.isNull(); ++it) {
        shape = kernel::pickOnPlane(*it, m_plane, p.x, p.y, kEdgePickPx * pixel());
    }
    if (shape.isNull()) {
        emit statusChanged(tr("Click a model edge or face, or a curve of another sketch"));
        return;
    }
    const kernel::Projection projection = kernel::projectOntoPlane(m_plane, shape);
    auto same = [](const sketch::Geometry& a, const sketch::Geometry& b) {
        constexpr double tol = 1e-6;
        if (a.type != b.type) {
            return false;
        }
        const auto close = [](Vec2 x, Vec2 y) { return sketch::length(x - y) < tol; };
        switch (a.type) {
        case GeomType::Line:
            return (close(a.a, b.a) && close(a.b, b.b)) || (close(a.a, b.b) && close(a.b, b.a));
        case GeomType::Circle:
            return close(a.c, b.c) && std::abs(a.r - b.r) < tol;
        case GeomType::Arc:
            return close(a.c, b.c) && close(a.a, b.a) && close(a.b, b.b);
        case GeomType::Spline:
            return close(a.a, b.a) && close(a.b, b.b) && a.fit.size() == b.fit.size();
        case GeomType::Ellipse:
            return close(a.c, b.c) && close(a.a, b.a) && std::abs(a.r - b.r) < tol;
        case GeomType::EllipticalArc:
            return close(a.c, b.c) && close(a.major, b.major) && close(a.a, b.a) && close(a.b, b.b) &&
                   std::abs(a.r - b.r) < tol;
        case GeomType::Point:
            return close(a.a, b.a);
        }
        return false;
    };
    pushUndo();
    int added = 0;
    for (const kernel::PlanarCurve& c : projection.curves) {
        sketch::Geometry g;
        switch (c.kind) {
        case kernel::PlanarCurve::Kind::Line:
            g.type = GeomType::Line;
            g.a = {c.x0, c.y0};
            g.b = {c.x1, c.y1};
            break;
        case kernel::PlanarCurve::Kind::Circle:
            g.type = GeomType::Circle;
            g.c = {c.cx, c.cy};
            g.r = c.r;
            break;
        case kernel::PlanarCurve::Kind::Arc:
            g.type = GeomType::Arc;
            g.c = {c.cx, c.cy};
            g.a = {c.x0, c.y0};
            g.b = {c.x1, c.y1};
            break;
        case kernel::PlanarCurve::Kind::Spline: {
            if (c.points.size() < 2) {
                continue;
            }
            g.type = GeomType::Spline;
            g.closed = c.closed;
            g.a = {c.points.front()[0], c.points.front()[1]};
            g.b = c.closed ? g.a : Vec2{c.points.back()[0], c.points.back()[1]};
            for (std::size_t i = 1; i + (c.closed ? 0 : 1) < c.points.size(); ++i) {
                g.fit.push_back({c.points[i][0], c.points[i][1]});
            }
            break;
        }
        case kernel::PlanarCurve::Kind::Ellipse:
            g.type = GeomType::Ellipse;
            g.c = {c.cx, c.cy};
            g.a = {c.x0, c.y0};
            g.r = c.r;
            break;
        case kernel::PlanarCurve::Kind::EllipticalArc:
            g.type = GeomType::EllipticalArc;
            g.c = {c.cx, c.cy};
            g.major = {c.ax, c.ay};
            g.r = c.r;
            g.a = {c.x0, c.y0};
            g.b = {c.x1, c.y1};
            break;
        }
        g.external = true;
        const bool exists = std::any_of(m_sketch.geometries().begin(), m_sketch.geometries().end(),
                                        [&](const sketch::Geometry& e) { return same(e, g); });
        if (!exists) {
            m_sketch.addGeometry(g);
            ++added;
        }
    }
    if (added == 0) {
        m_undo.pop_back();
        emit statusChanged(projection.skipped > 0 ? tr("That cannot be projected onto this plane (yet)")
                                                  : tr("Already projected"));
        return;
    }
    sketchChanged();
    QString message = tr("Projected %n curve(s)", nullptr, added);
    if (projection.skipped > 0) {
        message += tr("; %n edge(s) seen end-on or not yet supported were skipped", nullptr, projection.skipped);
    }
    emit statusChanged(message);
}

void SketchEditor::onMoved(QPointF uv, Qt::MouseButtons buttons, Qt::KeyboardModifiers /*modifiers*/) {
    const Vec2 p{uv.x(), uv.y()};
    m_cursor = p;
    if (m_tool == Tool::Select && m_dragItem && (buttons & Qt::LeftButton)) {
        if (!m_dragging && sketch::length(p - m_dragStart) > 3.0 * pixel()) {
            m_dragging = true;
            m_dragBase = m_sketch;
        }
        if (m_dragging) {
            dragTo(p);
        }
        return;
    }
    std::optional<Item> hover;
    if (m_tool == Tool::Trim || m_tool == Tool::Extend) {
        if (const auto g = edgeAt(p)) {
            hover = Item{Item::Kind::Edge, {*g, Role::Edge}, -1};
        }
    } else if (m_tool != Tool::Project) {
        hover = hitTest(p);
    }
    if (hover != m_hover) {
        m_hover = hover;
        refresh();
    }
    if (m_tool != Tool::Select) {
        refreshPreview();
    }
}

void SketchEditor::onReleased(QPointF /*uv*/, Qt::MouseButton button, Qt::KeyboardModifiers /*modifiers*/) {
    if (button != Qt::LeftButton) {
        return;
    }
    m_leftDown = false;
    if (m_dragging) {
        m_undo.push_back(m_dragBase);
        m_redo.clear();
        m_dragging = false;
        m_dragItem.reset();
        sketchChanged();
        return;
    }
    m_dragItem.reset();
}

std::optional<Vec2> SketchEditor::tangentAt(Ref end) const {
    if (!end.valid()) {
        return std::nullopt;
    }
    const sketch::Geometry& g = m_sketch.geometry(end.geom);
    if (g.type == GeomType::Line) {
        // Leaving the line at that end, carrying on its direction.
        return end.role == Role::End ? g.b - g.a : g.a - g.b;
    }
    if (g.type == GeomType::Arc) {
        const Vec2 p = end.role == Role::End ? g.b : g.a;
        const Vec2 ccw{-(p.y - g.c.y), p.x - g.c.x};
        return end.role == Role::End ? ccw : ccw * -1.0;
    }
    return std::nullopt;
}

double SketchEditor::offsetDistance(Vec2 cursor) const {
    const int side = sketch::chainSide(m_sketch, m_offsetChain, cursor);
    if (const auto typed = fieldValue(0)) {
        return side * std::abs(*typed);
    }
    double best = 1e300;
    for (int g : m_offsetChain) {
        best = std::min(best, sketch::length(nearestOnEdge(m_sketch.geometry(g), cursor) - cursor));
    }
    return side * best;
}

void SketchEditor::finishSpline(bool closed) {
    if (m_clicks.size() < (closed ? 3U : 2U)) {
        return;
    }
    std::vector<Vec2> points;
    for (const Snap& c : m_clicks) {
        points.push_back(c.pos);
    }
    pushUndo();
    const int g = m_sketch.addSpline(points, closed);
    constrainToSnap({g, Role::Start}, m_clicks.front());
    if (!closed) {
        constrainToSnap({g, Role::End}, m_clicks.back());
    }
    m_clicks.clear();
    sketchChanged();
}

void SketchEditor::onDoubleClicked(QPointF uv) {
    if (m_tool == Tool::Spline) {
        finishSpline(false);
        return;
    }
    const auto hit = hitTest({uv.x(), uv.y()});
    if (hit && hit->kind == Item::Kind::Constraint &&
        sketch::isDimension(m_sketch.constraints()[static_cast<std::size_t>(hit->constraint)].type)) {
        startEditDimension(hit->constraint);
    }
}

void SketchEditor::selectPress(Vec2 p, Qt::KeyboardModifiers modifiers) {
    const auto hit = hitTest(p);
    const bool additive = (modifiers & (Qt::ShiftModifier | Qt::ControlModifier)) != 0;
    if (!hit) {
        if (!additive) {
            m_selection.clear();
            refresh();
        }
        return;
    }
    if (additive) {
        if (isSelected(*hit)) {
            std::erase(m_selection, *hit);
        } else {
            m_selection.push_back(*hit);
        }
    } else if (!isSelected(*hit)) {
        m_selection = {*hit};
    }
    if (hit->kind != Item::Kind::Constraint && !m_sketch.geometry(hit->ref.geom).external) {
        m_dragItem = hit;
        m_dragStart = p;
    }
    refresh();
}

void SketchEditor::dragTo(Vec2 p) {
    sketch::Sketch trial = m_dragBase;
    const Item& item = *m_dragItem;
    std::vector<Constraint> targets;
    auto pull = [&](Ref r, Vec2 to) {
        Constraint c;
        c.type = ConstraintType::Fix;
        c.a = r;
        c.value = to.x;
        c.value2 = to.y;
        targets.push_back(c);
    };
    const sketch::Geometry& g = trial.geometry(item.ref.geom);
    if (item.kind == Item::Kind::FitPoint) {
        // Fit points are not solved for: they go where they are dragged.
        trial.geometry(item.ref.geom).fit[static_cast<std::size_t>(item.constraint)] = p;
        m_sketch = std::move(trial);
        refresh();
        return;
    }
    if (item.kind == Item::Kind::Point) {
        pull(item.ref, p);
    } else if (g.type == GeomType::Line) {
        const Vec2 delta = p - m_dragStart;
        pull({item.ref.geom, Role::Start}, g.a + delta);
        pull({item.ref.geom, Role::End}, g.b + delta);
    } else if (g.type == GeomType::Circle) {
        Constraint c;
        c.type = ConstraintType::Radius;
        c.a = item.ref;
        c.value = sketch::length(p - g.c);
        targets.push_back(c);
    } else if (g.type == GeomType::Arc || g.type == GeomType::EllipticalArc) {
        const Vec2 delta = p - m_dragStart;
        pull({item.ref.geom, Role::Center}, g.c + delta);
        pull({item.ref.geom, Role::Start}, g.a + delta);
        pull({item.ref.geom, Role::End}, g.b + delta);
    } else if (g.type == GeomType::Ellipse) {
        const Vec2 delta = p - m_dragStart;
        pull({item.ref.geom, Role::Center}, g.c + delta);
        pull({item.ref.geom, Role::Start}, g.a + delta);
    } else if (g.type == GeomType::Spline) {
        // The whole curve moves: its ends through the solver, the fit points with them.
        const Vec2 delta = p - m_dragStart;
        pull({item.ref.geom, Role::Start}, g.a + delta);
        if (!g.closed) {
            pull({item.ref.geom, Role::End}, g.b + delta);
        }
        for (Vec2& f : trial.geometry(item.ref.geom).fit) {
            f = f + delta;
        }
    }
    if (sketch::drag(trial, targets)) {
        m_sketch = std::move(trial);
        m_analysis = sketch::analyse(m_sketch);
        refresh();
    }
}

void SketchEditor::drawClick(Vec2 p, bool typed) {
    Snap s = typed ? Snap{p, {}, {}} : snap(p);
    // Typed values, captured before the fields reset.
    const auto value0 = fieldValue(0);
    const auto value1 = fieldValue(1);
    const bool overridden = anyTyped();
    switch (m_tool) {
    case Tool::Point: {
        pushUndo();
        const int g = m_sketch.addPoint(s.pos);
        constrainToSnap({g, Role::Start}, s);
        sketchChanged();
        return;
    }
    case Tool::Line: {
        if (m_clicks.empty()) {
            m_clicks.push_back(s);
            resetFields();
            refreshPreview();
            updateStatus();
            return;
        }
        const Snap start = m_clicks.back();
        const auto axis = value1 ? std::nullopt : inferAxis(start.pos, s.pos, s);
        if (overridden) {
            s = Snap{applyTyped(s.pos), {}, {}};
        }
        if (sketch::length(s.pos - start.pos) < 2.0 * pixel() && !value0) {
            return;
        }
        pushUndo();
        const int line = m_sketch.addLine(start.pos, s.pos);
        constrainToSnap({line, Role::Start}, start);
        constrainToSnap({line, Role::End}, s);
        if (axis) {
            Constraint c;
            c.type = *axis;
            c.a = {line, Role::Edge};
            tryConstrain(c);
        }
        if (value0) {
            addTypedDimension(ConstraintType::Distance, {line, Role::Edge}, *value0);
        }
        // Chain: the next line starts where this one ended.
        m_clicks = {Snap{m_sketch.point({line, Role::End}), {line, Role::End}, {}}};
        // Closing a loop on an existing point ends the chain, as in Fusion.
        if (s.point.valid()) {
            m_clicks.clear();
        }
        resetFields();
        sketchChanged();
        return;
    }
    case Tool::Rectangle: {
        if (m_clicks.empty()) {
            m_clicks.push_back(s);
            resetFields();
            refreshPreview();
            updateStatus();
            return;
        }
        const Snap first = m_clicks.front();
        if (overridden) {
            s = Snap{applyTyped(s.pos), {}, {}};
        }
        const Vec2 p0 = first.pos;
        const Vec2 p2 = s.pos;
        if (std::abs(p2.x - p0.x) < 2.0 * pixel() || std::abs(p2.y - p0.y) < 2.0 * pixel()) {
            return;
        }
        pushUndo();
        const Vec2 p1{p2.x, p0.y};
        const Vec2 p3{p0.x, p2.y};
        const int l[4] = {m_sketch.addLine(p0, p1), m_sketch.addLine(p1, p2), m_sketch.addLine(p2, p3),
                          m_sketch.addLine(p3, p0)};
        for (int i = 0; i < 4; ++i) {
            Constraint c;
            c.type = ConstraintType::Coincident;
            c.a = {l[i], Role::End};
            c.b = {l[(i + 1) % 4], Role::Start};
            tryConstrain(c);
        }
        for (int i = 0; i < 4; ++i) {
            Constraint c;
            c.type = i % 2 == 0 ? ConstraintType::Horizontal : ConstraintType::Vertical;
            c.a = {l[i], Role::Edge};
            tryConstrain(c);
        }
        constrainToSnap({l[0], Role::Start}, first);
        constrainToSnap({l[1], Role::End}, s);
        if (value0) {
            addTypedDimension(ConstraintType::Distance, {l[0], Role::Edge}, *value0);
        }
        if (value1) {
            addTypedDimension(ConstraintType::Distance, {l[1], Role::Edge}, *value1);
        }
        m_clicks.clear();
        resetFields();
        sketchChanged();
        return;
    }
    case Tool::Circle: {
        if (m_clicks.empty()) {
            m_clicks.push_back(s);
            resetFields();
            refreshPreview();
            updateStatus();
            return;
        }
        const Snap centre = m_clicks.front();
        if (overridden) {
            s = Snap{applyTyped(s.pos), {}, {}};
        }
        const double r = sketch::length(s.pos - centre.pos);
        if (r < 2.0 * pixel()) {
            return;
        }
        pushUndo();
        const int c = m_sketch.addCircle(centre.pos, r);
        constrainToSnap({c, Role::Center}, centre);
        if (s.point.valid()) {
            Constraint on;
            on.type = ConstraintType::PointOnObject;
            on.a = s.point;
            on.b = {c, Role::Edge};
            tryConstrain(on);
        }
        if (value0) {
            addTypedDimension(ConstraintType::Diameter, {c, Role::Edge}, *value0);
        }
        m_clicks.clear();
        resetFields();
        sketchChanged();
        return;
    }
    case Tool::Arc: {
        if (m_clicks.size() < 2) {
            if (!m_clicks.empty() && sketch::length(s.pos - m_clicks.front().pos) < 2.0 * pixel()) {
                return;
            }
            m_clicks.push_back(s);
            refreshPreview();
            updateStatus();
            return;
        }
        const Snap a = m_clicks[0];
        const Snap b = m_clicks[1];
        const auto centre = circumcentre(a.pos, b.pos, s.pos);
        if (!centre) {
            return;
        }
        pushUndo();
        const double ta = std::atan2(a.pos.y - centre->y, a.pos.x - centre->x);
        const double tb = std::atan2(b.pos.y - centre->y, b.pos.x - centre->x);
        const double tm = std::atan2(s.pos.y - centre->y, s.pos.x - centre->x);
        // Arcs run counter-clockwise; swap ends if the through-point is on the other side.
        const bool forward = onSweep(tm, ta, tb);
        const Snap& from = forward ? a : b;
        const Snap& to = forward ? b : a;
        const int arc = m_sketch.addArc(*centre, from.pos, to.pos);
        constrainToSnap({arc, Role::Start}, from);
        constrainToSnap({arc, Role::End}, to);
        m_clicks.clear();
        sketchChanged();
        return;
    }
    case Tool::CenterRectangle: {
        if (m_clicks.empty()) {
            m_clicks.push_back(s);
            resetFields();
            refreshPreview();
            updateStatus();
            return;
        }
        const Snap centre = m_clicks.front();
        if (overridden) {
            s = Snap{applyTyped(s.pos), {}, {}};
        }
        if (std::abs(s.pos.x - centre.pos.x) < 2.0 * pixel() || std::abs(s.pos.y - centre.pos.y) < 2.0 * pixel()) {
            return;
        }
        pushUndo();
        const sketch::RectangleShape r = sketch::addCenterRectangle(m_sketch, centre.pos, s.pos);
        constrainToSnap({r.centre, Role::Start}, centre);
        constrainToSnap({r.lines[1], Role::End}, s);
        if (value0) {
            addTypedDimension(ConstraintType::Distance, {r.lines[0], Role::Edge}, *value0);
        }
        if (value1) {
            addTypedDimension(ConstraintType::Distance, {r.lines[1], Role::Edge}, *value1);
        }
        m_clicks.clear();
        resetFields();
        sketchChanged();
        return;
    }
    case Tool::Polygon: {
        if (m_clicks.empty()) {
            m_clicks.push_back(s);
            resetFields();
            refreshPreview();
            updateStatus();
            return;
        }
        const Snap centre = m_clicks.front();
        if (value1) {
            m_polygonSides = std::clamp(static_cast<int>(std::lround(*value1)), 3, 64);
        }
        if (overridden) {
            s = Snap{applyTyped(s.pos), {}, {}};
        }
        if (sketch::length(s.pos - centre.pos) < 2.0 * pixel()) {
            return;
        }
        pushUndo();
        const sketch::PolygonShape poly = sketch::addPolygon(m_sketch, centre.pos, s.pos, m_polygonSides);
        constrainToSnap({poly.circle, Role::Center}, centre);
        constrainToSnap({poly.lines.front(), Role::Start}, s);
        if (value0) {
            addTypedDimension(ConstraintType::Diameter, {poly.circle, Role::Edge}, *value0);
        }
        m_clicks.clear();
        resetFields();
        sketchChanged();
        return;
    }
    case Tool::Ellipse: {
        if (m_clicks.size() < 2) {
            if (!m_clicks.empty() && sketch::length(s.pos - m_clicks.front().pos) < 2.0 * pixel()) {
                return;
            }
            m_clicks.push_back(s);
            refreshPreview();
            updateStatus();
            return;
        }
        const Snap centre = m_clicks[0];
        const Snap majorEnd = m_clicks[1];
        const double minor = ellipseMinor(centre.pos, majorEnd.pos, s.pos);
        if (minor < 2.0 * pixel()) {
            return;
        }
        pushUndo();
        const int e = m_sketch.addEllipse(centre.pos, majorEnd.pos, minor);
        constrainToSnap({e, Role::Center}, centre);
        constrainToSnap({e, Role::Start}, majorEnd);
        m_clicks.clear();
        sketchChanged();
        return;
    }
    case Tool::TwoPointCircle:
    case Tool::ThreePointCircle: {
        const std::size_t needed = m_tool == Tool::TwoPointCircle ? 1 : 2;
        if (m_clicks.size() < needed) {
            for (const Snap& c : m_clicks) {
                if (sketch::length(s.pos - c.pos) < 2.0 * pixel()) {
                    return;
                }
            }
            m_clicks.push_back(s);
            refreshPreview();
            updateStatus();
            return;
        }
        std::vector<Snap> on = m_clicks;
        on.push_back(s);
        std::vector<Vec2> pts;
        for (const Snap& q : on) {
            pts.push_back(q.pos);
        }
        const auto circle = circleThrough(pts);
        if (!circle || circle->second < 2.0 * pixel()) {
            return;
        }
        pushUndo();
        const int c = m_sketch.addCircle(circle->first, circle->second);
        for (const Snap& q : on) {
            if (q.point.valid()) {
                Constraint k;
                k.type = ConstraintType::PointOnObject;
                k.a = q.point;
                k.b = {c, Role::Edge};
                tryConstrain(k);
            }
        }
        m_clicks.clear();
        sketchChanged();
        return;
    }
    case Tool::CenterArc: {
        if (m_clicks.size() < 2) {
            if (!m_clicks.empty() && sketch::length(s.pos - m_clicks.front().pos) < 2.0 * pixel()) {
                return;
            }
            m_clicks.push_back(s);
            refreshPreview();
            updateStatus();
            return;
        }
        const Snap centre = m_clicks[0];
        const Snap start = m_clicks[1];
        if (sketch::length(s.pos - centre.pos) < 2.0 * pixel()) {
            return;
        }
        const ArcPlan plan = centreArc(centre.pos, start.pos, s.pos);
        pushUndo();
        const int arc = m_sketch.addArc(plan.c, plan.a, plan.b);
        constrainToSnap({arc, Role::Center}, centre);
        constrainToSnap({arc, plan.startAtA ? Role::Start : Role::End}, start);
        constrainToSnap({arc, plan.startAtA ? Role::End : Role::Start}, s);
        m_clicks.clear();
        sketchChanged();
        return;
    }
    case Tool::TangentArc: {
        if (m_clicks.empty()) {
            // It starts at the end of a line or arc, carrying on its direction.
            const bool curveEnd = s.point.valid() && (s.point.role == Role::Start || s.point.role == Role::End) &&
                                  (m_sketch.geometry(s.point.geom).type == GeomType::Line ||
                                   m_sketch.geometry(s.point.geom).type == GeomType::Arc);
            if (!curveEnd) {
                emit statusChanged(tr("Tangent Arc: click the end of a line or arc"));
                return;
            }
            m_clicks.push_back(s);
            refreshPreview();
            updateStatus();
            return;
        }
        const Snap from = m_clicks.front();
        const auto direction = tangentAt(from.point);
        const auto plan = direction ? tangentArc(from.pos, *direction, s.pos) : std::nullopt;
        if (!plan) {
            return; // straight ahead: that would be a line
        }
        pushUndo();
        const int arc = m_sketch.addArc(plan->c, plan->a, plan->b);
        const Ref startRef{arc, plan->startAtA ? Role::Start : Role::End};
        constrainToSnap(startRef, from);
        constrainToSnap({arc, plan->startAtA ? Role::End : Role::Start}, s);
        Constraint tangent;
        tangent.type = ConstraintType::Tangent;
        if (m_sketch.geometry(from.point.geom).type == GeomType::Line) {
            tangent.a = {from.point.geom, Role::Edge}; // the end-point form
            tangent.b = startRef;
        } else {
            tangent.a = {from.point.geom, Role::Edge};
            tangent.b = {arc, Role::Edge};
        }
        tryConstrain(tangent);
        // Carry on: the next tangent arc starts where this one ended.
        m_clicks = {Snap{m_sketch.point({arc, plan->startAtA ? Role::End : Role::Start}),
                         {arc, plan->startAtA ? Role::End : Role::Start}, {}}};
        sketchChanged();
        return;
    }
    case Tool::ThreePointRectangle: {
        if (m_clicks.size() < 2) {
            if (!m_clicks.empty() && sketch::length(s.pos - m_clicks.front().pos) < 2.0 * pixel()) {
                return;
            }
            m_clicks.push_back(s);
            refreshPreview();
            updateStatus();
            return;
        }
        const Vec2 p0 = m_clicks[0].pos;
        const Vec2 p1 = m_clicks[1].pos;
        const double w = dot(s.pos - p0, leftNormal(p1 - p0));
        if (std::abs(w) < 2.0 * pixel()) {
            return;
        }
        const Vec2 n = leftNormal(p1 - p0) * w;
        pushUndo();
        const int l[4] = {m_sketch.addLine(p0, p1), m_sketch.addLine(p1, p1 + n), m_sketch.addLine(p1 + n, p0 + n),
                          m_sketch.addLine(p0 + n, p0)};
        for (int i = 0; i < 4; ++i) {
            Constraint c;
            c.type = ConstraintType::Coincident;
            c.a = {l[i], Role::End};
            c.b = {l[(i + 1) % 4], Role::Start};
            tryConstrain(c);
        }
        for (const auto& [type, a, b] : {std::tuple{ConstraintType::Perpendicular, 0, 1},
                                         std::tuple{ConstraintType::Parallel, 0, 2},
                                         std::tuple{ConstraintType::Parallel, 1, 3}}) {
            Constraint c;
            c.type = type;
            c.a = {l[a], Role::Edge};
            c.b = {l[b], Role::Edge};
            tryConstrain(c);
        }
        constrainToSnap({l[0], Role::Start}, m_clicks[0]);
        constrainToSnap({l[0], Role::End}, m_clicks[1]);
        m_clicks.clear();
        sketchChanged();
        return;
    }
    case Tool::Offset: {
        if (m_clicks.empty()) {
            const auto hit = hitTest(p);
            if (!hit || hit->kind != Item::Kind::Edge) {
                return;
            }
            m_offsetChain = sketch::connectedChain(m_sketch, hit->ref.geom);
            if (m_offsetChain.empty()) {
                emit statusChanged(tr("Offset works on lines, arcs and circles"));
                return;
            }
            m_selection.clear();
            for (int g : m_offsetChain) {
                m_selection.push_back(Item{Item::Kind::Edge, {g, Role::Edge}, -1});
            }
            m_clicks.push_back(s);
            resetFields();
            refresh();
            refreshPreview();
            updateStatus();
            return;
        }
        const double distance = offsetDistance(m_cursor);
        if (std::abs(distance) < 2.0 * pixel()) {
            return;
        }
        pushUndo();
        if (sketch::offsetChain(m_sketch, m_offsetChain, distance).empty()) {
            m_undo.pop_back();
            emit statusChanged(tr("That offset does not fit; try a smaller distance"));
            return;
        }
        m_offsetChain.clear();
        m_selection.clear();
        m_clicks.clear();
        resetFields();
        sketchChanged();
        return;
    }
    case Tool::Spline: {
        // Clicking the first point again (with three or more) closes the curve.
        if (m_clicks.size() >= 3 && sketch::length(s.pos - m_clicks.front().pos) < kPointPickPx * pixel()) {
            finishSpline(true);
            return;
        }
        if (!m_clicks.empty() && sketch::length(s.pos - m_clicks.back().pos) < 2.0 * pixel()) {
            return; // the second press of a double-click
        }
        m_clicks.push_back(s);
        refreshPreview();
        updateStatus();
        return;
    }
    case Tool::Slot: {
        if (m_clicks.empty()) {
            m_clicks.push_back(s);
            resetFields();
            refreshPreview();
            updateStatus();
            return;
        }
        if (m_clicks.size() == 1) {
            if (overridden) {
                s = Snap{applyTyped(s.pos), {}, {}};
            }
            if (sketch::length(s.pos - m_clicks.front().pos) < 2.0 * pixel()) {
                return;
            }
            m_slotLength = value0;
            m_clicks.push_back(s);
            resetFields();
            refreshPreview();
            updateStatus();
            return;
        }
        const Vec2 a = m_clicks[0].pos;
        const Vec2 b = m_clicks[1].pos;
        const double width = value0 ? std::abs(*value0) : 2.0 * std::abs(cross(normalised(b - a), s.pos - a));
        if (width < 2.0 * pixel()) {
            return;
        }
        pushUndo();
        const sketch::SlotShape slot = sketch::addSlot(m_sketch, a, b, width);
        constrainToSnap({slot.arcs[0], Role::Center}, m_clicks[0]);
        constrainToSnap({slot.arcs[1], Role::Center}, m_clicks[1]);
        if (m_slotLength) {
            addTypedDimension(ConstraintType::Distance, {slot.axis, Role::Edge}, *m_slotLength);
        }
        if (value0) {
            Constraint w;
            w.type = ConstraintType::Distance;
            w.a = {slot.lines[0], Role::Edge};
            w.b = {slot.lines[1], Role::Edge};
            w.value = width;
            if (sketch::addConstraint(m_sketch, w) != sketch::AddStatus::Added) {
                w.driving = false;
                sketch::addConstraint(m_sketch, w);
            }
        }
        m_slotLength.reset();
        m_clicks.clear();
        resetFields();
        sketchChanged();
        return;
    }
    default:
        return;
    }
}

// ---------------------------------------------------------------------------
// Sketch fillet and mirror

void SketchEditor::filletClick(Vec2 p) {
    if (m_filletCorner) {
        commitFillet(); // clicking away accepts, as with dimensions
        return;
    }
    const auto corner = sketch::lineCorner(m_sketch, p, kPointPickPx * pixel());
    if (!corner) {
        emit statusChanged(tr("Click a corner where two lines meet"));
        return;
    }
    m_filletCorner = corner;
    m_fields = {{tr("Radius"), formatLength(m_filletRadius), false}};
    m_activeField = 0;
    refreshPreview();
    updateStatus();
}

void SketchEditor::commitFillet() {
    if (!m_filletCorner) {
        return;
    }
    const double radius = fieldValue(0) ? std::abs(*fieldValue(0)) : m_filletRadius;
    sketch::Sketch trial = m_sketch;
    if (!sketch::filletCorner(trial, m_filletCorner->first, m_filletCorner->second, radius)) {
        emit statusChanged(tr("A %1 mm radius does not fit that corner; type a smaller one or press Esc")
                               .arg(formatLength(radius)));
        return;
    }
    pushUndo();
    m_sketch = std::move(trial);
    m_filletRadius = radius;
    m_filletCorner.reset();
    m_fields.clear();
    m_selection.clear();
    sketchChanged();
}

void SketchEditor::mirrorClick(Vec2 p) {
    const auto hit = hitTest(p);
    if (!hit || hit->kind == Item::Kind::Constraint) {
        return;
    }
    const int g = hit->ref.geom;
    const sketch::Geometry& geo = m_sketch.geometry(g);
    const bool isLine = hit->kind == Item::Kind::Edge && geo.type == GeomType::Line;
    const bool inSet = std::find(m_mirrorObjects.begin(), m_mirrorObjects.end(), g) != m_mirrorObjects.end();
    // The mirror line: once asked for, or straight away for a construction line.
    if (isLine && !inSet && !m_mirrorObjects.empty() && (m_mirrorPickLine || geo.construction)) {
        pushUndo();
        const auto created = sketch::mirror(m_sketch, m_mirrorObjects, g);
        if (created.empty()) {
            m_undo.pop_back();
            emit statusChanged(tr("Nothing to mirror"));
            return;
        }
        m_mirrorObjects.clear();
        m_mirrorPickLine = false;
        m_selection.clear();
        sketchChanged();
        emit statusChanged(tr("Mirrored %n item(s)", nullptr, static_cast<int>(created.size())));
        return;
    }
    if (m_mirrorPickLine) {
        emit statusChanged(tr("Click a line to mirror across"));
        return;
    }
    if (hit->kind == Item::Kind::Point && geo.type != GeomType::Point) {
        return; // the ends of curves come along with their curves
    }
    if (inSet) {
        std::erase(m_mirrorObjects, g);
    } else {
        m_mirrorObjects.push_back(g);
    }
    m_selection.clear();
    for (int o : m_mirrorObjects) {
        const bool point = m_sketch.geometry(o).type == GeomType::Point;
        m_selection.push_back(Item{point ? Item::Kind::Point : Item::Kind::Edge, {o, point ? Role::Start : Role::Edge}, -1});
    }
    refresh();
    updateStatus();
}

QString SketchEditor::mirrorHint() const {
    if (m_mirrorPickLine) {
        return tr("Mirror: click the mirror line (Esc to start again)");
    }
    if (m_mirrorObjects.empty()) {
        return tr("Mirror: click the curves to mirror");
    }
    return tr("Mirror: %n picked; click more, or press Enter and click the mirror line (or click a construction line)",
              nullptr, static_cast<int>(m_mirrorObjects.size()));
}

void SketchEditor::openPatternPanel() {
    const bool ring = m_tool == Tool::CircularPattern;
    auto* panel = new FeaturePanel(m_dialogParent, ring ? tr("Circular Pattern") : tr("Rectangular Pattern"));
    m_patternObjectsLabel = panel->addSelection(tr("Objects"));
    m_patternCounts.clear();
    m_patternValues.clear();
    m_patternDirection = nullptr;
    m_patternCentreLabel = nullptr;
    if (ring) {
        m_patternCentreLabel = panel->addSelection(tr("Center Point"));
        m_patternCounts = {panel->addCount(tr("Quantity"), m_pattern.ringCount, 2)};
        m_patternValues = {panel->addAngle(tr("Angle"), m_pattern.angle)};
    } else {
        m_patternDirection = panel->addChoice(tr("Direction"), {tr("Along X"), tr("Along Y")}, m_pattern.direction);
        m_patternCounts = {panel->addCount(tr("Quantity"), m_pattern.count, 1)};
        m_patternValues = {panel->addLength(tr("Distance"), m_pattern.distance)};
        m_patternCounts.push_back(panel->addCount(tr("Quantity 2"), m_pattern.count2, 1));
        m_patternValues.push_back(panel->addLength(tr("Distance 2"), m_pattern.distance2));
    }
    m_patternPanel = panel;
    connect(panel, &FeaturePanel::changed, this, [this] {
        readPatternPanel();
        refreshPreview();
    });
    connect(panel, &QDialog::accepted, this, [this] {
        readPatternPanel();
        if (m_patternObjects.empty()) {
            emit statusChanged(tr("Pattern cancelled: no curves were picked"));
        } else {
            pushUndo();
            const auto created = applyPattern(m_sketch);
            if (created.empty()) {
                m_undo.pop_back();
            } else {
                sketchChanged();
            }
        }
        m_selection.clear();
        setTool(Tool::Select);
    });
    connect(panel, &QDialog::rejected, this, [this] { setTool(Tool::Select); });
    readPatternPanel();
    panel->showBeside(QRect(m_viewport->mapToGlobal(QPoint(0, 0)), m_viewport->size()));
}

void SketchEditor::closePatternPanel() {
    if (m_patternPanel == nullptr) {
        return;
    }
    FeaturePanel* panel = m_patternPanel;
    m_patternPanel = nullptr;
    m_patternObjectsLabel = nullptr;
    m_patternCentreLabel = nullptr;
    m_patternCounts.clear();
    m_patternValues.clear();
    m_patternDirection = nullptr;
    panel->disconnect(this);
    panel->hide();
    panel->deleteLater();
}

void SketchEditor::readPatternPanel() {
    if (m_patternPanel == nullptr) {
        return;
    }
    if (m_tool == Tool::CircularPattern) {
        m_pattern.ringCount = m_patternCounts[0]->value();
        m_pattern.angle = m_patternValues[0]->value();
        const bool origin = m_patternCentre.geom == 0;
        m_patternCentreLabel->setText(origin ? tr("Origin") : tr("Point"));
    } else {
        m_pattern.direction = m_patternDirection->currentIndex();
        m_pattern.count = m_patternCounts[0]->value();
        m_pattern.distance = m_patternValues[0]->value();
        m_pattern.count2 = m_patternCounts[1]->value();
        m_pattern.distance2 = m_patternValues[1]->value();
    }
    m_patternObjectsLabel->setText(m_patternObjects.empty()
                                       ? tr("Click curves")
                                       : tr("%n selected", nullptr, static_cast<int>(m_patternObjects.size())));
}

std::vector<int> SketchEditor::applyPattern(sketch::Sketch& s) const {
    if (m_tool == Tool::CircularPattern) {
        return sketch::circularPattern(s, m_patternObjects, m_patternCentre, m_pattern.ringCount,
                                       m_pattern.angle * std::numbers::pi / 180.0);
    }
    const Vec2 x{1.0, 0.0};
    const Vec2 y{0.0, 1.0};
    const bool alongY = m_pattern.direction == 1;
    return sketch::rectangularPattern(s, m_patternObjects, (alongY ? y : x) * m_pattern.distance, m_pattern.count,
                                      (alongY ? x : y) * m_pattern.distance2, m_pattern.count2);
}

void SketchEditor::patternClick(Vec2 p) {
    const auto hit = hitTest(p);
    if (!hit || hit->kind == Item::Kind::Constraint) {
        return;
    }
    const int g = hit->ref.geom;
    const sketch::Geometry& geo = m_sketch.geometry(g);
    if (hit->kind == Item::Kind::Point) {
        // A point: the centre of a circular pattern; a sketch point is patterned otherwise.
        if (m_tool == Tool::CircularPattern) {
            m_patternCentre = hit->ref;
            readPatternPanel();
            refresh();
            refreshPreview();
            updateStatus();
            return;
        }
        if (geo.type != GeomType::Point || geo.external) {
            return; // the ends of curves come along with their curves
        }
    }
    const auto it = std::find(m_patternObjects.begin(), m_patternObjects.end(), g);
    if (it != m_patternObjects.end()) {
        m_patternObjects.erase(it);
    } else {
        m_patternObjects.push_back(g);
    }
    m_selection.clear();
    for (int o : m_patternObjects) {
        const bool point = m_sketch.geometry(o).type == GeomType::Point;
        m_selection.push_back(Item{point ? Item::Kind::Point : Item::Kind::Edge, {o, point ? Role::Start : Role::Edge}, -1});
    }
    readPatternPanel();
    refresh();
    refreshPreview();
    updateStatus();
}

QString SketchEditor::patternHint() const {
    if (m_tool == Tool::CircularPattern) {
        return m_patternObjects.empty()
                   ? tr("Circular Pattern: click the curves to pattern, and a point to turn about (the origin by default)")
                   : tr("Circular Pattern: click more curves, a point to turn about, or OK");
    }
    return m_patternObjects.empty() ? tr("Rectangular Pattern: click the curves to pattern")
                                    : tr("Rectangular Pattern: click more curves, set the counts and distances, then OK");
}

// ---------------------------------------------------------------------------
// Typed values while drawing

void SketchEditor::resetFields() {
    m_fields.clear();
    m_activeField = 0;
    if (m_clicks.empty()) {
        return;
    }
    switch (m_tool) {
    case Tool::Line:
        m_fields = {{tr("Length"), {}, false}, {tr("Angle"), {}, false}};
        break;
    case Tool::Rectangle:
        m_fields = {{tr("Width"), {}, false}, {tr("Height"), {}, false}};
        break;
    case Tool::Circle:
        m_fields = {{tr("Diameter"), {}, false}};
        break;
    case Tool::CenterRectangle:
        m_fields = {{tr("Width"), {}, false}, {tr("Height"), {}, false}};
        break;
    case Tool::Polygon:
        m_fields = {{tr("Diameter"), {}, false}, {tr("Sides"), {}, false}};
        break;
    case Tool::Slot:
        m_fields = {{m_clicks.size() == 1 ? tr("Length") : tr("Width"), {}, false}};
        break;
    case Tool::Offset:
        m_fields = {{tr("Distance"), {}, false}};
        break;
    default:
        break;
    }
}

std::optional<double> SketchEditor::fieldValue(int index) const {
    if (index < 0 || index >= static_cast<int>(m_fields.size())) {
        return std::nullopt;
    }
    const Field& f = m_fields[static_cast<std::size_t>(index)];
    if (!f.typed) {
        return std::nullopt;
    }
    bool ok = false;
    const double v = QString(f.text).replace(',', '.').toDouble(&ok);
    if (ok) {
        return v;
    }
    // An expression, perhaps of parameters: "width / 2", "1 in".
    return core::evaluate(f.text.toStdString(), m_lookup);
}

std::string SketchEditor::fieldExpression(int index) const {
    if (index < 0 || index >= static_cast<int>(m_fields.size())) {
        return {};
    }
    const Field& f = m_fields[static_cast<std::size_t>(index)];
    const std::string text = QString(f.text).replace(',', '.').trimmed().toStdString();
    if (!f.typed || core::isPlainNumber(text) || !fieldValue(index)) {
        return {};
    }
    return text;
}

bool SketchEditor::anyTyped() const {
    for (int i = 0; i < static_cast<int>(m_fields.size()); ++i) {
        if (fieldValue(i)) {
            return true;
        }
    }
    return false;
}

Vec2 SketchEditor::applyTyped(Vec2 cursor) const {
    if (m_clicks.empty()) {
        return cursor;
    }
    const auto v0 = fieldValue(0);
    const auto v1 = fieldValue(1);
    switch (m_tool) {
    case Tool::Line: {
        const Vec2 from = m_clicks.back().pos;
        const Vec2 d = cursor - from;
        const double len = v0 ? std::abs(*v0) : sketch::length(d);
        const double angle = v1 ? *v1 * std::numbers::pi / 180.0 : std::atan2(d.y, d.x);
        return from + Vec2{std::cos(angle), std::sin(angle)} * len;
    }
    case Tool::Rectangle: {
        const Vec2 a = m_clicks.front().pos;
        double dx = cursor.x - a.x;
        double dy = cursor.y - a.y;
        if (v0) {
            dx = std::copysign(std::abs(*v0), dx == 0.0 ? 1.0 : dx);
        }
        if (v1) {
            dy = std::copysign(std::abs(*v1), dy == 0.0 ? 1.0 : dy);
        }
        return a + Vec2{dx, dy};
    }
    case Tool::CenterRectangle: {
        const Vec2 c = m_clicks.front().pos;
        double dx = cursor.x - c.x;
        double dy = cursor.y - c.y;
        if (v0) {
            dx = std::copysign(std::abs(*v0) / 2.0, dx == 0.0 ? 1.0 : dx);
        }
        if (v1) {
            dy = std::copysign(std::abs(*v1) / 2.0, dy == 0.0 ? 1.0 : dy);
        }
        return c + Vec2{dx, dy};
    }
    case Tool::Polygon: {
        const Vec2 c = m_clicks.front().pos;
        if (!v0) {
            return cursor;
        }
        Vec2 dir = cursor - c;
        dir = sketch::length(dir) > 0.0 ? normalised(dir) : Vec2{1.0, 0.0};
        return c + dir * (std::abs(*v0) / 2.0);
    }
    case Tool::Slot: {
        if (m_clicks.size() != 1 || !v0) {
            return cursor;
        }
        const Vec2 a = m_clicks.front().pos;
        Vec2 dir = cursor - a;
        dir = sketch::length(dir) > 0.0 ? normalised(dir) : Vec2{1.0, 0.0};
        return a + dir * std::abs(*v0);
    }
    case Tool::Circle: {
        const Vec2 c = m_clicks.front().pos;
        if (!v0) {
            return cursor;
        }
        Vec2 dir = cursor - c;
        dir = sketch::length(dir) > 0.0 ? normalised(dir) : Vec2{1.0, 0.0};
        return c + dir * (std::abs(*v0) / 2.0);
    }
    default:
        return cursor;
    }
}

void SketchEditor::addTypedDimension(ConstraintType type, Ref a, double value) {
    Constraint c;
    c.type = type;
    c.a = a;
    c.value = std::abs(value);
    const sketch::AddStatus status = sketch::addConstraint(m_sketch, c);
    if (status == sketch::AddStatus::Redundant || status == sketch::AddStatus::Conflicting) {
        c.driving = false;
        sketch::addConstraint(m_sketch, c);
    }
}

bool SketchEditor::handleKey(int key, const QString& text) {
    if (m_tool == Tool::Spline && (key == Qt::Key_Return || key == Qt::Key_Enter)) {
        finishSpline(false);
        return true;
    }
    if (m_tool == Tool::Mirror && (key == Qt::Key_Return || key == Qt::Key_Enter)) {
        if (!m_mirrorObjects.empty()) {
            m_mirrorPickLine = true;
            updateStatus();
        }
        return true;
    }
    if (valueBoxActive() && !m_fields.empty()) {
        // The value box of a dimension being placed or edited: the shown value is
        // selected, so the first key replaces it.
        Field& f = m_fields.front();
        // Numbers, or an expression of parameters ("width/2 + 1 in").
        const bool numeric = text.size() == 1 && text[0].isPrint();
        if (numeric || key == Qt::Key_Backspace) {
            if (!f.typed) {
                f.text.clear();
                f.typed = true;
            }
            if (numeric) {
                f.text += text;
            } else {
                f.text.chop(1);
            }
        } else if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            if (m_filletCorner) {
                commitFillet();
            } else {
                commitDimension();
            }
            return true;
        } else if (key == Qt::Key_Escape) {
            cancel();
            return true;
        } else {
            return false;
        }
        refreshPreview();
        return true;
    }
    if (m_fields.empty()) {
        return false;
    }
    Field& field = m_fields[static_cast<std::size_t>(m_activeField)];
    if (text.size() == 1 && (text[0].isDigit() || text[0] == '.' || text[0] == ',' || text[0] == '-')) {
        if (!field.typed) {
            field.text.clear();
            field.typed = true;
        }
        field.text += text;
    } else if (key == Qt::Key_Backspace) {
        if (!field.typed) {
            return true;
        }
        field.text.chop(1);
        field.typed = !field.text.isEmpty();
    } else if (key == Qt::Key_Tab) {
        m_activeField = (m_activeField + 1) % static_cast<int>(m_fields.size());
    } else if (key == Qt::Key_Backtab) {
        m_activeField = (m_activeField + static_cast<int>(m_fields.size()) - 1) % static_cast<int>(m_fields.size());
    } else if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        drawClick(m_cursor, true);
        return true;
    } else {
        return false;
    }
    refreshPreview();
    return true;
}

bool SketchEditor::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_viewport && event->type() == QEvent::ShortcutOverride && valueBoxActive()) {
        // Typing an expression into a dimension: letters are text, not tool shortcuts.
        auto* key = static_cast<QKeyEvent*>(event);
        if (!(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) && key->text().size() == 1 &&
            key->text()[0].isPrint()) {
            event->accept();
            return true;
        }
    }
    if (watched == m_viewport && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) {
            return false;
        }
        return handleKey(key->key(), key->text());
    }
    return QObject::eventFilter(watched, event);
}

// ---------------------------------------------------------------------------
// Dimensions

void SketchEditor::dimensionClick(Vec2 p) {
    auto hit = hitTest(p);
    if (hit && hit->kind == Item::Kind::Constraint) {
        hit.reset();
    }
    if (!m_dimensionFirst) {
        if (hit) {
            m_dimensionFirst = hit;
            m_selection = {*hit};
            refresh();
            refreshPreview();
            updateStatus();
        }
        return;
    }
    if (!m_dimensionSecond && hit && *hit != *m_dimensionFirst) {
        m_dimensionSecond = hit;
        if (!dimensionFor(p)) {
            m_dimensionSecond.reset();
            emit statusChanged(tr("Cannot dimension between those; pick something else"));
            return;
        }
        m_selection = {*m_dimensionFirst, *hit};
        refresh();
        refreshPreview();
        updateStatus();
        return;
    }
    // Empty space (or the same item again): place the dimension here.
    placeDimension(p);
}

namespace {

// Picks horizontal, vertical or aligned from where the label is, as Fusion does: beside
// the pair gives the vertical distance, above or below it the horizontal one.
ConstraintType linearType(Vec2 p, Vec2 q, Vec2 label) {
    constexpr double eps = 1e-9;
    if (std::abs(q.x - p.x) < eps || std::abs(q.y - p.y) < eps) {
        return ConstraintType::Distance; // already along an axis
    }
    const bool besideX = label.x < std::min(p.x, q.x) || label.x > std::max(p.x, q.x);
    const bool besideY = label.y < std::min(p.y, q.y) || label.y > std::max(p.y, q.y);
    if (besideX && !besideY) {
        return ConstraintType::DistanceY;
    }
    if (besideY && !besideX) {
        return ConstraintType::DistanceX;
    }
    return ConstraintType::Distance;
}

// A typed value (mm, or degrees for angles) as the constraint stores it, keeping the
// direction of `reference` for signed dimensions.
double storedValue(ConstraintType type, double entered, double reference) {
    const double sign = reference < 0.0 ? -1.0 : 1.0;
    if (type == ConstraintType::Angle) {
        return sign * std::abs(entered) * std::numbers::pi / 180.0;
    }
    return sign * std::abs(entered);
}

// The value shown in a dimension's edit box.
QString editText(const Constraint& c) {
    if (c.type == ConstraintType::Angle) {
        return formatLength(std::abs(c.value) * 180.0 / std::numbers::pi);
    }
    return formatLength(std::abs(c.value));
}

QString dimensionText(const Constraint& c, double v) {
    switch (c.type) {
    case ConstraintType::Radius:
        return "R" + formatLength(std::abs(v));
    case ConstraintType::Diameter:
        return QString::fromUtf8("\xC3\x98") + formatLength(std::abs(v));
    case ConstraintType::Angle:
        return QString::number(std::abs(v) * 180.0 / std::numbers::pi, 'f', 1) + QString::fromUtf8("\xC2\xB0");
    default:
        return formatLength(std::abs(v));
    }
}

kernel::PlanarCurve segment(Vec2 a, Vec2 b) {
    kernel::PlanarCurve c;
    c.kind = kernel::PlanarCurve::Kind::Line;
    c.x0 = a.x;
    c.y0 = a.y;
    c.x1 = b.x;
    c.y1 = b.y;
    return c;
}

} // namespace

std::optional<Constraint> SketchEditor::dimensionFor(Vec2 cursor) const {
    if (!m_dimensionFirst) {
        return std::nullopt;
    }
    const Item first = *m_dimensionFirst;
    Constraint c;
    if (!m_dimensionSecond) {
        if (first.kind != Item::Kind::Edge) {
            return std::nullopt; // a lone point has no size
        }
        const sketch::Geometry& g = m_sketch.geometry(first.ref.geom);
        c.a = first.ref;
        switch (g.type) {
        case GeomType::Circle:
            c.type = ConstraintType::Diameter;
            break;
        case GeomType::Arc:
        case GeomType::Ellipse:
        case GeomType::EllipticalArc:
            c.type = ConstraintType::Radius;
            break;
        default:
            c.type = linearType(g.a, g.b, cursor);
            break;
        }
    } else {
        // Circles and arcs count as their centres.
        auto asRef = [this](const Item& item) {
            const GeomType t = m_sketch.geometry(item.ref.geom).type;
            if (item.kind == Item::Kind::Edge &&
                (t == GeomType::Circle || t == GeomType::Arc || t == GeomType::Ellipse ||
                 t == GeomType::EllipticalArc)) {
                return Ref{item.ref.geom, Role::Center};
            }
            return item.ref;
        };
        Ref a = asRef(first);
        Ref b = asRef(*m_dimensionSecond);
        const bool aLine = a.role == Role::Edge;
        const bool bLine = b.role == Role::Edge;
        if (aLine && bLine) {
            const sketch::Geometry& ga = m_sketch.geometry(a.geom);
            const sketch::Geometry& gb = m_sketch.geometry(b.geom);
            const bool parallel = std::abs(cross(normalised(ga.b - ga.a), normalised(gb.b - gb.a))) < 1e-6;
            c.type = parallel ? ConstraintType::Distance : ConstraintType::Angle;
        } else if (aLine || bLine) {
            if (aLine) {
                std::swap(a, b); // the point first, then the line
            }
            c.type = ConstraintType::Distance;
        } else {
            c.type = linearType(m_sketch.point(a), m_sketch.point(b), cursor);
        }
        c.a = a;
        c.b = b;
    }
    if (!sketch::isValid(m_sketch, c)) {
        return std::nullopt;
    }
    c.value = sketch::measure(m_sketch, c);
    c.labelOffset = cursor - dimensionAnchor(c);
    return c;
}

void SketchEditor::placeDimension(Vec2 p) {
    const auto c = dimensionFor(p);
    if (!c && !m_dimensionSecond) {
        emit statusChanged(tr("A point needs a second item to dimension to"));
        return;
    }
    m_dimensionFirst.reset();
    m_dimensionSecond.reset();
    m_selection.clear();
    if (!c) {
        refresh();
        refreshPreview();
        emit statusChanged(tr("Cannot dimension that combination"));
        return;
    }
    // Would it drive anything? Try it at its current value: if the sketch already fixes
    // that size, it can only be a driven (reference) dimension.
    sketch::Sketch trial = m_sketch;
    const sketch::AddStatus status = sketch::addConstraint(trial, *c);
    if (status == sketch::AddStatus::Added) {
        m_dimensionDraft = *c;
        m_fields = {{QString(), editText(*c), false}};
        m_activeField = 0;
        refresh();
        refreshPreview();
        updateStatus();
        return;
    }
    if (status == sketch::AddStatus::Invalid) {
        emit statusChanged(tr("Cannot dimension that combination"));
        refresh();
        return;
    }
    Constraint driven = *c;
    driven.driving = false;
    pushUndo();
    sketch::addConstraint(m_sketch, driven);
    sketchChanged();
    emit statusChanged(tr("Already constrained, so this is a driven dimension (shown in brackets)"));
}

void SketchEditor::startEditDimension(int index) {
    const Constraint& c = m_sketch.constraints()[static_cast<std::size_t>(index)];
    if (!c.driving) {
        emit statusChanged(tr("Driven dimensions show a measurement and cannot be edited."));
        return;
    }
    clearDimensionState();
    m_dimensionEdit = index;
    m_fields = {{QString(), c.expression.empty() ? editText(c) : QString::fromStdString(c.expression), false}};
    m_activeField = 0;
    m_selection.clear();
    refresh();
    refreshPreview();
    updateStatus();
}

void SketchEditor::commitDimension() {
    const auto typed = fieldValue(0);
    const std::string expression = fieldExpression(0);
    if (!typed && !m_fields.empty() && m_fields.front().typed) {
        emit statusChanged(tr("That is not a number or an expression of parameters"));
        return;
    }
    if (m_dimensionEdit >= 0) {
        const int index = m_dimensionEdit;
        if (typed) {
            sketch::Sketch trial = m_sketch;
            Constraint& edited = trial.constraints()[static_cast<std::size_t>(index)];
            edited.value = storedValue(edited.type, *typed, edited.value);
            edited.expression = expression;
            if (edited.group != 0) {
                // An offset's one dimension drives its whole group.
                const int group = edited.group;
                const double v = edited.value;
                for (Constraint& other : trial.constraints()) {
                    if (other.group == group && other.driving) {
                        other.value = v;
                    }
                }
            }
            if (!sketch::solve(trial).converged) {
                emit statusChanged(tr("The sketch cannot be solved with that value; type another or press Esc"));
                return;
            }
            pushUndo();
            m_sketch = std::move(trial);
        }
        clearDimensionState();
        sketchChanged();
        return;
    }
    if (!m_dimensionDraft) {
        return;
    }
    Constraint c = *m_dimensionDraft;
    if (typed) {
        c.value = storedValue(c.type, *typed, c.value);
        c.expression = expression;
    }
    pushUndo();
    if (sketch::addConstraint(m_sketch, c) != sketch::AddStatus::Added) {
        m_undo.pop_back();
        emit statusChanged(tr("The sketch cannot be solved with that value; type another or press Esc"));
        return;
    }
    clearDimensionState();
    sketchChanged();
}

void SketchEditor::clearDimensionState() {
    if (editingDimensionValue()) {
        m_fields.clear();
        m_activeField = 0;
    }
    m_dimensionFirst.reset();
    m_dimensionSecond.reset();
    m_dimensionDraft.reset();
    m_dimensionEdit = -1;
}

QString SketchEditor::dimensionHint() const {
    if (editingDimensionValue()) {
        return tr("Type the value and press Enter (or click elsewhere); Esc cancels");
    }
    if (m_dimensionSecond) {
        return tr("Dimension: move to position it, then click to place");
    }
    if (m_dimensionFirst) {
        return tr("Dimension: click a second item, or move to position the dimension and click");
    }
    return tr("Dimension: click a line, circle, arc or point");
}

Vec2 SketchEditor::dimensionAnchor(const Constraint& c) const {
    const double px = pixel();
    const sketch::Geometry& ga = m_sketch.geometry(c.a.geom);
    switch (c.type) {
    case ConstraintType::Distance:
        if (!c.b.valid()) {
            return (ga.a + ga.b) * 0.5 + leftNormal(ga.b - ga.a) * (-16.0 * px);
        }
        if (c.b.role == Role::Edge) {
            const sketch::Geometry& gb = m_sketch.geometry(c.b.geom);
            const Vec2 p = c.a.role == Role::Edge ? gb.a : m_sketch.point(c.a);
            const sketch::Geometry& line = c.a.role == Role::Edge ? ga : gb;
            return (p + nearestOnEdge(line, p)) * 0.5;
        } else {
            const Vec2 p = m_sketch.point(c.a);
            const Vec2 q = m_sketch.point(c.b);
            return (p + q) * 0.5 + leftNormal(q - p) * (12.0 * px);
        }
    case ConstraintType::DistanceX:
    case ConstraintType::DistanceY:
        return c.b.valid() ? (m_sketch.point(c.a) + m_sketch.point(c.b)) * 0.5 : (ga.a + ga.b) * 0.5;
    case ConstraintType::Radius:
    case ConstraintType::Diameter: {
        const Vec2 dir{std::sqrt(0.5), std::sqrt(0.5)};
        return ga.c + dir * (ga.radius() + 14.0 * px);
    }
    case ConstraintType::Angle: {
        const sketch::Geometry& gb = m_sketch.geometry(c.b.geom);
        const Vec2 da = normalised(ga.b - ga.a);
        const Vec2 db = normalised(gb.b - gb.a);
        const double den = cross(da, db);
        Vec2 corner = ga.a;
        if (std::abs(den) > 1e-9) {
            const double t = cross(gb.a - ga.a, db) / den;
            corner = ga.a + da * t;
        }
        return corner + normalised(da + db) * (30.0 * px);
    }
    case ConstraintType::Offset: {
        const sketch::Geometry& gb = m_sketch.geometry(c.b.geom);
        if (ga.type == GeomType::Line) {
            const Vec2 q = (gb.a + gb.b) * 0.5;
            return (q + nearestOnEdge(ga, q)) * 0.5;
        }
        const Vec2 dir{std::sqrt(0.5), std::sqrt(0.5)};
        return ga.c + dir * ((ga.radius() + gb.radius()) * 0.5);
    }
    default:
        return ga.a;
    }
}

Vec2 SketchEditor::dimensionLabel(const Constraint& c) const { return dimensionAnchor(c) + c.labelOffset; }

void SketchEditor::addDimensionLines(const Constraint& c, Vec2 label, const QColor& color,
                                     std::vector<viewer::DisplayItem>& items) const {
    const double px = pixel();
    auto add = [&](Vec2 a, Vec2 b) {
        if (sketch::length(b - a) < 1e-9) {
            return;
        }
        viewer::DisplayItem item;
        item.shape = kernel::makeEdge(m_plane, segment(a, b));
        item.style.color = color;
        item.style.lineWidth = 1.0;
        items.push_back(item);
    };
    // An arrowhead with its tip at `tip`, pointing along `dir`.
    auto arrow = [&](Vec2 tip, Vec2 dir) {
        const Vec2 d = normalised(dir);
        const Vec2 n{-d.y, d.x};
        add(tip, tip - d * (8.0 * px) + n * (3.0 * px));
        add(tip, tip - d * (8.0 * px) - n * (3.0 * px));
    };
    // A straight dimension between p and q measured along u, its line through the label.
    auto linear = [&](Vec2 p, Vec2 q, Vec2 u) {
        u = normalised(u);
        const Vec2 n{-u.y, u.x};
        const Vec2 p1 = p + n * dot(label - p, n);
        const Vec2 q1 = q + n * dot(label - q, n);
        auto extension = [&](Vec2 from, Vec2 to) {
            const Vec2 d = to - from;
            if (sketch::length(d) < 3.0 * px) {
                return;
            }
            const Vec2 e = normalised(d);
            add(from + e * (3.0 * px), to + e * (4.0 * px));
        };
        extension(p, p1);
        extension(q, q1);
        const double len = sketch::length(q1 - p1);
        if (len < 1e-9) {
            return;
        }
        const Vec2 along = normalised(q1 - p1);
        add(p1, q1);
        arrow(p1, p1 - q1);
        arrow(q1, q1 - p1);
        const double t = dot(label - p1, along);
        if (t < 0.0) {
            add(p1, p1 + along * t);
        } else if (t > len) {
            add(q1, p1 + along * t);
        }
    };
    const sketch::Geometry& ga = m_sketch.geometry(c.a.geom);
    switch (c.type) {
    case ConstraintType::Distance:
        if (!c.b.valid()) {
            linear(ga.a, ga.b, ga.b - ga.a);
        } else if (c.b.role == Role::Edge) {
            const sketch::Geometry& gb = m_sketch.geometry(c.b.geom);
            const Vec2 p = c.a.role == Role::Edge ? gb.a : m_sketch.point(c.a);
            const sketch::Geometry& line = c.a.role == Role::Edge ? ga : gb;
            // The foot of the perpendicular on the (infinite) line.
            const Vec2 d = normalised(line.b - line.a);
            const Vec2 foot = line.a + d * dot(p - line.a, d);
            if (sketch::length(foot - p) > 1e-9) {
                linear(p, foot, foot - p);
            }
        } else {
            const Vec2 p = m_sketch.point(c.a);
            const Vec2 q = m_sketch.point(c.b);
            linear(p, q, q - p);
        }
        break;
    case ConstraintType::Offset: {
        const sketch::Geometry& gb = m_sketch.geometry(c.b.geom);
        if (ga.type == GeomType::Line) {
            const Vec2 q = (gb.a + gb.b) * 0.5;
            const Vec2 d = normalised(ga.b - ga.a);
            const Vec2 foot = ga.a + d * dot(q - ga.a, d);
            if (sketch::length(foot - q) > 1e-9) {
                linear(foot, q, q - foot);
            }
        } else {
            const Vec2 dir = normalised(label - ga.c);
            linear(ga.c + dir * ga.radius(), ga.c + dir * gb.radius(), dir);
        }
        break;
    }
    case ConstraintType::DistanceX:
    case ConstraintType::DistanceY: {
        const Vec2 p = c.b.valid() ? m_sketch.point(c.a) : ga.a;
        const Vec2 q = c.b.valid() ? m_sketch.point(c.b) : ga.b;
        linear(p, q, c.type == ConstraintType::DistanceX ? Vec2{1.0, 0.0} : Vec2{0.0, 1.0});
        break;
    }
    case ConstraintType::Radius:
    case ConstraintType::Diameter: {
        const double r = ga.radius();
        const Vec2 dir = normalised(label - ga.c);
        const Vec2 rim = ga.c + dir * r;
        const Vec2 start = c.type == ConstraintType::Diameter ? ga.c - dir * r : ga.c;
        add(start, rim);
        arrow(rim, dir);
        if (c.type == ConstraintType::Diameter) {
            arrow(start, dir * -1.0);
        }
        if (sketch::length(label - ga.c) > r) {
            add(rim, label);
        }
        break;
    }
    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// Commands on the selection

void SketchEditor::applyConstraint(ConstraintType type) {
    std::vector<Ref> points;
    std::vector<Ref> edges;
    for (const Item& item : m_selection) {
        if (item.kind == Item::Kind::Point) {
            points.push_back(item.ref);
        } else if (item.kind == Item::Kind::Edge) {
            edges.push_back(item.ref);
        }
    }
    std::vector<Constraint> toAdd;
    auto make = [](ConstraintType t, Ref a, Ref b = {}, Ref c = {}) {
        Constraint k;
        k.type = t;
        k.a = a;
        k.b = b;
        k.c = c;
        return k;
    };
    QString need;
    switch (type) {
    case ConstraintType::Horizontal:
    case ConstraintType::Vertical:
        for (Ref e : edges) {
            toAdd.push_back(make(type, e));
        }
        if (edges.empty() && points.size() == 2) {
            toAdd.push_back(make(type, points[0], points[1]));
        }
        need = tr("Select lines, or two points");
        break;
    case ConstraintType::Coincident:
        if (points.size() == 2 && edges.empty()) {
            toAdd.push_back(make(type, points[0], points[1]));
        } else if (points.size() == 1 && edges.size() == 1) {
            toAdd.push_back(make(ConstraintType::PointOnObject, points[0], edges[0]));
        }
        need = tr("Select two points, or a point and a curve");
        break;
    case ConstraintType::Parallel:
    case ConstraintType::Perpendicular:
    case ConstraintType::Collinear:
    case ConstraintType::Tangent:
    case ConstraintType::Concentric:
        if (edges.size() == 2 && points.empty()) {
            Constraint c = make(type, edges[0], edges[1]);
            if (type == ConstraintType::Tangent) {
                // A line and an arc that meet at the arc's end: tangent at that end.
                const auto& ga = m_sketch.geometry(edges[0].geom);
                const auto& gb = m_sketch.geometry(edges[1].geom);
                const bool lineArc = ga.type == GeomType::Line && gb.type == GeomType::Arc;
                const bool arcLine = ga.type == GeomType::Arc && gb.type == GeomType::Line;
                if (lineArc || arcLine) {
                    const Ref line = lineArc ? edges[0] : edges[1];
                    const Ref arc = lineArc ? edges[1] : edges[0];
                    const auto& gl = m_sketch.geometry(line.geom);
                    for (Role end : {Role::Start, Role::End}) {
                        const Vec2 e = m_sketch.point({arc.geom, end});
                        if (sketch::length(e - gl.a) < 1e-6 || sketch::length(e - gl.b) < 1e-6) {
                            c = make(type, line, {arc.geom, end});
                        }
                    }
                }
            }
            toAdd.push_back(c);
        }
        need = tr("Select two curves");
        break;
    case ConstraintType::Equal:
        for (std::size_t i = 1; i < edges.size(); ++i) {
            toAdd.push_back(make(type, edges[0], edges[i]));
        }
        need = tr("Select two or more lines, or two or more circles/arcs");
        break;
    case ConstraintType::Midpoint:
        if (points.size() == 1 && edges.size() == 1) {
            toAdd.push_back(make(type, points[0], edges[0]));
        }
        need = tr("Select a point and a line");
        break;
    case ConstraintType::Symmetric:
        if (points.size() == 2 && edges.size() == 1) {
            toAdd.push_back(make(type, points[0], points[1], edges[0]));
        }
        need = tr("Select two points and a line of symmetry");
        break;
    case ConstraintType::Fix: {
        std::vector<Ref> all = points;
        for (Ref e : edges) {
            for (Role role : sketch::Sketch::pointRoles(m_sketch.geometry(e.geom).type)) {
                all.push_back({e.geom, role});
            }
        }
        for (Ref r : all) {
            Constraint k = make(type, r);
            const Vec2 at = m_sketch.point(r);
            k.value = at.x;
            k.value2 = at.y;
            toAdd.push_back(k);
        }
        need = tr("Select points or curves");
        break;
    }
    default:
        return;
    }
    if (toAdd.empty()) {
        emit statusChanged(need);
        return;
    }
    pushUndo();
    int added = 0;
    QString problem;
    for (const Constraint& c : toAdd) {
        switch (sketch::addConstraint(m_sketch, c)) {
        case sketch::AddStatus::Added:
            ++added;
            break;
        case sketch::AddStatus::Invalid:
            problem = need;
            break;
        case sketch::AddStatus::Redundant:
            problem = tr("Already constrained that way");
            break;
        case sketch::AddStatus::Conflicting:
            problem = tr("That would conflict with existing constraints");
            break;
        }
    }
    if (added == 0) {
        m_undo.pop_back();
        emit statusChanged(problem);
        return;
    }
    m_selection.clear();
    sketchChanged();
    if (!problem.isEmpty()) {
        emit statusChanged(problem);
    }
}

void SketchEditor::toggleConstruction() {
    bool any = false;
    for (const Item& item : m_selection) {
        if (item.kind == Item::Kind::Edge && !m_sketch.geometry(item.ref.geom).external) {
            if (!any) {
                pushUndo();
                any = true;
            }
            auto& g = m_sketch.geometry(item.ref.geom);
            g.construction = !g.construction;
        }
    }
    if (any) {
        sketchChanged();
    } else {
        emit statusChanged(tr("Select curves to switch between normal and construction"));
    }
}

void SketchEditor::deleteSelection() {
    std::vector<int> geoms;
    std::vector<int> constraints;
    std::vector<std::pair<int, int>> fits; // (spline, fit index)
    for (const Item& item : m_selection) {
        if (item.kind == Item::Kind::Constraint) {
            constraints.push_back(item.constraint);
        } else if (item.kind == Item::Kind::FitPoint) {
            fits.emplace_back(item.ref.geom, item.constraint);
        } else if (item.kind == Item::Kind::Edge ||
                   m_sketch.geometry(item.ref.geom).type == GeomType::Point) {
            geoms.push_back(item.ref.geom);
        }
    }
    if (geoms.empty() && constraints.empty() && fits.empty()) {
        return;
    }
    pushUndo();
    // Fit points come out of their splines, highest index first, while each spline keeps
    // enough points to stay a curve.
    std::sort(fits.begin(), fits.end(), [](const auto& x, const auto& y) { return x.second > y.second; });
    for (const auto& [g, i] : fits) {
        sketch::Geometry& geo = m_sketch.geometry(g);
        if (i < static_cast<int>(geo.fit.size()) && geo.fit.size() > (geo.closed ? 2U : 0U)) {
            geo.fit.erase(geo.fit.begin() + i);
        }
    }
    m_sketch.removeConstraints(constraints);
    m_sketch.removeGeometries(geoms);
    m_selection.clear();
    sketch::solve(m_sketch);
    sketchChanged();
}

// ---------------------------------------------------------------------------
// Display

void SketchEditor::refresh() {
    using viewer::DisplayItem;
    using viewer::DisplayLabel;
    const double px = pixel();
    auto world = [this](Vec2 p) { return m_plane.toWorld(p.x, p.y); };

    std::vector<DisplayItem> items;
    auto pointSelected = [this](Ref r) { return isSelected(Item{Item::Kind::Point, r, -1}); };
    auto pointHovered = [this](Ref r) { return m_hover && *m_hover == Item{Item::Kind::Point, r, -1}; };

    for (int g = 0; g < m_sketch.geometryCount(); ++g) {
        const sketch::Geometry& geo = m_sketch.geometry(g);
        const bool fixed = static_cast<std::size_t>(g) < m_analysis.fullyConstrained.size() &&
                           m_analysis.fullyConstrained[static_cast<std::size_t>(g)];
        const QColor base = geo.external ? kExternal : (fixed ? kFullyConstrained : kUnderConstrained);
        if (geo.type != GeomType::Point) {
            const Item self{Item::Kind::Edge, {g, Role::Edge}, -1};
            DisplayItem edge;
            edge.shape = kernel::makeEdge(m_plane, features::SketchFeature::toPlanarCurve(geo));
            edge.style.color = isSelected(self) ? kSelected
                               : (m_hover && *m_hover == self) ? kHover
                               : geo.construction ? kConstruction
                                                  : base;
            edge.style.dashed = geo.construction;
            edge.style.lineWidth = isSelected(self) || (m_hover && *m_hover == self) ? 3.0 : 2.0;
            items.push_back(edge);
        }
        for (std::size_t i = 0; geo.type == GeomType::Spline && i < geo.fit.size(); ++i) {
            const Item self{Item::Kind::FitPoint, {g, Role::Edge}, static_cast<int>(i)};
            const bool hot = isSelected(self) || (m_hover && *m_hover == self);
            DisplayItem dot;
            dot.shape = kernel::makeVertex(world(geo.fit[i]));
            dot.style.color = hot ? kSelected : base;
            dot.style.pointSize = hot ? 3.5 : 2.0;
            items.push_back(dot);
        }
        for (Role role : sketch::Sketch::pointRoles(geo.type)) {
            if (geo.type == GeomType::Spline && geo.closed && role == Role::End) {
                continue;
            }
            const Ref r{g, role};
            DisplayItem dot;
            dot.shape = kernel::makeVertex(world(m_sketch.point(r)));
            dot.style.color = pointSelected(r) ? kSelected : pointHovered(r) ? kHover : base;
            dot.style.pointSize = pointSelected(r) || pointHovered(r) ? 3.5 : 2.0;
            items.push_back(dot);
        }
    }
    m_viewport->setLayer("sketch", items, {});

    // Labels: dimensions and constraint glyphs.
    m_labels.clear();
    std::vector<DisplayLabel> labels;
    std::map<int, int> glyphsOnGeom;
    std::vector<DisplayItem> dimensionItems;
    const auto& cs = m_sketch.constraints();
    for (std::size_t i = 0; i < cs.size(); ++i) {
        const Constraint& c = cs[i];
        Vec2 at;
        QString text;
        if (sketch::isDimension(c.type)) {
            if (static_cast<int>(i) == m_dimensionEdit) {
                continue; // drawn as its edit box instead
            }
            if (c.group != 0 && std::any_of(cs.begin(), cs.begin() + static_cast<std::ptrdiff_t>(i),
                                            [&](const Constraint& o) { return o.group == c.group; })) {
                continue; // a group shows one dimension
            }
            at = dimensionLabel(c);
            text = dimensionText(c, c.driving ? c.value : sketch::measure(m_sketch, c));
            if (!c.expression.empty()) {
                text = "fx: " + text; // driven by parameters, as Fusion marks them
            }
            if (!c.driving) {
                text = "(" + text + ")";
            }
        } else {
            text = constraintGlyph(c.type);
            if (text.isEmpty()) {
                continue;
            }
            const sketch::Geometry& ga = m_sketch.geometry(c.a.geom);
            Vec2 anchor;
            Vec2 along{1.0, 0.0};
            if (c.type == ConstraintType::Symmetric) {
                anchor = (m_sketch.point(c.a) + m_sketch.point(c.b)) * 0.5;
            } else if (c.a.role == Role::Edge && ga.type == GeomType::Line) {
                anchor = (ga.a + ga.b) * 0.5;
                along = normalised(ga.b - ga.a);
            } else if (c.a.role == Role::Edge) {
                anchor = ga.c + Vec2{0.0, ga.radius()};
            } else {
                anchor = m_sketch.point(c.a);
            }
            const int stack = glyphsOnGeom[c.a.geom]++;
            Vec2 normal{-along.y, along.x};
            at = anchor + normal * (12.0 * px) + along * (stack * 26.0 * px);
        }
        const Item self{Item::Kind::Constraint, {}, static_cast<int>(i)};
        DisplayLabel label;
        label.position = world(at);
        label.text = text;
        label.color = isSelected(self) ? kSelected
                      : (m_hover && *m_hover == self) ? kHover
                      : sketch::isDimension(c.type) ? (c.driving ? QColor(20, 20, 20) : QColor(110, 110, 110))
                                                     : QColor(90, 90, 90);
        labels.push_back(label);
        m_labels.push_back({static_cast<int>(i), at});
        if (sketch::isDimension(c.type)) {
            addDimensionLines(c, at, label.color == QColor(20, 20, 20) ? QColor(90, 90, 90) : label.color,
                              dimensionItems);
        }
    }

    std::vector<DisplayItem> profileItems = std::move(dimensionItems);
    for (const kernel::Profile& p : m_profiles) {
        DisplayItem f;
        f.shape = p.face;
        f.style.shaded = true;
        f.style.transparency = 0.55;
        f.style.color = kProfile;
        profileItems.push_back(f);
    }
    m_viewport->setLayer("sketch-profiles", profileItems, labels);
}

void SketchEditor::refreshPreview() {
    using viewer::DisplayItem;
    std::vector<DisplayItem> items;
    auto add = [&](const kernel::PlanarCurve& c) {
        DisplayItem item;
        item.shape = kernel::makeEdge(m_plane, c);
        item.style.color = kPreview;
        item.style.lineWidth = 1.5;
        item.style.dashed = true;
        items.push_back(item);
    };
    auto line = [&](Vec2 a, Vec2 b) {
        kernel::PlanarCurve c;
        c.kind = kernel::PlanarCurve::Kind::Line;
        c.x0 = a.x;
        c.y0 = a.y;
        c.x1 = b.x;
        c.y1 = b.y;
        add(c);
    };

    Snap s = snap(m_cursor);
    QString hint;
    const double px = pixel();
    std::vector<viewer::DisplayLabel> labels;
    // A value field drawn in the view: typed text, or the live value; the active one in
    // brackets and highlighted.
    auto field = [&](int index, double live, const QString& unit, Vec2 at) {
        if (index >= static_cast<int>(m_fields.size())) {
            return;
        }
        const Field& f = m_fields[static_cast<std::size_t>(index)];
        QString text = f.name + " " + (f.typed ? f.text : formatLength(live)) + unit;
        const bool active = index == m_activeField;
        if (active) {
            text = "[ " + text + " ]";
        }
        viewer::DisplayLabel label;
        label.position = m_plane.toWorld(at.x, at.y);
        label.text = text;
        label.color = active ? kSelected : (f.typed ? QColor(20, 50, 140) : QColor(30, 30, 30));
        labels.push_back(label);
    };
    if (!m_clicks.empty()) {
        const Vec2 a = m_clicks.front().pos;
        switch (m_tool) {
        case Tool::Line: {
            const Vec2 from = m_clicks.back().pos;
            const auto axis = fieldValue(1) ? std::nullopt : inferAxis(from, s.pos, s);
            const Vec2 to = applyTyped(s.pos);
            line(from, to);
            const Vec2 d = to - from;
            const Vec2 n = leftNormal(sketch::length(d) > 0.0 ? d : Vec2{1.0, 0.0});
            field(0, sketch::length(d), " mm", (from + to) * 0.5 + n * (22.0 * px));
            field(1, std::atan2(d.y, d.x) * 180.0 / std::numbers::pi, QString::fromUtf8("\xC2\xB0"),
                  (from + to) * 0.5 - n * (22.0 * px));
            if (axis) {
                hint = *axis == ConstraintType::Horizontal ? "H" : "V";
            }
            break;
        }
        case Tool::Rectangle: {
            const Vec2 b = applyTyped(s.pos);
            line(a, {b.x, a.y});
            line({b.x, a.y}, b);
            line(b, {a.x, b.y});
            line({a.x, b.y}, a);
            const double below = (b.y >= a.y ? -1.0 : 1.0) * 20.0 * px;
            const double beside = (b.x >= a.x ? 1.0 : -1.0) * 55.0 * px;
            field(0, std::abs(b.x - a.x), " mm", {(a.x + b.x) * 0.5, a.y + below});
            field(1, std::abs(b.y - a.y), " mm", {b.x + beside, (a.y + b.y) * 0.5});
            break;
        }
        case Tool::Circle: {
            const Vec2 edge = applyTyped(s.pos);
            kernel::PlanarCurve c;
            c.kind = kernel::PlanarCurve::Kind::Circle;
            c.cx = a.x;
            c.cy = a.y;
            c.r = sketch::length(edge - a);
            add(c);
            field(0, 2.0 * c.r, " mm", a + Vec2{0.0, c.r + 20.0 * px});
            break;
        }
        case Tool::Arc:
            if (m_clicks.size() == 1) {
                line(a, s.pos);
            } else if (const auto centre = circumcentre(a, m_clicks[1].pos, s.pos)) {
                const Vec2 b = m_clicks[1].pos;
                const double ta = std::atan2(a.y - centre->y, a.x - centre->x);
                const double tb = std::atan2(b.y - centre->y, b.x - centre->x);
                const double tm = std::atan2(s.pos.y - centre->y, s.pos.x - centre->x);
                const bool forward = onSweep(tm, ta, tb);
                kernel::PlanarCurve c;
                c.kind = kernel::PlanarCurve::Kind::Arc;
                c.cx = centre->x;
                c.cy = centre->y;
                c.r = sketch::length(a - *centre);
                const Vec2 from = forward ? a : b;
                const Vec2 to = forward ? b : a;
                c.x0 = from.x;
                c.y0 = from.y;
                c.x1 = to.x;
                c.y1 = to.y;
                add(c);
                hint = "R" + formatLength(c.r) + " mm";
            }
            break;
        case Tool::CenterRectangle: {
            const Vec2 b = applyTyped(s.pos);
            const Vec2 c0 = a - (b - a);
            line(c0, {b.x, c0.y});
            line({b.x, c0.y}, b);
            line(b, {c0.x, b.y});
            line({c0.x, b.y}, c0);
            const double below = (b.y >= a.y ? -1.0 : 1.0) * 20.0 * px;
            const double beside = (b.x >= a.x ? 1.0 : -1.0) * 55.0 * px;
            field(0, 2.0 * std::abs(b.x - a.x), " mm", {a.x, c0.y + below});
            field(1, 2.0 * std::abs(b.y - a.y), " mm", {b.x + beside, a.y});
            break;
        }
        case Tool::Polygon: {
            const Vec2 v = applyTyped(s.pos);
            const double r = sketch::length(v - a);
            if (r > 0.0) {
                const auto sides = fieldValue(1) ? std::clamp(static_cast<int>(std::lround(*fieldValue(1))), 3, 64)
                                                 : m_polygonSides;
                const double t0 = std::atan2(v.y - a.y, v.x - a.x);
                for (int i = 0; i < sides; ++i) {
                    const double t1 = t0 + 2.0 * std::numbers::pi * i / sides;
                    const double t2 = t0 + 2.0 * std::numbers::pi * (i + 1) / sides;
                    line(a + Vec2{std::cos(t1), std::sin(t1)} * r, a + Vec2{std::cos(t2), std::sin(t2)} * r);
                }
                field(0, 2.0 * r, " mm", a + Vec2{0.0, r + 20.0 * px});
                field(1, sides, QString(), a - Vec2{0.0, r + 20.0 * px});
            }
            break;
        }
        case Tool::Ellipse:
            if (m_clicks.size() == 1) {
                line(a, s.pos);
                hint = formatLength(sketch::length(s.pos - a)) + " mm";
            } else {
                kernel::PlanarCurve c;
                c.kind = kernel::PlanarCurve::Kind::Ellipse;
                c.cx = a.x;
                c.cy = a.y;
                c.x0 = m_clicks[1].pos.x;
                c.y0 = m_clicks[1].pos.y;
                c.r = ellipseMinor(a, m_clicks[1].pos, s.pos);
                add(c);
                hint = formatLength(c.r) + " mm";
            }
            break;
        case Tool::TwoPointCircle:
        case Tool::ThreePointCircle: {
            std::vector<Vec2> pts;
            for (const Snap& p : m_clicks) {
                pts.push_back(p.pos);
            }
            pts.push_back(s.pos);
            if (const auto circle = circleThrough(pts)) {
                kernel::PlanarCurve c;
                c.kind = kernel::PlanarCurve::Kind::Circle;
                c.cx = circle->first.x;
                c.cy = circle->first.y;
                c.r = circle->second;
                add(c);
                hint = "\u2300" + formatLength(2.0 * c.r) + " mm";
            } else {
                line(a, s.pos);
            }
            break;
        }
        case Tool::CenterArc:
            if (m_clicks.size() == 1) {
                line(a, s.pos);
                hint = "R" + formatLength(sketch::length(s.pos - a)) + " mm";
            } else {
                add(arcCurve(centreArc(a, m_clicks[1].pos, s.pos)));
            }
            break;
        case Tool::TangentArc:
            if (const auto direction = tangentAt(m_clicks.front().point)) {
                if (const auto plan = tangentArc(a, *direction, s.pos)) {
                    add(arcCurve(*plan));
                    hint = "R" + formatLength(sketch::length(plan->a - plan->c)) + " mm";
                } else {
                    line(a, s.pos);
                }
            }
            break;
        case Tool::ThreePointRectangle:
            if (m_clicks.size() == 1) {
                line(a, s.pos);
            } else {
                const Vec2 p1 = m_clicks[1].pos;
                const Vec2 n = leftNormal(p1 - a) * dot(s.pos - a, leftNormal(p1 - a));
                line(a, p1);
                line(p1, p1 + n);
                line(p1 + n, a + n);
                line(a + n, a);
            }
            break;
        case Tool::Offset: {
            const double distance = offsetDistance(m_cursor);
            sketch::Sketch temp = m_sketch;
            const auto created = sketch::offsetChain(temp, m_offsetChain, distance);
            for (int g : created) {
                add(features::SketchFeature::toPlanarCurve(temp.geometry(g)));
            }
            field(0, std::abs(distance), " mm", m_cursor + Vec2{0.0, 18.0 * px});
            break;
        }
        case Tool::Spline: {
            std::vector<Vec2> pts;
            for (const Snap& c : m_clicks) {
                pts.push_back(c.pos);
            }
            const bool closing = m_clicks.size() >= 3 && sketch::length(s.pos - a) < kPointPickPx * px;
            if (!closing) {
                pts.push_back(s.pos);
            }
            kernel::PlanarCurve c;
            c.kind = kernel::PlanarCurve::Kind::Spline;
            c.closed = closing;
            for (const Vec2& q : pts) {
                c.points.push_back({q.x, q.y});
            }
            add(c);
            break;
        }
        case Tool::Slot: {
            if (m_clicks.size() == 1) {
                const Vec2 b = applyTyped(s.pos);
                line(a, b);
                field(0, sketch::length(b - a), " mm", (a + b) * 0.5 + leftNormal(b - a) * (22.0 * px));
                break;
            }
            const Vec2 b = m_clicks[1].pos;
            const auto typedWidth = fieldValue(0);
            const double width =
                typedWidth ? std::abs(*typedWidth) : 2.0 * std::abs(cross(normalised(b - a), s.pos - a));
            if (width > 1e-9) {
                sketch::Sketch temp;
                const sketch::SlotShape slot = sketch::addSlot(temp, a, b, width);
                for (int g : {slot.arcs[0], slot.arcs[1], slot.lines[0], slot.lines[1]}) {
                    add(features::SketchFeature::toPlanarCurve(temp.geometry(g)));
                }
            }
            field(0, width, " mm", b + normalised(b - a) * (width / 2.0 + 30.0 * px));
            break;
        }
        default:
            break;
        }
    }
    // Sketch fillet: the arc it would make, and the radius box at the corner.
    if (m_filletCorner && !m_fields.empty()) {
        const double radius = fieldValue(0) ? std::abs(*fieldValue(0)) : m_filletRadius;
        sketch::Sketch trial = m_sketch;
        if (const auto arc = sketch::filletCorner(trial, m_filletCorner->first, m_filletCorner->second, radius)) {
            add(features::SketchFeature::toPlanarCurve(trial.geometry(*arc)));
        }
        const Vec2 at = m_sketch.point(m_filletCorner->first);
        const Field& f = m_fields.front();
        viewer::DisplayLabel label;
        label.position = m_plane.toWorld(at.x + 26.0 * px, at.y + 18.0 * px);
        label.text = "[ R" + f.text + (f.typed ? "_" : "") + " ]";
        label.color = kSelected;
        labels.push_back(label);
    }
    // Dimensions: the value box of one being placed or edited, or a preview that follows
    // the cursor once something is picked.
    if (editingDimensionValue() && !m_fields.empty()) {
        const Constraint& c = m_dimensionDraft ? *m_dimensionDraft
                                               : m_sketch.constraints()[static_cast<std::size_t>(m_dimensionEdit)];
        const Vec2 at = dimensionLabel(c);
        if (m_dimensionDraft) {
            addDimensionLines(c, at, kSelected, items);
        }
        QString prefix;
        QString suffix;
        if (c.type == ConstraintType::Radius) {
            prefix = "R";
        } else if (c.type == ConstraintType::Diameter) {
            prefix = QString::fromUtf8("\xC3\x98");
        } else if (c.type == ConstraintType::Angle) {
            suffix = QString::fromUtf8("\xC2\xB0");
        }
        const Field& f = m_fields.front();
        viewer::DisplayLabel label;
        label.position = m_plane.toWorld(at.x, at.y);
        label.text = "[ " + prefix + f.text + (f.typed ? "_" : "") + suffix + " ]";
        label.color = kSelected;
        labels.push_back(label);
    } else if (m_tool == Tool::Dimension && m_dimensionFirst) {
        if (const auto c = dimensionFor(m_cursor)) {
            const Vec2 at = dimensionLabel(*c);
            addDimensionLines(*c, at, kPreview, items);
            viewer::DisplayLabel label;
            label.position = m_plane.toWorld(at.x, at.y);
            label.text = dimensionText(*c, c->value);
            label.color = kPreview.darker(140);
            labels.push_back(label);
        }
    }
    if (patterning() && !m_patternObjects.empty()) {
        sketch::Sketch temp = m_sketch;
        for (int g : applyPattern(temp)) {
            add(features::SketchFeature::toPlanarCurve(temp.geometry(g)));
        }
    }
    // Snap marker.
    const bool drawing = m_tool != Tool::Select && m_tool != Tool::Dimension && m_tool != Tool::Fillet &&
                         m_tool != Tool::Mirror && m_tool != Tool::Trim && m_tool != Tool::Extend &&
                         !patterning();
    if (drawing && (s.point.valid() || s.edge.valid())) {
        DisplayItem marker;
        marker.shape = kernel::makeVertex(m_plane.toWorld(s.pos.x, s.pos.y));
        marker.style.color = s.point.valid() ? kSelected : kHover;
        marker.style.pointSize = 4.0;
        items.push_back(marker);
    }
    if (!hint.isEmpty()) {
        viewer::DisplayLabel label;
        label.position = m_plane.toWorld(m_cursor.x + 30.0 * px, m_cursor.y - 18.0 * px);
        label.text = hint;
        label.color = kPreview.darker(140);
        labels.push_back(label);
    }
    m_viewport->setLayer("sketch-preview", items, labels);
}

} // namespace fission::ui
