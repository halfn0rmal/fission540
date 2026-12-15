#include "fission/viewer/OcctViewport.h"

#include "fission/kernel/occt/Native.h"

#include <AIS_TextLabel.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopExp.hxx>
#include <Prs3d_ShadingAspect.hxx>
#include <AIS_ColoredDrawer.hxx>
#include <AIS_ColoredShape.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>
#include <Aspect_Grid.hxx>
#include <AIS_ViewCube.hxx>
#include <V3d_AmbientLight.hxx>
#include <V3d_DirectionalLight.hxx>
#include <Aspect_DisplayConnection.hxx>
#include <Font_FontMgr.hxx>
#include <Graphic3d_TransformPers.hxx>
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <gp_Lin.hxx>
#include <gp_Pln.hxx>
#include <OpenGl_GraphicDriver.hxx>
#include <Prs3d_Drawer.hxx>
#include <Prs3d_LineAspect.hxx>
#include <Prs3d_PointAspect.hxx>
#include <Quantity_Color.hxx>
#include <StdSelect_BRepOwner.hxx>
#include <StdSelect_ViewerSelector3d.hxx>
#include <TCollection_ExtendedString.hxx>
#include <Xw_Window.hxx>

#include <QFont>
#include <QFontInfo>
#include <QMouseEvent>
#include <QWheelEvent>

#include <cmath>
#include <numbers>
#include <utility>

