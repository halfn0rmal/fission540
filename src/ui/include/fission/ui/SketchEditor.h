#pragma once

#include "fission/core/Expression.h"
#include "fission/kernel/Planar.h"
#include "fission/sketch/Sketch.h"
#include "fission/sketch/Solver.h"

#include <QColor>
#include <QObject>
#include <QPointF>
#include <QString>

#include <optional>
#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;
class QWidget;

namespace fission::viewer {
class OcctViewport;
struct DisplayItem;
}

namespace fission::ui {

class FeaturePanel;

// Interactive editing of one sketch in the viewport: drawing tools with snapping and
// automatic constraints, constraints and dimensions on the selection, dragging, undo.
// Works on its own copy; the owner reads sketch() back when the user finishes.
class SketchEditor : public QObject {
    Q_OBJECT

public:
    enum class Tool {
        Select,
        Line,
        Rectangle,
        Circle,
        Arc,
        Point,
        Dimension,
        Trim,
        Extend,
        Project,
        CenterRectangle,
        Polygon,
        Slot,
        Fillet,
        Mirror,
        Spline,
        Offset,
        CenterArc,
        TangentArc,
        ThreePointRectangle,
        Ellipse,
        TwoPointCircle,
        ThreePointCircle,
        RectangularPattern,
        CircularPattern,
    };

    SketchEditor(viewer::OcctViewport* viewport, QWidget* dialogParent, kernel::Plane plane,
                 sketch::Sketch sketch);
    ~SketchEditor() override;

    [[nodiscard]] const sketch::Sketch& sketch() const { return m_sketch; }
    [[nodiscard]] Tool tool() const { return m_tool; }
    [[nodiscard]] bool hasSelection() const { return !m_selection.empty(); }
    // What Project can pick from: the model, and other sketches' curves.
    void setProjectionSources(std::vector<kernel::Shape> sources) { m_projectionSources = std::move(sources); }

    void setTool(Tool tool);
    // Where typed expressions find user parameters' values.
    void setParameterLookup(core::ValueLookup lookup) { m_lookup = std::move(lookup); }
    // Applies a geometric constraint to the current selection.
    void applyConstraint(sketch::ConstraintType type);
    void toggleConstruction();
    void deleteSelection();
    void undo();
    void redo();
    // Esc: abandons the operation in progress, then the tool.
    void cancel();

protected:
    // Typed values while drawing (digits, Tab, Enter) arrive as viewport key presses.
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void statusChanged(const QString& text);
    void toolChanged(fission::ui::SketchEditor::Tool tool);
    // Right-click with nothing in progress: the owner shows the sketch menu.
    void contextMenuRequested();

private:
    // Something under the cursor: a curve, a point of a geometry, or a constraint label.
    struct Item {
        enum class Kind {
            Edge,
            Point,
            Constraint,
            FitPoint, // a spline's fit point: ref is the spline, `constraint` the fit index
        };
        Kind kind = Kind::Edge;
        sketch::Ref ref;
        int constraint = -1;
        friend bool operator==(const Item&, const Item&) = default;
    };

    // Where a drawing click lands: a free position, an existing point, or onto a curve.
    struct Snap {
        sketch::Vec2 pos;
        sketch::Ref point;
        sketch::Ref edge;
    };

    struct Label {
        int constraint = -1;
        sketch::Vec2 pos;
    };

