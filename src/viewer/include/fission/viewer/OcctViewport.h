#pragma once

#include "fission/kernel/Planar.h"
#include "fission/kernel/Shape.h"

#include <AIS_InteractiveContext.hxx>
#include <AIS_Shape.hxx>
#include <AIS_ViewController.hxx>
#include <Graphic3d_ClipPlane.hxx>
#include <V3d_View.hxx>
#include <V3d_Viewer.hxx>

#include <QColor>
#include <QPoint>
#include <QString>
#include <QWidget>

#include <map>
#include <optional>
#include <vector>

namespace fission::viewer {

struct DisplayStyle {
    QColor color{90, 90, 90};
    double lineWidth = 1.5;
    bool dashed = false;
    // Faces are drawn shaded; edges and vertices as lines and dots.
    bool shaded = false;
    double transparency = 0.0;
    double pointSize = 2.5;
    // Drawn over the model so it is never hidden (sketches, previews of selections).
    bool onTop = true;
    // Can be found by pickAt(); `tag` identifies it within its layer.
    bool pickable = false;
    // Pick individual faces rather than the whole shape (Pick::face is set).
    bool pickFaces = false;
    int tag = -1;
    // Shaded items: draw the face boundaries (edges) too.
    bool edges = true;
};

struct DisplayItem {
    kernel::Shape shape;
    DisplayStyle style;
};

struct DisplayLabel {
    kernel::Point3 position;
    QString text;
    QColor color{30, 30, 30};
};

struct Pick {
    QString layer;
    int tag = -1;
    kernel::Shape face; // the face under the cursor, for items picked by face
    kernel::Shape edge; // or the edge, when edges are pickable
    std::optional<kernel::Point3> point; // where the pick ray met it
};

// 3D viewport backed by an OCCT V3d view rendered into this widget's native X11 window.
//
// Navigation follows Fusion 360 defaults:
//   middle drag         pan
//   right drag          orbit (a right click without dragging is still a click)
//   shift + middle drag orbit
//   wheel               zoom at cursor
//   double-click wheel  fit
// Orbits pivot on the model point under the cursor where the drag starts.
//   left click          select / ViewCube
//
// Content is grouped in named layers ("body", "sketch", "preview", ...) that are
// replaced wholesale. While plane input is on (sketching), left and right mouse events
// are reported in the plane's (u, v) coordinates instead of selecting.
class OcctViewport : public QWidget, protected AIS_ViewController {
    Q_OBJECT

public:
    explicit OcctViewport(QWidget* parent = nullptr);
    ~OcctViewport() override;

    // Fusion's Display Settings > Visual Style.
    enum class VisualStyle {
        ShadedWithEdges,
        Shaded,
        Wireframe,
    };
    // What a left drag does (the navigation bar's tools); None: select as usual.
    enum class NavMode {
        None,
        Orbit,
        Pan,
        Zoom,
        LookAt, // the next click on a face looks straight at it
    };

    // Replaces the displayed body (layer "body"); its faces can be made pickable.
    void setBody(const kernel::Shape& body, bool pickFaces = false);
    void setVisualStyle(VisualStyle style);
    // Appearances: solids of the body drawn in their own colour (and metallic sheen).
    struct BodyLook {
        kernel::Shape solid;
        QColor color;
        bool metal = false;
    };
    void setBodyLooks(std::vector<BodyLook> looks);
    [[nodiscard]] VisualStyle visualStyle() const { return m_visualStyle; }
    void setNavMode(NavMode mode);
    [[nodiscard]] NavMode navMode() const { return m_navMode; }
    // Fusion's Section Analysis: cuts the bodies away on the normal's side of the plane,
    // capping the cut faces. Nothing: no section.
    void setSection(const std::optional<kernel::Plane>& plane);
    [[nodiscard]] bool hasSection() const { return !m_section.IsNull(); }
    void setOrthographic(bool orthographic);
    [[nodiscard]] bool isOrthographic() const;
    // Looks straight at the face of the body under a widget position. False if none.
    bool lookAtFaceAt(const QPoint& pos);
    void fitAll();
    // Isometric view of everything.
    void homeView();