namespace fission::viewer {
namespace {

// OCCT resolves the generic families through its own alias lists (DejaVu and
// the like), which match nothing on systems without those fonts, leaving the
// ViewCube unlabelled. Add whatever fontconfig picks for each family, via Qt.
void registerSystemFontAliases() {
    static const bool done = [] {
        const Handle(Font_FontMgr) fonts = Font_FontMgr::GetInstance();
        for (const auto& [alias, hint] : {std::pair{"sans-serif", QFont::SansSerif},
                                          std::pair{"serif", QFont::Serif},
                                          std::pair{"monospace", QFont::Monospace}}) {
            QFont font(QString::fromLatin1(alias));
            font.setStyleHint(hint);
            const QByteArray family = QFontInfo(font).family().toUtf8();
            if (!family.isEmpty()) {
                fonts->AddFontAlias(alias, TCollection_AsciiString(family.constData()));
            }
        }
        return true;
    }();
    (void)done;
}

Aspect_VKeyMouse toOcctButtons(Qt::MouseButtons buttons) {
    Aspect_VKeyMouse result = Aspect_VKeyMouse_NONE;
    if (buttons & Qt::LeftButton) {
        result |= Aspect_VKeyMouse_LeftButton;
    }
    if (buttons & Qt::MiddleButton) {
        result |= Aspect_VKeyMouse_MiddleButton;
    }
    if (buttons & Qt::RightButton) {
        result |= Aspect_VKeyMouse_RightButton;
    }
    return result;
}

Aspect_VKeyFlags toOcctModifiers(Qt::KeyboardModifiers modifiers) {
    Aspect_VKeyFlags result = Aspect_VKeyFlags_NONE;
    if (modifiers & Qt::ShiftModifier) {
        result |= Aspect_VKeyFlags_SHIFT;
    }
    if (modifiers & Qt::ControlModifier) {
        result |= Aspect_VKeyFlags_CTRL;
    }
    if (modifiers & Qt::AltModifier) {
        result |= Aspect_VKeyFlags_ALT;
    }
    return result;
}

Quantity_Color toColor(const QColor& c) { return {c.redF(), c.greenF(), c.blueF(), Quantity_TOC_sRGB}; }

gp_Pnt toPnt(const kernel::Point3& p) { return {p.x, p.y, p.z}; }

} // namespace

OcctViewport::OcctViewport(QWidget* parent) : QWidget(parent) {
    // OCCT draws directly into the native window; Qt must not paint over it.
    setAttribute(Qt::WA_NativeWindow);
    setAttribute(Qt::WA_PaintOnScreen);
    setAttribute(Qt::WA_NoSystemBackground);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(200, 200);
    configureMouseGestures();
}

OcctViewport::~OcctViewport() = default;

void OcctViewport::configureMouseGestures() {
    myMouseGestureMap.Clear();
    myMouseGestureMap.Bind(Aspect_VKeyMouse_MiddleButton, AIS_MouseGesture_Pan);
    // Cast first: OR-ing two different enum types is deprecated in C++20.
    const unsigned int shiftMiddle = static_cast<unsigned int>(Aspect_VKeyMouse_MiddleButton) |
                                     static_cast<unsigned int>(Aspect_VKeyFlags_SHIFT);
    myMouseGestureMap.Bind(shiftMiddle, AIS_MouseGesture_RotateOrbit);
    // Right-drag orbits too. The right button only reaches OCCT once it has moved past
    // kClickSlop, so a plain right click stays a click.
    myMouseGestureMap.Bind(Aspect_VKeyMouse_RightButton, AIS_MouseGesture_RotateOrbit);
    SetAllowRotation(true);
    // As in Fusion: orbit around the model point under the cursor where the drag started
    // (see PickPoint), or the middle of the model when starting over empty space.
    SetRotationMode(AIS_RotationMode_PickLast);
    SetShowRotateCenter(true);
}

void OcctViewport::initViewer() {
    if (!m_view.IsNull()) {
        return;
    }

    registerSystemFontAliases();
    Handle(Aspect_DisplayConnection) display = new Aspect_DisplayConnection();
    Handle(OpenGl_GraphicDriver) driver = new OpenGl_GraphicDriver(display, false);

    m_viewer = new V3d_Viewer(driver);
    // Fusion-like studio lighting: soft ambient fill plus a key light that follows the
    // camera (faces turned towards you are brightest) and a weaker fixed light from above.
    Handle(V3d_AmbientLight) ambient = new V3d_AmbientLight(Quantity_NOC_WHITE);
    ambient->SetIntensity(0.34f);
    Handle(V3d_DirectionalLight) key = new V3d_DirectionalLight(V3d_Zneg, Quantity_NOC_WHITE, true);
    key->SetDirection(gp_Dir(-0.3, 0.45, -1.0));
    key->SetIntensity(0.62f);
    Handle(V3d_DirectionalLight) top = new V3d_DirectionalLight(V3d_Zneg, Quantity_NOC_WHITE, false);
    top->SetIntensity(0.18f);
    m_viewer->AddLight(ambient);
    m_viewer->AddLight(key);
    m_viewer->AddLight(top);
    m_viewer->SetLightOn();

    m_context = new AIS_InteractiveContext(m_viewer);
    m_context->SetDisplayMode(AIS_Shaded, false);
    m_context->DefaultDrawer()->SetFaceBoundaryDraw(true);
    // Finer tessellation than OCCT's default, so fillets and holes look round.
    m_context->DefaultDrawer()->SetDeviationCoefficient(0.0004);
    m_context->DefaultDrawer()->SetDeviationAngle(4.0 * std::numbers::pi / 180.0);

    m_view = m_viewer->CreateView();
    Handle(Xw_Window) window = new Xw_Window(display, static_cast<Aspect_Drawable>(winId()));
    m_view->SetWindow(window);
    if (!window->IsMapped()) {
        window->Map();
    }

    m_view->SetBgGradientColors(Quantity_Color(0.62, 0.64, 0.67, Quantity_TOC_sRGB),
                                Quantity_Color(0.45, 0.47, 0.50, Quantity_TOC_sRGB),
                                Aspect_GradientFillMethod_Vertical, false);
    // Antialiased edges and per-pixel lighting.
    m_view->ChangeRenderingParams().NbMsaaSamples = 4;
    m_view->SetShadingModel(Graphic3d_TypeOfShadingModel_Phong);
    m_view->SetProj(V3d_XposYnegZpos);
    m_view->Camera()->SetProjectionType(Graphic3d_Camera::Projection_Perspective);
    m_view->SetSize(250.0);

    Handle(AIS_ViewCube) cube = new AIS_ViewCube();
    cube->SetSize(55.0);
    cube->SetFontHeight(11.0);
    // A light cube with soft grey labels and no axis triad, closer to Fusion's.
    cube->SetDrawAxes(false);
    cube->SetBoxColor(Quantity_Color(0.94, 0.95, 0.96, Quantity_TOC_sRGB));
    cube->SetTextColor(Quantity_Color(0.30, 0.32, 0.35, Quantity_TOC_sRGB));
    cube->SetInnerColor(Quantity_Color(0.75, 0.77, 0.80, Quantity_TOC_sRGB));
    cube->SetBoxFacetExtension(cube->Size() * 0.12);
    cube->SetRoundRadius(0.1);
    cube->SetTransformPersistence(new Graphic3d_TransformPers(
        Graphic3d_TMF_TriedronPers, Aspect_TOTP_RIGHT_UPPER, Graphic3d_Vec2i(85, 85)));
    m_context->Display(cube, false);

    m_view->MustBeResized();

    auto pending = std::move(m_pending);
    m_pending.clear();
    for (auto& [name, layer] : pending) {
        setLayer(name, layer.items, layer.labels);
    }
}

void OcctViewport::setBody(const kernel::Shape& body, bool pickFaces) {
    m_bodyShape = body;
    m_bodyPickFaces = pickFaces;
    if (body.isNull()) {
        clearLayer("body");
        return;
    }
    DisplayItem item;
    item.shape = body;
    item.style.shaded = m_visualStyle != VisualStyle::Wireframe;
    item.style.edges = m_visualStyle == VisualStyle::ShadedWithEdges;
    item.style.onTop = false;
    item.style.color = m_visualStyle == VisualStyle::Wireframe ? QColor(60, 64, 70) : QColor(196, 201, 208);
    item.style.lineWidth = 1.2;
    item.style.pickable = pickFaces;
    item.style.pickFaces = pickFaces;
    setLayer("body", {item});
}

void OcctViewport::setSection(const std::optional<kernel::Plane>& plane) {
    if (!plane) {
        m_section.Nullify();
    } else {
        const gp_Dir n(plane->normal.x, plane->normal.y, plane->normal.z);
        // OCCT keeps the side the plane's normal points to; keep the side away from it.
        m_section = new Graphic3d_ClipPlane(gp_Pln(toPnt(plane->origin), n.Reversed()));
        m_section->SetCapping(true);
        m_section->SetUseObjectMaterial(true);
        m_section->SetCappingHatch(Aspect_HS_DIAGONAL_45);
        m_section->SetCappingHatchOn();
    }
    setBody(m_bodyShape, m_bodyPickFaces);
}

void OcctViewport::setBodyLooks(std::vector<BodyLook> looks) { m_bodyLooks = std::move(looks); }

void OcctViewport::setVisualStyle(VisualStyle style) {
    if (style == m_visualStyle) {
        return;
    }
    m_visualStyle = style;
    setBody(m_bodyShape, m_bodyPickFaces);
}

void OcctViewport::setNavMode(NavMode mode) {
    m_navMode = mode;
    configureMouseGestures();
    switch (mode) {
    case NavMode::Orbit:
        myMouseGestureMap.Bind(Aspect_VKeyMouse_LeftButton, AIS_MouseGesture_RotateOrbit);
        break;
    case NavMode::Pan:
        myMouseGestureMap.Bind(Aspect_VKeyMouse_LeftButton, AIS_MouseGesture_Pan);
        break;
    case NavMode::Zoom:
        myMouseGestureMap.Bind(Aspect_VKeyMouse_LeftButton, AIS_MouseGesture_Zoom);
        break;
    case NavMode::None:
    case NavMode::LookAt:
        break;
    }
    setCursor(mode == NavMode::None ? Qt::ArrowCursor : mode == NavMode::LookAt ? Qt::PointingHandCursor : Qt::SizeAllCursor);
}

void OcctViewport::setOrthographic(bool orthographic) {
    if (m_view.IsNull()) {
        return;
    }
    const auto projection = orthographic ? Graphic3d_Camera::Projection_Orthographic : Graphic3d_Camera::Projection_Perspective;
    if (m_plane) {
        m_savedProjection = projection; // sketching stays orthographic; applied when it ends
        return;
    }
    m_view->Camera()->SetProjectionType(projection);
    m_view->Redraw();
    update();
}

bool OcctViewport::isOrthographic() const {
    if (m_plane) {
        return m_savedProjection == Graphic3d_Camera::Projection_Orthographic;
    }
    return !m_view.IsNull() && m_view->Camera()->ProjectionType() == Graphic3d_Camera::Projection_Orthographic;
}

bool OcctViewport::lookAtFaceAt(const QPoint& pos) {
    if (m_view.IsNull() || m_bodyShape.isNull()) {
        return false;
    }
    const Graphic3d_Vec2i px = toPixels(QPointF(pos));
    double x = 0, y = 0, z = 0, dx = 0, dy = 0, dz = 0;
    m_view->ConvertWithProj(px.x(), px.y(), x, y, z, dx, dy, dz);
    const gp_Lin ray(gp_Pnt(x, y, z), gp_Dir(dx, dy, dz));
    IntCurvesFace_ShapeIntersector hits;
    hits.Load(kernel::occt::native(m_bodyShape), 1e-6);
    hits.Perform(ray, -1e12, 1e12);
    if (!hits.IsDone() || hits.NbPnt() == 0) {
        return false;
    }
    // The hit nearest the eye: the smallest parameter along the ray (which points away).
    int best = 1;
    for (int i = 2; i <= hits.NbPnt(); ++i) {
        if (hits.WParameter(i) < hits.WParameter(best)) {
            best = i;
        }
    }
    const TopoDS_Face& face = hits.Face(best);
    BRepAdaptor_Surface surface(face);
    gp_Pnt p;
    gp_Vec du;
    gp_Vec dv;
    surface.D1(hits.UParameter(best), hits.VParameter(best), p, du, dv);
    gp_Vec n = du.Crossed(dv);
    if (n.Magnitude() < 1e-12) {
        return false;
    }
    if (face.Orientation() == TopAbs_REVERSED) {
        n.Reverse();
    }
    // Face the side the camera is on.
    if (n.Dot(gp_Vec(dx, dy, dz)) > 0.0) {
        n.Reverse();
    }
    n.Normalize();
    m_view->SetProj(n.X(), n.Y(), n.Z());
    if (std::abs(n.Z()) > 0.99) {
        m_view->SetUp(0.0, 1.0, 0.0);
    } else {
        m_view->SetUp(0.0, 0.0, 1.0);
    }
    Bnd_Box box;
    BRepBndLib::Add(face, box);
    m_view->FitAll(box, 0.15);
    update();
    return true;
}

void OcctViewport::removeLayer(const QString& layer) {
    const auto it = m_layers.find(layer);
    if (it == m_layers.end()) {
        return;
    }
    for (const auto& obj : it->second) {
        m_tags.erase(obj.get());
        m_context->Remove(obj, false);
    }
    m_layers.erase(it);
}

void OcctViewport::clearLayer(const QString& layer) {
    if (m_context.IsNull()) {
        m_pending.erase(layer);
        return;
    }
    removeLayer(layer);
    m_context->UpdateCurrentViewer();
    update();
}

void OcctViewport::setLayer(const QString& layer, const std::vector<DisplayItem>& items,
                            const std::vector<DisplayLabel>& labels) {
    if (m_context.IsNull()) {
        m_pending[layer] = {items, labels};
        return;
    }
    removeLayer(layer);
    auto& objects = m_layers[layer];

    for (const DisplayItem& item : items) {
        if (item.shape.isNull()) {
            continue;
        }
        const DisplayStyle& st = item.style;
        // The body can have solids in their own appearance.
        Handle(AIS_Shape) obj = layer == "body" ? Handle(AIS_Shape)(new AIS_ColoredShape(kernel::occt::native(item.shape)))
                                                : new AIS_Shape(kernel::occt::native(item.shape));
        const Quantity_Color color = toColor(st.color);
        obj->SetColor(color);
        obj->SetWidth(st.lineWidth);
        const Handle(Prs3d_Drawer)& drawer = obj->Attributes();
        if (st.dashed) {
            for (const Handle(Prs3d_LineAspect)& aspect :
                 {drawer->WireAspect(), drawer->LineAspect(), drawer->FreeBoundaryAspect(),
                  drawer->UnFreeBoundaryAspect()}) {
                if (!aspect.IsNull()) {
                    aspect->SetTypeOfLine(Aspect_TOL_DASH);
                }
            }
        }
        drawer->SetPointAspect(new Prs3d_PointAspect(Aspect_TOM_BALL, color, st.pointSize));
        if (st.shaded && st.transparency > 0.0) {
            drawer->SetFaceBoundaryDraw(false);
            obj->SetTransparency(st.transparency);
        } else if (st.shaded) {
            // Solid bodies: a satin finish with crisp dark edges, as in Fusion.
            Graphic3d_MaterialAspect material(Graphic3d_NameOfMaterial_UserDefined);
            material.SetMaterialType(Graphic3d_MATERIAL_PHYSIC);
            material.SetAmbientColor(color);
            material.SetDiffuseColor(color);
            material.SetSpecularColor(Quantity_Color(0.18, 0.18, 0.18, Quantity_TOC_RGB));
            material.SetEmissiveColor(Quantity_Color(0.0, 0.0, 0.0, Quantity_TOC_RGB));
            material.SetShininess(0.45f);
            obj->SetMaterial(material);
            if (layer == "body" && !m_bodyLooks.empty()) {
                auto colored = Handle(AIS_ColoredShape)::DownCast(obj);
                TopTools_IndexedMapOfShape solids;
                TopExp::MapShapes(kernel::occt::native(item.shape), TopAbs_SOLID, solids);
                for (const BodyLook& look : m_bodyLooks) {
                    const TopoDS_Shape& target = kernel::occt::native(look.solid);
                    for (int i = 1; i <= solids.Extent(); ++i) {
                        if (!solids(i).IsSame(target)) {
                            continue;
                        }
                        const Quantity_Color c = toColor(look.color);
                        Graphic3d_MaterialAspect m = material;
                        m.SetAmbientColor(c);
                        m.SetDiffuseColor(c);
                        // Metals: bright, tinted highlights; plastics: soft white ones.
                        const double sheen = look.metal ? 0.75 : 0.25;
                        m.SetSpecularColor(look.metal ? Quantity_Color(c.Red() * 0.5 + 0.5 * sheen, c.Green() * 0.5 + 0.5 * sheen,
                                                                       c.Blue() * 0.5 + 0.5 * sheen, Quantity_TOC_RGB)
                                                      : Quantity_Color(sheen, sheen, sheen, Quantity_TOC_RGB));
                        m.SetShininess(look.metal ? 0.8f : 0.5f);
                        Handle(AIS_ColoredDrawer) d = colored->CustomAspects(solids(i));
                        d->SetShadingAspect(new Prs3d_ShadingAspect());
                        d->ShadingAspect()->SetMaterial(m);
                        d->ShadingAspect()->SetColor(c);
                    }
                }
            }
            drawer->SetFaceBoundaryDraw(st.edges);
            drawer->SetFaceBoundaryAspect(
                new Prs3d_LineAspect(Quantity_Color(0.22, 0.24, 0.27, Quantity_TOC_sRGB), Aspect_TOL_SOLID, 1.2));
        }
        if (layer == "body" && !m_section.IsNull()) {
            obj->AddClipPlane(m_section);
        }
        const int selectionMode =
            !st.pickable ? -1 : (st.pickFaces ? AIS_Shape::SelectionMode(TopAbs_FACE) : 0);
        m_context->Display(obj, st.shaded ? AIS_Shaded : AIS_WireFrame, selectionMode, false);
        if (st.onTop) {
            m_context->SetZLayer(obj, Graphic3d_ZLayerId_Topmost);
        }
        if (st.pickable) {
            Pick tag;
            tag.layer = layer;
            tag.tag = st.tag;
            m_tags[obj.get()] = tag;
        }
        objects.push_back(obj);
    }

    for (const DisplayLabel& label : labels) {
        Handle(AIS_TextLabel) text = new AIS_TextLabel();
        text->SetText(TCollection_ExtendedString(label.text.toUtf8().constData(), true));
        text->SetPosition(toPnt(label.position));
        text->SetColor(toColor(label.color));
        text->SetHeight(14.0);
        text->SetFont("sans-serif");
        text->SetHJustification(Graphic3d_HTA_CENTER);
        text->SetVJustification(Graphic3d_VTA_CENTER);
        m_context->Display(text, 0, -1, false);
        m_context->SetZLayer(text, Graphic3d_ZLayerId_Topmost);
        objects.push_back(text);
    }
    m_context->UpdateCurrentViewer();
    update();
}

double OcctViewport::pixelSize() const {
    if (m_view.IsNull()) {
        return 1.0;
    }
    return m_view->Convert(static_cast<int>(std::lround(devicePixelRatioF() * 100.0))) / 100.0;
}

std::optional<Pick> OcctViewport::pickAt(const QPoint& pos) {
    if (m_view.IsNull()) {
        return std::nullopt;
    }
    const Graphic3d_Vec2i px = toPixels(pos);
    m_context->MoveTo(px.x(), px.y(), m_view, false);
    if (!m_context->HasDetected()) {
        return std::nullopt;
    }
    const auto it = m_tags.find(m_context->DetectedInteractive().get());
    if (it == m_tags.end()) {
        return std::nullopt;
    }
    Pick pick = it->second;
    if (const auto& selector = m_context->MainSelector(); !selector.IsNull() && selector->NbPicked() > 0) {
        const gp_Pnt p = selector->PickedPoint(1);
        pick.point = kernel::Point3{p.X(), p.Y(), p.Z()};
    }
    if (const auto owner = Handle(StdSelect_BRepOwner)::DownCast(m_context->DetectedOwner());
        !owner.IsNull() && owner->HasShape()) {
        if (owner->Shape().ShapeType() == TopAbs_FACE) {
            pick.face = kernel::occt::wrap(owner->Shape());
        } else if (owner->Shape().ShapeType() == TopAbs_EDGE) {
            pick.edge = kernel::occt::wrap(owner->Shape());
        }
    }
    return pick;
}

// The orbit pivot: the nearest face of anything displayed under the cursor, else (while
// sketching) the point on the sketch plane. Our own ray cast rather than OCCT's selector,
// which also has to work in the orthographic sketch view.
bool OcctViewport::PickPoint(gp_Pnt& thePnt, const Handle(AIS_InteractiveContext)& /*theCtx*/,
                             const Handle(V3d_View)& theView, const Graphic3d_Vec2i& theCursor,
                             bool /*theToStickToPickRay*/) {
    double x = 0;
    double y = 0;
    double z = 0;
    double vx = 0;
    double vy = 0;
    double vz = 0;
    theView->ConvertWithProj(theCursor.x(), theCursor.y(), x, y, z, vx, vy, vz);
    const gp_Vec ray(vx, vy, vz);
    if (ray.Magnitude() < 1e-12) {
        return false;
    }
    const gp_Lin line(gp_Pnt(x, y, z), gp_Dir(ray));
    const gp_Dir forward = theView->Camera()->Direction();
    const gp_Pnt eye = theView->Camera()->Eye();
    std::optional<double> best;
    for (const auto& [layer, objects] : m_layers) {
        for (const Handle(AIS_InteractiveObject)& obj : objects) {
            const auto shape = Handle(AIS_Shape)::DownCast(obj);
            if (shape.IsNull() || !m_context->IsDisplayed(shape)) {
                continue;
            }
            IntCurvesFace_ShapeIntersector hits;
            hits.Load(shape->Shape(), 1e-6);
            hits.Perform(line, -1e12, 1e12);
            if (!hits.IsDone()) {
                continue;
            }
            for (int i = 1; i <= hits.NbPnt(); ++i) {
                const gp_Pnt p = hits.Pnt(i);
                const double depth = gp_Vec(eye, p).Dot(gp_Vec(forward));
                if (!best || depth < *best) {
                    best = depth;
                    thePnt = p;
                }
            }
        }
    }
    if (best) {
        return true;
    }
    if (m_plane) {
        const QPointF widget(theCursor.x() / devicePixelRatioF(), theCursor.y() / devicePixelRatioF());
        if (const auto uv = toPlane(widget.toPoint())) {
            const kernel::Point3 p = m_plane->toWorld(uv->x(), uv->y());
            thePnt = gp_Pnt(p.x, p.y, p.z);
            return true;
        }
    }
    return false;
}

void OcctViewport::homeView() {
    if (m_view.IsNull()) {
        return;
    }
    m_view->SetProj(V3d_XposYnegZpos);
    m_view->SetUp(0.0, 0.0, 1.0);
    m_view->FitAll(0.2, false);
    update();
}

void OcctViewport::fitAll() {
    if (m_view.IsNull()) {
        return;
    }
    m_view->FitAll(0.2, false);
    update();
}

void OcctViewport::beginPlaneInput(const kernel::Plane& plane) {
    m_plane = plane;
    if (m_view.IsNull()) {
        return; // applied in showEvent
    }
    m_savedProjection = m_view->Camera()->ProjectionType();
    m_view->Camera()->SetProjectionType(Graphic3d_Camera::Projection_Orthographic);
    const kernel::Vec3 up = plane.yDir();
    m_view->SetProj(plane.normal.x, plane.normal.y, plane.normal.z);
    m_view->SetUp(up.x, up.y, up.z);
    if (m_layers.count("body") != 0) {
        m_view->FitAll(0.3, false);
    } else {
        m_view->SetAt(plane.origin.x, plane.origin.y, plane.origin.z);
        m_view->SetSize(150.0);
    }
    const gp_Ax3 ax(gp_Pnt(plane.origin.x, plane.origin.y, plane.origin.z),
                    gp_Dir(plane.normal.x, plane.normal.y, plane.normal.z),
                    gp_Dir(plane.xDir.x, plane.xDir.y, plane.xDir.z));
    m_viewer->SetPrivilegedPlane(ax);
    m_viewer->ActivateGrid(Aspect_GT_Rectangular, Aspect_GDM_Lines);
    m_viewer->Grid()->SetColors(Quantity_Color(0.55, 0.57, 0.60, Quantity_TOC_sRGB),
                                Quantity_Color(0.40, 0.42, 0.45, Quantity_TOC_sRGB));
    m_gridStep = 0.0;
    updateGrid();
    update();
}

void OcctViewport::endPlaneInput() {
    m_plane.reset();
    if (!m_view.IsNull()) {
        m_viewer->DeactivateGrid();
        // Back to perspective: the orthographic fit left the eye arbitrarily close, so refit.
        m_view->Camera()->SetProjectionType(m_savedProjection);
        m_view->FitAll(0.2, false);
        update();
    }
}

// Grid spacing follows the zoom: the smallest 1/2/5 x 10^n step at least ~12 px apart,
// with every tenth line drawn heavier.
void OcctViewport::updateGrid() {
    if (!m_plane || m_view.IsNull()) {
        return;
    }
    const double raw = planePixelSize() * 12.0;
    if (!(raw > 0.0)) {
        return;
    }
    const double decade = std::pow(10.0, std::floor(std::log10(raw)));
    double step = decade * 10.0;
    for (const double m : {1.0, 2.0, 5.0}) {
        if (decade * m >= raw) {
            step = decade * m;
            break;
        }
    }
    if (step == m_gridStep) {
        return;
    }
    m_gridStep = step;
    m_viewer->SetRectangularGridValues(0.0, 0.0, step, step, 0.0);
    m_viewer->SetRectangularGridGraphicValues(step * 400.0, step * 400.0, 0.0);
}

std::optional<QPointF> OcctViewport::toPlane(const QPoint& pos) const {
    if (!m_plane || m_view.IsNull()) {
        return std::nullopt;
    }
    const Graphic3d_Vec2i px = toPixels(pos);
    double x = 0;
    double y = 0;
    double z = 0;
    double vx = 0;
    double vy = 0;
    double vz = 0;
    m_view->ConvertWithProj(px.x(), px.y(), x, y, z, vx, vy, vz);
    const kernel::Plane& pl = *m_plane;
    const double denom = pl.normal.x * vx + pl.normal.y * vy + pl.normal.z * vz;
    if (std::abs(denom) < 1e-9) {
        return std::nullopt;
    }
    const double t = (pl.normal.x * (pl.origin.x - x) + pl.normal.y * (pl.origin.y - y) +
                      pl.normal.z * (pl.origin.z - z)) /
                     denom;
    const double dx = x + t * vx - pl.origin.x;
    const double dy = y + t * vy - pl.origin.y;
    const double dz = z + t * vz - pl.origin.z;
    const kernel::Vec3 yd = pl.yDir();
    return QPointF(dx * pl.xDir.x + dy * pl.xDir.y + dz * pl.xDir.z, dx * yd.x + dy * yd.y + dz * yd.z);
}

QPoint OcctViewport::toWidget(const kernel::Point3& point) const {
    if (m_view.IsNull()) {
        return {};
    }
    int x = 0;
    int y = 0;
    m_view->Convert(point.x, point.y, point.z, x, y);
    const qreal ratio = devicePixelRatioF();
    return {static_cast<int>(std::lround(x / ratio)), static_cast<int>(std::lround(y / ratio))};
}

double OcctViewport::planePixelSize() const {
    const QPoint c(width() / 2, height() / 2);
    const auto a = toPlane(c);
    const auto b = toPlane(c + QPoint(10, 0));
    if (!a || !b) {
        return 1.0;
    }
    return std::hypot(b->x() - a->x(), b->y() - a->y()) / 10.0;
}

Graphic3d_Vec2i OcctViewport::toPixels(const QPointF& pos) const {
    const qreal ratio = devicePixelRatioF();
    return Graphic3d_Vec2i(static_cast<int>(pos.x() * ratio), static_cast<int>(pos.y() * ratio));
}

void OcctViewport::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    initViewer();
    if (m_plane) {
        beginPlaneInput(*m_plane);
    }
}