    void onPressed(QPointF uv, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
    void onMoved(QPointF uv, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers);
    void onReleased(QPointF uv, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
    void onDoubleClicked(QPointF uv);
    // Spline tool: makes the spline from the clicked points (closing it on the first).
    void finishSpline(bool closed);

    void selectPress(sketch::Vec2 p, Qt::KeyboardModifiers modifiers);
    void dragTo(sketch::Vec2 p);
    // `typed`: placed with Enter from the value fields rather than by a click, so no snapping.
    void drawClick(sketch::Vec2 p, bool typed = false);

    // Value fields shown while drawing: rectangle width/height, line length/angle, circle
    // diameter. A field the user typed into overrides the mouse and becomes a dimension.
    struct Field {
        QString name;
        QString text;
        bool typed = false;
    };
    void resetFields();
    bool handleKey(int key, const QString& text);
    [[nodiscard]] std::optional<double> fieldValue(int index) const;
    [[nodiscard]] bool anyTyped() const;
    // The point the active drawing tool would place, given the cursor and typed values.
    [[nodiscard]] sketch::Vec2 applyTyped(sketch::Vec2 cursor) const;
    void addTypedDimension(sketch::ConstraintType type, sketch::Ref a, double value);
    // Dimension tool, as in Fusion: pick one or two items, move the cursor to place the
    // dimension, click, then type its value in the box that opens there.
    void dimensionClick(sketch::Vec2 p);
    // The dimension the picked items give with its label at `cursor`, if any.
    [[nodiscard]] std::optional<sketch::Constraint> dimensionFor(sketch::Vec2 cursor) const;
    void placeDimension(sketch::Vec2 p);
    void startEditDimension(int constraint);
    void commitDimension();
    void clearDimensionState();
    [[nodiscard]] bool editingDimensionValue() const { return m_dimensionDraft || m_dimensionEdit >= 0; }
    [[nodiscard]] QString dimensionHint() const;
    // Where a dimension's label sits: its default spot plus the user's offset.
    [[nodiscard]] sketch::Vec2 dimensionAnchor(const sketch::Constraint& c) const;
    [[nodiscard]] sketch::Vec2 dimensionLabel(const sketch::Constraint& c) const;
    // Extension lines, dimension line and arrowheads for a dimension labelled at `label`.
    void addDimensionLines(const sketch::Constraint& c, sketch::Vec2 label, const QColor& color,
                           std::vector<viewer::DisplayItem>& items) const;
    void modifyClick(sketch::Vec2 p); // trim / extend
    void projectClick(sketch::Vec2 p);
    // Sketch fillet: click a corner, type the radius in the box there, Enter.
    void filletClick(sketch::Vec2 p);
    void commitFillet();
    // Mirror: pick curves (or select them first), then the mirror line.
    void mirrorClick(sketch::Vec2 p);
    [[nodiscard]] QString mirrorHint() const;
    // Rectangular / Circular Pattern: a panel of counts and spacing; clicks pick the curves
    // (and, circular, a point to turn about).
    void openPatternPanel();
    void closePatternPanel();
    void patternClick(sketch::Vec2 p);
    void readPatternPanel();
    // Patterns the picked curves in `sketch` as the panel says; returns the copies.
    std::vector<int> applyPattern(sketch::Sketch& sketch) const;
    [[nodiscard]] QString patternHint() const;
    [[nodiscard]] bool patterning() const {
        return m_tool == Tool::RectangularPattern || m_tool == Tool::CircularPattern;
    }
    // A value box in the view (dimension value or fillet radius) is taking key presses.
    [[nodiscard]] bool valueBoxActive() const { return editingDimensionValue() || m_filletCorner.has_value(); }
    // The nearest curve (not a point) within picking distance.
    [[nodiscard]] std::optional<int> edgeAt(sketch::Vec2 p) const;

    [[nodiscard]] std::optional<Item> hitTest(sketch::Vec2 p) const;
    [[nodiscard]] Snap snap(sketch::Vec2 p) const;
    [[nodiscard]] double pixel() const;

    // Adds a constraint the user did not ask for explicitly; silently skipped if it
    // would be redundant or conflict.
    void tryConstrain(const sketch::Constraint& c);
    void constrainToSnap(sketch::Ref newPoint, const Snap& s);
    // Snaps a line end to horizontal/vertical from `from` when close; returns the type.
    std::optional<sketch::ConstraintType> inferAxis(sketch::Vec2 from, sketch::Vec2& to, const Snap& s) const;

    void pushUndo();
    void sketchChanged();
    void refresh();
    void refreshPreview();
    void updateStatus();
    [[nodiscard]] bool isSelected(const Item& item) const;

    viewer::OcctViewport* m_viewport;
    QWidget* m_dialogParent;
    kernel::Plane m_plane;
    sketch::Sketch m_sketch;
    sketch::Analysis m_analysis;
    std::vector<kernel::Profile> m_profiles;
    std::vector<kernel::Shape> m_projectionSources;

    Tool m_tool = Tool::Select;
    std::vector<Snap> m_clicks; // points placed so far by the active drawing tool
    std::vector<Field> m_fields;
    int m_activeField = 0;
    std::optional<Item> m_dimensionFirst;
    std::optional<Item> m_dimensionSecond;
    std::optional<sketch::Constraint> m_dimensionDraft; // placed, waiting for its value
    int m_dimensionEdit = -1;                           // an existing dimension being retyped
    sketch::Vec2 m_cursor;
    std::optional<Item> m_hover;
    std::vector<Item> m_selection;
    std::vector<Label> m_labels;

    // Dragging in the select tool.
    std::optional<Item> m_dragItem;
    sketch::Vec2 m_dragStart;
    sketch::Sketch m_dragBase;
    bool m_dragging = false;
    bool m_leftDown = false;

    // Compound shapes and modify tools.
    int m_polygonSides = 6;
    std::optional<double> m_slotLength; // typed before the slot's second centre was placed
    std::vector<int> m_offsetChain;     // Offset: the picked chain of curves
    core::ValueLookup m_lookup;
    // The typed text of a field when it is an expression (not a plain number), else empty.
    [[nodiscard]] std::string fieldExpression(int index) const;
    // Offset: how far the cursor (or the typed value) puts the copy, signed by side.
    [[nodiscard]] double offsetDistance(sketch::Vec2 cursor) const;
    // Tangent Arc: the direction leaving a line or arc at one of its ends.
    [[nodiscard]] std::optional<sketch::Vec2> tangentAt(sketch::Ref end) const;
    double m_filletRadius = 2.0;        // remembered between fillets, as in Fusion
    std::optional<std::pair<sketch::Ref, sketch::Ref>> m_filletCorner;
    std::vector<int> m_mirrorObjects;
    bool m_mirrorPickLine = false;
    struct PatternSettings {
        int count = 3;
        double distance = 10.0;
        int direction = 0; // 0: along X (then Y), 1: along Y (then X)
        int count2 = 1;
        double distance2 = 10.0;
        int ringCount = 6;
        double angle = 360.0; // degrees
    };
    PatternSettings m_pattern; // remembered between patterns
    std::vector<int> m_patternObjects;
    sketch::Ref m_patternCentre{0, sketch::Role::Start}; // the sketch origin by default
    FeaturePanel* m_patternPanel = nullptr;
    QLabel* m_patternObjectsLabel = nullptr;
    QLabel* m_patternCentreLabel = nullptr;
    std::vector<QSpinBox*> m_patternCounts;
    std::vector<QDoubleSpinBox*> m_patternValues;
    QComboBox* m_patternDirection = nullptr;

    std::vector<sketch::Sketch> m_undo;
    std::vector<sketch::Sketch> m_redo;
};

} // namespace fission::ui