    void setLayer(const QString& layer, const std::vector<DisplayItem>& items,
                  const std::vector<DisplayLabel>& labels = {});
    void clearLayer(const QString& layer);

    // The pickable item under a widget position, if any.
    std::optional<Pick> pickAt(const QPoint& pos);

    // Looks straight at the plane (orthographic) and reports mouse input on it.
    void beginPlaneInput(const kernel::Plane& plane);
    void endPlaneInput();
    [[nodiscard]] bool planeInputActive() const { return m_plane.has_value(); }
    // Model length of one screen pixel on the input plane.
    [[nodiscard]] double planePixelSize() const;
    // (u, v) on the input plane under a widget position.
    std::optional<QPointF> toPlane(const QPoint& pos) const;
    // Model length of one screen pixel (at the view's focus).
    [[nodiscard]] double pixelSize() const;
    // Where a model point appears in the widget.
    [[nodiscard]] QPoint toWidget(const kernel::Point3& point) const;

    QPaintEngine* paintEngine() const override { return nullptr; }

signals:
    // Plane input. Buttons: left or right.
    void planePressed(QPointF uv, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
    void planeMoved(QPointF uv, Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers);
    void planeReleased(QPointF uv, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
    void planeDoubleClicked(QPointF uv);
    // A left click (press and release without dragging) outside plane input.
    void clicked(QPoint pos, Qt::KeyboardModifiers modifiers);
    // A right click (press and release without dragging; a right-drag orbits). In plane
    // input it is then also reported as planePressed/planeReleased with Qt::RightButton.
    void rightClicked(QPoint pos, Qt::KeyboardModifiers modifiers);
    // The navigation mode ended by itself (Look At after its click).
    void navModeChanged(fission::viewer::OcctViewport::NavMode mode);

protected:
    void showEvent(QShowEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

    void handleViewRedraw(const Handle(AIS_InteractiveContext)& context,
                          const Handle(V3d_View)& view) override;
    void OnSelectionChanged(const Handle(AIS_InteractiveContext)& context,
                            const Handle(V3d_View)& view) override;

private:
    void initViewer();
    void configureMouseGestures();
    void forwardButtons(QMouseEvent* event);
    bool PickPoint(gp_Pnt& thePnt, const Handle(AIS_InteractiveContext)& theCtx, const Handle(V3d_View)& theView,
                   const Graphic3d_Vec2i& theCursor, bool theToStickToPickRay) override;
    [[nodiscard]] Qt::MouseButtons navigationButtons(Qt::MouseButtons buttons) const;
    Graphic3d_Vec2i toPixels(const QPointF& pos) const;
    void removeLayer(const QString& layer);
    void updateGrid();

    Handle(V3d_Viewer) m_viewer;
    Handle(V3d_View) m_view;
    Handle(AIS_InteractiveContext) m_context;

    struct PendingLayer {
        std::vector<DisplayItem> items;
        std::vector<DisplayLabel> labels;
    };
    std::map<QString, std::vector<Handle(AIS_InteractiveObject)>> m_layers;
    std::map<const AIS_InteractiveObject*, Pick> m_tags;
    std::map<QString, PendingLayer> m_pending; // set before the view existed

    std::optional<kernel::Plane> m_plane;
    kernel::Shape m_bodyShape;
    Handle(Graphic3d_ClipPlane) m_section;
    std::vector<BodyLook> m_bodyLooks;
    bool m_bodyPickFaces = false;
    VisualStyle m_visualStyle = VisualStyle::ShadedWithEdges;
    NavMode m_navMode = NavMode::None;
    Graphic3d_Camera::Projection m_savedProjection = Graphic3d_Camera::Projection_Perspective;
    double m_gridStep = 0.0;
    QPoint m_pressPos;
    bool m_leftDown = false;
    // Right button: a drag orbits, a click (under kClickSlop px of movement) is a click.
    QPoint m_rightPressPos;
    bool m_rightDown = false;
    bool m_rightDragging = false;
};

} // namespace fission::viewer