void OcctViewport::paintEvent(QPaintEvent* /*event*/) {
    if (m_view.IsNull()) {
        return;
    }
    FlushViewEvents(m_context, m_view, true);
}

void OcctViewport::resizeEvent(QResizeEvent* /*event*/) {
    if (!m_view.IsNull()) {
        m_view->MustBeResized();
        update();
    }
}

void OcctViewport::handleViewRedraw(const Handle(AIS_InteractiveContext)& context,
                                    const Handle(V3d_View)& view) {
    AIS_ViewController::handleViewRedraw(context, view);
    if (m_plane) {
        updateGrid(); // after zooming
    }
    if (myToAskNextFrame) {
        update(); // keep animating (ViewCube camera transitions)
    }
}

// The application keeps its own selection (see `clicked`); AIS selection would only
// leave stale highlights behind.
void OcctViewport::OnSelectionChanged(const Handle(AIS_InteractiveContext)& context,
                                      const Handle(V3d_View)& /*view*/) {
    context->ClearSelected(false);
}

namespace {
constexpr int kClickSlop = 5; // px of movement before a press becomes a drag
}

// Passes buttons to the OCCT controller. While sketching, left belongs to the sketch
// editor. Right goes through only once it has become an orbit drag.
Qt::MouseButtons OcctViewport::navigationButtons(Qt::MouseButtons buttons) const {
    const bool leftNavigates = m_navMode == NavMode::Orbit || m_navMode == NavMode::Pan || m_navMode == NavMode::Zoom;
    if (m_plane && !leftNavigates) {
        buttons &= ~Qt::LeftButton;
    }
    if (!m_rightDragging) {
        buttons &= ~Qt::RightButton;
    }
    return buttons;
}

void OcctViewport::forwardButtons(QMouseEvent* event) {
    if (UpdateMouseButtons(toPixels(event->position()), toOcctButtons(navigationButtons(event->buttons())),
                           toOcctModifiers(event->modifiers()), false)) {
        update();
    }
}

void OcctViewport::mousePressEvent(QMouseEvent* event) {
    if (m_view.IsNull()) {
        return;
    }
    if (m_navMode != NavMode::None && event->button() == Qt::LeftButton) {
        m_pressPos = event->pos();
        forwardButtons(event);
        return; // the navigation tool has the left button
    }
    if (m_plane && event->button() == Qt::LeftButton) {
        if (const auto uv = toPlane(event->pos())) {
            emit planePressed(*uv, event->button(), event->modifiers());
        }
    }
    if (event->button() == Qt::LeftButton) {
        m_pressPos = event->pos();
        m_leftDown = true;
    }
    if (event->button() == Qt::RightButton) {
        m_rightPressPos = event->pos();
        m_rightDown = true;
        m_rightDragging = false;
    }
    forwardButtons(event);
}

void OcctViewport::mouseReleaseEvent(QMouseEvent* event) {
    if (m_view.IsNull()) {
        return;
    }
    if (m_navMode != NavMode::None && event->button() == Qt::LeftButton) {
        forwardButtons(event);
        if (m_navMode == NavMode::LookAt && (event->pos() - m_pressPos).manhattanLength() < kClickSlop &&
            lookAtFaceAt(event->pos())) {
            setNavMode(NavMode::None);
            emit navModeChanged(NavMode::None);
        }
        return;
    }
    if (m_plane && event->button() == Qt::LeftButton) {
        if (const auto uv = toPlane(event->pos())) {
            emit planeReleased(*uv, event->button(), event->modifiers());
        }
    }
    bool rightClick = false;
    if (event->button() == Qt::RightButton && m_rightDown) {
        rightClick = !m_rightDragging;
        m_rightDown = false;
        m_rightDragging = false;
    }
    forwardButtons(event);
    if (event->button() == Qt::LeftButton && m_leftDown) {
        m_leftDown = false;
        if (!m_plane && (event->pos() - m_pressPos).manhattanLength() < kClickSlop) {
            emit clicked(event->pos(), event->modifiers());
        }
    }
    if (rightClick) {
        emit rightClicked(m_rightPressPos, event->modifiers());
        if (m_plane) {
            if (const auto uv = toPlane(m_rightPressPos)) {
                emit planePressed(*uv, Qt::RightButton, event->modifiers());
                emit planeReleased(*uv, Qt::RightButton, event->modifiers());
            }
        }
    }
}

void OcctViewport::mouseMoveEvent(QMouseEvent* event) {
    if (m_view.IsNull()) {
        return;
    }
    if (m_rightDown && !m_rightDragging && (event->buttons() & Qt::RightButton) &&
        (event->pos() - m_rightPressPos).manhattanLength() >= kClickSlop) {
        // Start the orbit from where the button went down, so the first step isn't a jump.
        m_rightDragging = true;
        UpdateMouseButtons(toPixels(QPointF(m_rightPressPos)), toOcctButtons(navigationButtons(event->buttons())),
                           toOcctModifiers(event->modifiers()), false);
    }
    if (m_plane) {
        if (const auto uv = toPlane(event->pos())) {
            const Qt::MouseButtons held = m_navMode != NavMode::None ? Qt::NoButton : event->buttons() & ~Qt::RightButton;
            emit planeMoved(*uv, held, event->modifiers());
        }
    }
    if (UpdateMousePosition(toPixels(event->position()), toOcctButtons(navigationButtons(event->buttons())),
                            toOcctModifiers(event->modifiers()), false)) {
        update();
    }
}

void OcctViewport::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::MiddleButton) {
        // Fusion: double-click the wheel to fit, keeping the direction.
        if (!m_view.IsNull()) {
            m_view->FitAll(0.2, false);
            update();
        }
        return;
    }
    if (m_plane && event->button() == Qt::LeftButton) {
        if (const auto uv = toPlane(event->pos())) {
            emit planeDoubleClicked(*uv);
        }
        return;
    }
    mousePressEvent(event);
}

void OcctViewport::wheelEvent(QWheelEvent* event) {
    if (m_view.IsNull()) {
        return;
    }
    // Qt reports 1/8 degree units (120 per notch); OCCT zooms per degree.
    const double delta = event->angleDelta().y() / 8.0;
    if (UpdateZoom(Aspect_ScrollDelta(toPixels(event->position()), delta))) {
        update();
    }
}

} // namespace fission::viewer
