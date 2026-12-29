#include "fission/features/ConstructionAxisFeature.h"
#include "fission/features/ConstructionPlaneFeature.h"
#include "fission/features/BodyFeatures.h"
#include "fission/features/ExtrudeFeature.h"
#include "fission/features/SketchFeature.h"
#include "fission/io/DesignFile.h"
#include "fission/kernel/Properties.h"
#include "fission/ui/MainWindow.h"
#include "fission/ui/MarkingMenu.h"
#include "fission/ui/Theme.h"
#include "fission/viewer/OcctViewport.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QProcess>
#include <QPushButton>
#include <QTest>
#include <QStatusBar>
#include <QStringList>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <optional>
#include <utility>

using namespace fission;

namespace {

ui::MainWindow* window = nullptr;
QString shotDir;

QAction* action(const QString& text) {
    for (QAction* a : window->findChildren<QAction*>()) {
        if (a->text() == text && a->isEnabled()) {
            return a;
        }
    }
    std::fprintf(stderr, "no enabled action '%s'\n", qPrintable(text));
    std::exit(2);
}

void trigger(const QString& text) {
    action(text)->trigger();
    QTest::qWait(150);
}

QPoint at(double x, double y, double z = 0.0) { return window->viewport()->toWidget({x, y, z}); }

// Sends a mouse move straight to the widget. QTest::mouseMove warps the real pointer
// instead, which XWayland ignores, so the move never arrives.
void hover(QWidget* w, QPoint p) {
    QMouseEvent move(QEvent::MouseMove, QPointF(p), w->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::NoButton,
                     Qt::NoModifier);
    QApplication::sendEvent(w, &move);
    QTest::qWait(20);
}

void click(QPoint p) {
    auto* vp = window->viewport();
    hover(vp, p);
    QTest::qWait(30);
    QTest::mouseClick(vp, Qt::LeftButton, Qt::NoModifier, p);
    QTest::qWait(80);
}

void screenshot(const QString& name);

// Clicks the FINISH SKETCH button itself, which must be visible on the toolbar.
void clickFinish() {
    for (QToolButton* b : window->findChildren<QToolButton*>()) {
        if (b->defaultAction() != nullptr && b->defaultAction()->text() == "FINISH SKETCH") {
            if (!b->isVisible()) {
                std::fprintf(stderr, "FINISH SKETCH button is not visible\n");
                std::exit(3);
            }
            QTest::mouseClick(b, Qt::LeftButton);
            QTest::qWait(300);
            return;
        }
    }
    std::fprintf(stderr, "no FINISH SKETCH button\n");
    std::exit(3);
}

// Types values into the drawing fields (Tab between them) and places the shape with Enter.
void typeValues(const QStringList& values) {
    auto* vp = window->viewport();
    for (int i = 0; i < values.size(); ++i) {
        if (i > 0) {
            QTest::keyClick(vp, Qt::Key_Tab);
        }
        QTest::keyClicks(vp, values[i]);
        QTest::qWait(60);
    }
    if (values.size() == 2) {
        screenshot("0-typing");
    }
    QTest::keyClick(vp, Qt::Key_Return);
    QTest::qWait(150);
}

void screenshot(const QString& name) {
    if (shotDir.isEmpty()) {
        return;
    }
    QTest::qWait(400);
    // The whole screen: window-geometry crops proved unreliable with floating windows.
    const QString cmd = "grim '" + shotDir + "/" + name + ".png'";
    QProcess::execute("bash", {"-c", cmd});
}

// Right-drags starting over `pivot`. Returns how far `pivot` and `other` moved on screen:
// orbiting around the point under the cursor keeps the pivot still and moves the rest.
std::pair<int, int> rightDrag(kernel::Point3 pivot, kernel::Point3 other) {
    auto* vp = window->viewport();
    const QPoint start = vp->toWidget(pivot);
    const QPoint otherBefore = vp->toWidget(other);
    hover(vp, start);
    QTest::mousePress(vp, Qt::RightButton, Qt::NoModifier, start);
    for (int i = 1; i <= 10; ++i) {
        const QPoint p = start + QPoint(12 * i, 4 * i);
        QMouseEvent move(QEvent::MouseMove, QPointF(p), vp->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::RightButton,
                         Qt::NoModifier);
        QApplication::sendEvent(vp, &move);
        QTest::qWait(30);
    }
    QTest::mouseRelease(vp, Qt::RightButton, Qt::NoModifier, start + QPoint(120, 40));
    QTest::qWait(200);
    return {(vp->toWidget(pivot) - start).manhattanLength(), (vp->toWidget(other) - otherBefore).manhattanLength()};
}

bool near(double a, double b, double rel) { return std::abs(a - b) <= rel * std::abs(b); }

} // namespace

int main(int argc, char* argv[]) {
    if (std::getenv("QT_QPA_PLATFORM") == nullptr || QString(std::getenv("QT_QPA_PLATFORM")).contains("wayland")) {
        setenv("QT_QPA_PLATFORM", "xcb", 1);
    }
    QApplication app(argc, argv);
    fission::ui::applyTheme(app);
    if (argc > 1) {
        shotDir = argv[1];
    }
    ui::MainWindow w;
    window = &w;
    w.show();
    QTest::qWait(800);
    // A tiling compositor may squeeze the window; float it at a usable size (Hyprland).
    const QString target = QString("pid:%1").arg(QCoreApplication::applicationPid());
    for (const QString& lua : {QString("hl.dsp.window.float({ window = \"%1\", action = \"set\" })"),
                               QString("hl.dsp.window.resize({ window = \"%1\", x = 1300, y = 700 })"),
                               QString("hl.dsp.window.center({ window = \"%1\" })")}) {
        QProcess::execute("hyprctl", {"dispatch", lua.arg(target)});
    }
    QTest::qWait(800);

    // Sketch on XY: a rectangle from the origin, and a hole.
    trigger("XY plane (top)");
    QTest::qWait(400);
    trigger("Rectangle");
    click(at(0, 0));
    hover(window->viewport(), at(30, 20));
    typeValues({"50", "25"});
    trigger("Circle");
    click(at(20, 12.5));
    hover(window->viewport(), at(24, 12.5));
    typeValues({"12"});
    QTest::qWait(400);
    // Dimension tool, Fusion-style. The top edge's length is already fixed by the typed
    // width, so dimensioning it gives a driven dimension straight away.
    trigger("Sketch Dimension");
    click(at(35, 25));
    click(at(35, 32));
    // The hole's centre to the left edge: pick both, place the label, type the value.
    click(at(26, 12.5));
    click(at(0, 12.5));
    hover(window->viewport(), at(10, 30));
    click(at(10, 30));
    screenshot("1a-dimension-typing");
    QTest::keyClicks(window->viewport(), "22");
    QTest::keyClick(window->viewport(), Qt::Key_Return);
    QTest::qWait(300);
    trigger("Line"); // leave the dimension tool
    screenshot("1-sketch");
    clickFinish();
    QTest::qWait(300);

    // Extrude the plate (not the disc) 15 mm.
    trigger("&Extrude");
    QTest::qWait(300);
    click(at(5, 5));
    QTest::qWait(300);
    QDialog* panel = nullptr;
    for (QWidget* top : QApplication::topLevelWidgets()) {
        if (auto* d = qobject_cast<QDialog*>(top); d != nullptr && d->isVisible() && d->windowTitle() == "Extrude") {
            panel = d;
        }
    }
    if (panel == nullptr) {
        std::fprintf(stderr, "extrude panel did not open\n");
        return 2;
    }
    auto spins = panel->findChildren<QDoubleSpinBox*>();
    spins.at(0)->setValue(15.0);
    QTest::qWait(400);
    screenshot("2-extrude-preview");
    panel->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    QTest::qWait(500);
    window->viewport()->fitAll();
    screenshot("3-result");

    const double plate = (50.0 * 25.0 - std::numbers::pi * 36.0) * 15.0;
    double actual = kernel::volume(w.document().body());
    std::printf("plate volume %.3f (expected %.3f)\n", actual, plate);
    bool ok = near(actual, plate, 1e-6);
    {
        const auto& first = static_cast<const features::SketchFeature&>(w.document().timeline().at(0)).sketch();
        int driven = 0;
        for (const auto& c : first.constraints()) {
            driven += sketch::isDimension(c.type) && !c.driving ? 1 : 0;
        }
        double holeX = -1.0;
        for (const auto& g : first.geometries()) {
            if (g.type == sketch::GeomType::Circle) {
                holeX = g.c.x;
            }
        }
        std::printf("dimensions: %d driven (expected 1), hole centre x %.3f (expected 22)\n", driven, holeX);
        ok = ok && driven == 1 && near(holeX, 22.0, 1e-6);
    }

    // Right-drag orbits the model.
    const auto [pivotMoved, orbited] = rightDrag({40, 20, 15}, {0, 0, 0});
    std::printf("right-drag: pivot moved %d px (expected < 4), far corner %d px (expected > 20)\n", pivotMoved, orbited);
    ok = ok && pivotMoved < 4 && orbited > 20;
    {
        auto* vp = window->viewport();
        bool shown = false;
        QTimer::singleShot(400, [&shown] {
            if (QWidget* popup = QApplication::activePopupWidget(); popup != nullptr && popup->objectName() == "MarkingMenu") {
                shown = true;
                screenshot("3b-marking-menu");
                popup->close();
            }
        });
        const QPoint p(vp->width() / 2, vp->height() / 3);
        hover(vp, p);
        QTest::mouseClick(vp, Qt::RightButton, Qt::NoModifier, p);
        QTest::qWait(700);
        std::printf("model marking menu %s\n", shown ? "shown" : "MISSING");
        ok = ok && shown;
    }

    // Fillet the front top edge (y = 0, z = 15) with a 3 mm radius.
    trigger("Home");
    QTest::qWait(300);
    trigger("&Fillet");
    QTest::qWait(300);
    click(at(30, 0.2, 14.8));
    QTest::qWait(300);
    QDialog* filletPanel = nullptr;
    for (QWidget* top : QApplication::topLevelWidgets()) {
        if (auto* d = qobject_cast<QDialog*>(top); d != nullptr && d->isVisible() && d->windowTitle() == "Fillet") {
            filletPanel = d;
        }
    }
    if (filletPanel == nullptr) {
        std::fprintf(stderr, "fillet panel did not open\n");
        return 2;
    }
    filletPanel->findChildren<QDoubleSpinBox*>().at(0)->setValue(3.0);
    QTest::qWait(400);
    screenshot("3c-fillet-preview");
    filletPanel->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    QTest::qWait(500);
    const double filleted = plate - 9.0 * (1.0 - std::numbers::pi / 4.0) * 50.0;
    actual = kernel::volume(w.document().body());
    std::printf("after fillet %.3f (expected %.3f)\n", actual, filleted);
    ok = ok && near(actual, filleted, 1e-6);

    // Sketch on the plate's top face and cut a second hole through it.
    trigger("Home");
    QTest::qWait(300);
    trigger("Create Sketch");
    QTest::qWait(300);
    screenshot("4-pick-plane");
    click(at(45, 20, 15));
    QTest::qWait(500);
    trigger("Circle");
    click(at(40, 12.5, 15));
    click(at(43, 12.5, 15));
    trigger("Sketch Dimension");
    click(at(40, 15.5, 15));
    click(at(47, 22, 15));
    QTest::keyClicks(window->viewport(), "8");
    QTest::keyClick(window->viewport(), Qt::Key_Return);
    QTest::qWait(400);
    // Project the top face's edges (click the face away from the new circle).
    trigger("Project");
    click(at(10, 5, 15));
    QTest::qWait(300);
    std::printf("after project: %s\n", qPrintable(w.statusBar()->currentMessage()));
    trigger("Line"); // leave Project
    screenshot("5-face-sketch");
    // In a sketch too: right-drag orbits, and a plain right click still opens the sketch menu.
    const auto [sketchPivot, sketchOrbit] = rightDrag({30, 5, 15}, {0, 0, 0});
    screenshot("5b-orbited-sketch");
    // A plain right click opens the marking menu; its first list entry is Finish Sketch.
    bool menuShown = false;
    {
        auto* vp = window->viewport();
        const QPoint p(vp->width() / 2, vp->height() / 4);
        // Poll for the menu (it can take a moment to map), then click its row straight away:
        // anything else first (a screenshot) can make the window manager close the popup.
        auto* poll = new QTimer(window);
        int tries = 0;
        QObject::connect(poll, &QTimer::timeout, [&menuShown, &tries, poll] {
            QWidget* popup = QApplication::activePopupWidget();
            if (popup == nullptr || popup->objectName() != "MarkingMenu" || !popup->isVisible()) {
                if (++tries > 60) {
                    poll->stop();
                }
                return;
            }
            poll->stop();
            menuShown = true;
            // Where the menu really put the row (it may not be centred on the cursor).
            const QPoint finishRow = static_cast<ui::MarkingMenu*>(popup)->itemRect("Finish Sketch").center();
            hover(popup, finishRow);
            QTest::mouseClick(popup, Qt::LeftButton, Qt::NoModifier, finishRow);
        });
        poll->start(50);
// Drives the real main window through a sketch -> extrude session with synthetic Qt input,
// on the current display. Not part of ctest (needs a display and GL); run by hand:
//   build/<preset>/tests/fission_gui_smoke [screenshot-dir]
// Exits non-zero if the modelled result is wrong.

        hover(vp, p);
        QTest::mouseClick(vp, Qt::RightButton, Qt::NoModifier, p);
    }
    for (int i = 0; i < 40 && !menuShown; ++i) {
        QTest::qWait(100);
    }
    QTest::qWait(500);
    bool finished = false;
    for (QAction* a : window->findChildren<QAction*>()) {
        if (a->text() == "FINISH SKETCH") {
            finished = !a->isEnabled();
        }
    }
    std::printf("sketch right-drag: pivot moved %d px, far corner %d px; marking menu %s, Finish Sketch from it %s\n",
                sketchPivot, sketchOrbit, menuShown ? "shown" : "MISSING", finished ? "worked" : "FAILED");
    ok = ok && sketchPivot < 4 && sketchOrbit > 20 && menuShown && finished;
    trigger("&Extrude");
    QTest::qWait(300);
    // Several profiles now (the projected outline closes regions), so pick the new circle.
    click(at(40, 12.5, 15));
    QTest::qWait(300);
    for (QWidget* top : QApplication::topLevelWidgets()) {
        if (auto* d = qobject_cast<QDialog*>(top); d != nullptr && d->isVisible() && d->windowTitle() == "Extrude") {
            panel = d;
        }
    }
    panel->findChildren<QDoubleSpinBox*>().at(0)->setValue(-15.0);
    for (QComboBox* op : panel->findChildren<QComboBox*>()) {
        if (op->findText("Cut") >= 0) {
            op->setCurrentIndex(op->findText("Cut"));
        }
    }
    QTest::qWait(400);
    screenshot("6-cut-preview");
    panel->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
    QTest::qWait(400);
    trigger("Home");
    screenshot("7-result");

    int projected = 0;
    for (const auto& g : static_cast<const features::SketchFeature&>(w.document().timeline().at(3)).sketch().geometries()) {
        projected += g.external && g.type != sketch::GeomType::Point ? 1 : 0;
    }
    std::printf("projected curves in face sketch: %d (expected 5: the top face's outline and hole)\n", projected);
    ok = ok && projected == 5;

    const double cut = filleted - std::numbers::pi * 16.0 * 15.0;
    actual = kernel::volume(w.document().body());
    std::printf("after cut %.3f (expected %.3f)\n", actual, cut);
    ok = ok && near(actual, cut, 1e-6);
    const auto& tl = w.document().timeline();
    for (std::size_t i = 0; i < tl.size(); ++i) {
        if (tl.at(i).state() == core::FeatureState::Error) {
            std::printf("%s failed: %s\n", tl.at(i).name().c_str(), tl.at(i).errorMessage().c_str());
            ok = false;
        }
    }
    // The newer sketch tools, on the XY plane beside the part: a centre rectangle with a
    // filleted corner, a slot and a hexagon, all from typed values.
    trigger("XY plane (top)");
    QTest::qWait(400);
    trigger("Center Rectangle");
    click(at(-40, 0));
    hover(window->viewport(), at(-30, 8));
    typeValues({"30", "20"});
    trigger("Fillet");
    click(at(-25, 10));
    QTest::keyClicks(window->viewport(), "4");
    QTest::keyClick(window->viewport(), Qt::Key_Return);
    QTest::qWait(200);
    trigger("Slot");
    click(at(-50, 30));
    click(at(-30, 30));
    hover(window->viewport(), at(-30, 33));
    typeValues({"6"});
    trigger("Polygon");
    click(at(-40, -30));
    hover(window->viewport(), at(-34, -30));
    typeValues({"12"});
    // Offset the slot 2 mm outwards (typed), and a closed spline closed on its first point.
    trigger("Offset");
    click(at(-40, 33));
    hover(window->viewport(), at(-40, 37));
    typeValues({"2"});
    trigger("Spline");
    for (const auto& [x, y] : {std::pair{-60.0, 50.0}, {-45.0, 62.0}, {-28.0, 54.0}, {-42.0, 45.0}, {-60.0, 50.0}}) {
        click(at(x, y));
    }
    // 3-Point Rectangle (a closed region), a line with a tangent arc off its end, and a
    // centre-point arc: both arcs of radius 6.
    trigger("3-Point Rectangle");
    click(at(-80, -10));
    click(at(-65, -10));
    click(at(-70, -2));
    trigger("Line");
    click(at(-95, 30));
    click(at(-85, 30));
    trigger("Tangent Arc");
    click(at(-85, 30));
    click(at(-85, 42));
    trigger("Center Point Arc");
    click(at(-90, -30));
    click(at(-84, -30));
    click(at(-90, -24));
    // An ellipse (major radius 12, minor 5) and a 3-point circle of radius 5.
    trigger("Ellipse");
    click(at(-110, -10));
    click(at(-98, -10));
    click(at(-105, -5));
    trigger("3-Point Circle");
    click(at(-115, 20));
    click(at(-105, 20));
    click(at(-110, 25));
    // Cut the ellipse with a line and trim it back to a D: an elliptical arc and a chord.
    trigger("Line");
    click(at(-104, -19));
    click(at(-104, -1));
    trigger("Line");
    trigger("Trim");
    click(at(-98.3, -10.5));
    click(at(-104, -18));
    click(at(-104, -2));
    trigger("Line"); // leave the arc tools
    window->viewport()->fitAll();
    screenshot("7b-sketch-tools");
    clickFinish();
    QTest::qWait(300);
    {
        const auto& tools = static_cast<const features::SketchFeature&>(w.document().timeline().at(5));
        int filletArcs = 0;
        int slotArcs = 0;
        for (const auto& g : tools.sketch().geometries()) {
            if (g.type == sketch::GeomType::Arc) {
                filletArcs += near(g.radius(), 4.0, 1e-6) ? 1 : 0;
                slotArcs += near(g.radius(), 3.0, 1e-6) ? 1 : 0;
            }
        }
        int splines = 0;
        int offsets = 0;
        int sixes = 0;
        int tangents = 0;
        for (const auto& g : tools.sketch().geometries()) {
            sixes += g.type == sketch::GeomType::Arc && near(g.radius(), 6.0, 0.03) ? 1 : 0; // clicked, so roughly
        }
        for (const auto& c : tools.sketch().constraints()) {
            tangents += c.type == sketch::ConstraintType::Tangent && c.b.role != sketch::Role::Edge ? 1 : 0;
        }
        for (const auto& g : tools.sketch().geometries()) {
            splines += g.type == sketch::GeomType::Spline && g.closed ? 1 : 0;
        }
        for (const auto& c : tools.sketch().constraints()) {
            offsets += c.type == sketch::ConstraintType::Offset ? 1 : 0;
        }
        std::printf("new arcs: %d of radius 6 (2), end-point tangents %d (>= 1)\n", sixes, tangents);
        ok = ok && sixes == 2 && tangents >= 1;
        int ellipses = 0;
        int fives = 0;
        for (const auto& g : tools.sketch().geometries()) {
            ellipses += g.type == sketch::GeomType::EllipticalArc && near(g.r, 5.0, 0.05) &&
                                near(sketch::length(g.major - g.c), 12.0, 0.05) && near(g.a.x, -104.0, 0.05) &&
                                near(g.b.x, -104.0, 0.05)
                            ? 1
                            : 0;
            fives += g.type == sketch::GeomType::Circle && near(g.r, 5.0, 0.05) ? 1 : 0;
        }
        std::printf("trimmed ellipses %d (1), 3-point circles of radius 5: %d (1)\n", ellipses, fives);
        ok = ok && ellipses == 1 && fives == 1;
        std::printf("sketch tools: %zu profiles (expected 8), fillet arcs %d (1), slot arcs %d (2), closed splines %d "
                    "(1), offset constraints %d (4)\n",
                    tools.profiles().size(), filletArcs, slotArcs, splines, offsets);
        ok = ok && tools.profiles().size() == 8 && filletArcs == 1 && slotArcs == 2 && splines == 1 && offsets == 4;
    }

    // Offset Plane 25 mm above XY, a sketch on it with two points, through-all holes down
    // from there, and a rectangular pattern of the holes.
    auto panelTitled = [](const QString& title) -> QDialog* {
        for (QWidget* top : QApplication::topLevelWidgets()) {
            if (auto* d = qobject_cast<QDialog*>(top); d != nullptr && d->isVisible() && d->windowTitle() == title) {
                return d;
            }
        }
        std::fprintf(stderr, "no %s panel\n", qPrintable(title));
        std::exit(2);
    };
    auto accept = [](QDialog* d) {
        d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        QTest::qWait(500);
    };
    trigger("Home");
    trigger("Offset &Plane");
    QTest::qWait(300);
    QDialog* planePanel = panelTitled("Offset Plane");
    planePanel->findChildren<QDoubleSpinBox*>().at(0)->setValue(25.0);
    QTest::qWait(300);
    accept(planePanel);
    trigger("Create Sketch");
    QTest::qWait(300);
    // In front of every origin plane and above the body, so the offset plane is nearest.
    click(at(10, -10, 25));
    QTest::qWait(500);
    trigger("Point");
    click(at(8, 8, 25));
    click(at(8, 17, 25));
    trigger("Line");
    clickFinish();
    trigger("&Hole");
    QTest::qWait(300);
    QDialog* holePanel = panelTitled("Hole");
    holePanel->findChildren<QComboBox*>().at(2)->setCurrentIndex(1); // extent: All
    holePanel->findChildren<QDoubleSpinBox*>().at(0)->setValue(3.0);
    QTest::qWait(300);
    // Clicking a point turns its hole off; clicking again turns it back on.
    {
        auto pointsText = [holePanel] {
            for (QLabel* l : holePanel->findChildren<QLabel*>()) {
                if (l->text().contains("click to toggle")) {
                    return l->text();
                }
            }
            return QString();
        };
        click(at(8, 17, 25));
        QTest::qWait(300);
        const QString one = pointsText();
        click(at(8, 17, 25));
        QTest::qWait(300);
        std::printf("hole points: %s, then %s\n", qPrintable(one), qPrintable(pointsText()));
        ok = ok && one.startsWith("1 of 2") && pointsText().startsWith("2 of 2");
    }
    accept(holePanel);
    trigger("Rectangular Pattern");
    QTest::qWait(300);
    QDialog* patternPanel = panelTitled("Rectangular Pattern");
    patternPanel->findChildren<QSpinBox*>().at(0)->setValue(2);
    patternPanel->findChildren<QDoubleSpinBox*>().at(0)->setValue(5.0);
    QTest::qWait(400);
    screenshot("7c-pattern-preview");
    accept(patternPanel);
    trigger("Home");
    screenshot("7d-holes");
    const double drilled = cut - 4.0 * std::numbers::pi * 2.25 * 15.0;
    actual = kernel::volume(w.document().body());
    std::printf("plane %s, after holes and pattern %.3f (expected %.3f)\n",
                w.document().timeline().at(7).typeName() == "Sketch" &&
                        static_cast<const features::SketchFeature&>(w.document().timeline().at(7)).plane().origin.z == 25.0
                    ? "used by the sketch"
                    : "NOT USED",
                actual, drilled);
    ok = ok && near(actual, drilled, 1e-6);

    // Press Pull the top face up 5 mm, mirror the body across YZ (joined: it touches the
    // plane), then copy the whole thing 40 mm up.
    const kernel::Shape beforePull = w.document().body();
    trigger("&Press Pull");
    QTest::qWait(300);
    QDialog* pullPanel = panelTitled("Press Pull");
    click(at(30, 20, 15));
    QTest::qWait(300);
    pullPanel->findChildren<QDoubleSpinBox*>().at(0)->setValue(5.0);
    QTest::qWait(400);
    screenshot("9a-press-pull");
    accept(pullPanel);
    const double pulled = kernel::volume(features::PressPullFeature::apply(beforePull, {{{30, 20, 15}}, 5.0}));
    actual = kernel::volume(w.document().body());
    std::printf("press pull %.3f (expected %.3f, more than %.3f)\n", actual, pulled, drilled);
    ok = ok && near(actual, pulled, 1e-6) && pulled > drilled + 100.0;

    trigger("M&irror");
    QTest::qWait(300);
    QDialog* mirrorPanel = panelTitled("Mirror");
    QTest::qWait(300);
    screenshot("9b-mirror");
    accept(mirrorPanel);
    const double mirroredVolume = kernel::volume(w.document().body());
    std::printf("mirror %.3f (expected %.3f), %d bodies\n", mirroredVolume, 2.0 * pulled,
                kernel::solidCount(w.document().body()));
    ok = ok && near(mirroredVolume, 2.0 * pulled, 1e-6) && kernel::solidCount(w.document().body()) == 1;

    trigger("&Move/Copy");
    QTest::qWait(300);
    QDialog* movePanel = panelTitled("Move/Copy");
    movePanel->findChildren<QComboBox*>().at(0)->setCurrentIndex(1); // copy
    movePanel->findChildren<QDoubleSpinBox*>().at(2)->setValue(40.0);
    movePanel->findChildren<QDoubleSpinBox*>().at(3)->setValue(30.0);
    QTest::qWait(400);
    window->viewport()->fitAll();
    screenshot("9c-copy");
    accept(movePanel);
    trigger("Home");
    screenshot("9d-bodies");
    const double finalVolume = kernel::volume(w.document().body());
    std::printf("copy %.3f (expected %.3f), %d bodies\n", finalVolume, 4.0 * pulled, kernel::solidCount(w.document().body()));
    ok = ok && near(finalVolume, 4.0 * pulled, 1e-6) && kernel::solidCount(w.document().body()) == 2;

    // A thin, tapered extrude as a new body: a 20 mm circle, 2 mm wall inside, 10 mm tall,
    // narrowing 5 degrees.
    trigger("XY plane (top)");
    QTest::qWait(300);
    trigger("Circle");
    click(at(-120, 0));
    hover(window->viewport(), at(-112, 0));
    typeValues({"20"});
    clickFinish();
    QTest::qWait(300);
    trigger("&Extrude");
    QTest::qWait(300);
    QDialog* thinPanel = panelTitled("Extrude");
    {
        auto combos = thinPanel->findChildren<QComboBox*>();
        auto thinSpins = thinPanel->findChildren<QDoubleSpinBox*>();
        // Typed as an expression, as one can into any value box.
        thinSpins.at(0)->findChild<QLineEdit*>()->selectAll();
        QTest::keyClicks(thinSpins.at(0)->findChild<QLineEdit*>(), "5 * 2");
        QTest::keyClick(thinSpins.at(0)->findChild<QLineEdit*>(), Qt::Key_Tab); // Return would press OK
        std::printf("typed '5 * 2' -> %.3f\n", thinSpins.at(0)->value());
        ok = ok && near(thinSpins.at(0)->value(), 10.0, 1e-12);
        thinSpins.at(2)->setValue(-5.0);
        combos.at(2)->setCurrentIndex(1); // thin
        thinSpins.at(3)->setValue(2.0);
        for (QComboBox* op : combos) {
            if (op->findText("New body") >= 0) {
                op->setCurrentIndex(op->findText("New body"));
            }
        }
    }
    QTest::qWait(400);
    window->viewport()->fitAll();
    screenshot("9e-thin-taper");
    accept(thinPanel);
    {
        features::ExtrudeFeature::Params tp;
        const auto& thinSketch = static_cast<const features::SketchFeature&>(w.document().timeline().at(13));
        tp.profiles = {{thinSketch.profiles().front().u, thinSketch.profiles().front().v}};
        tp.distance = 10.0;
        tp.taper = -5.0;
        tp.thin = true;
        tp.thickness = 2.0;
        const double cup = kernel::volume(features::ExtrudeFeature::buildTool(thinSketch, tp));
        actual = kernel::volume(w.document().body());
        std::printf("thin tapered extrude %.3f (expected %.3f), %d bodies\n", actual, finalVolume + cup,
                    kernel::solidCount(w.document().body()));
        ok = ok && near(actual, finalVolume + cup, 1e-6) && kernel::solidCount(w.document().body()) == 3 && cup > 400.0;
    }
    // Design undo / redo: the extrude goes and comes back.
    {
        const std::size_t before = w.document().timeline().size();
        const double withCup = kernel::volume(w.document().body());
        trigger("Undo");
        QTest::qWait(300);
        const std::size_t undone = w.document().timeline().size();
        const double undoneVolume = kernel::volume(w.document().body());
        trigger("Redo");
        QTest::qWait(300);
        std::printf("undo: %zu -> %zu features, volume %.3f (expected %.3f); redo: %zu features, %.3f\n", before,
                    undone, undoneVolume, finalVolume, w.document().timeline().size(),
                    kernel::volume(w.document().body()));
        ok = ok && undone == before - 1 && near(undoneVolume, finalVolume, 1e-9) &&
             w.document().timeline().size() == before && near(kernel::volume(w.document().body()), withCup, 1e-9);
    }
    // Change Parameters: add one through the dialog; undo takes it away again.
    {
        bool filled = false;
        QTimer::singleShot(400, [&filled] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (dialog == nullptr || dialog->windowTitle() != "Parameters") {
                return;
            }
            for (QPushButton* b : dialog->findChildren<QPushButton*>()) {
                if (b->text() == "+ Add") {
                    b->click();
                }
            }
            auto* table = dialog->findChild<QTableWidget*>();
            table->item(0, 0)->setText("wall");
            table->item(0, 1)->setText("2 * 1.5 + 1 in");
            screenshot("9f-parameters");
            filled = table->item(0, 2)->text() == "28.4";
            dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        trigger("Change P&arameters...");
        QTest::qWait(300);
        const auto value = w.document().parameters().value("wall");
        std::printf("parameters: dialog %s, wall = %.3f (expected 28.4)\n", filled ? "filled" : "NOT FILLED",
                    value.value_or(-1.0));
        ok = ok && filled && value && near(*value, 28.4, 1e-12);
        trigger("Undo");
        QTest::qWait(300);
        ok = ok && w.document().parameters().list().empty();
        trigger("Redo");
        QTest::qWait(300);
        ok = ok && w.document().parameters().list().size() == 1;
    }
    // Loft from a 20 mm square on XY to a 10 mm circle on the offset plane (z = 25), on the
    // camera side of the origin planes so the offset plane is what a click there finds.
    {
        trigger("Home");
        trigger("XY plane (top)");
        QTest::qWait(300);
        trigger("Center Rectangle");
        click(at(60, -60));
        hover(window->viewport(), at(70, -50));
        typeValues({"20", "20"});
        clickFinish();
        QTest::qWait(300);
        trigger("Home");
        trigger("Create Sketch");
        QTest::qWait(300);
        click(at(60, -60, 25));
        QTest::qWait(400);
        trigger("Circle");
        click(at(60, -60, 25));
        hover(window->viewport(), at(64, -60, 25));
        typeValues({"10"});
        clickFinish();
        QTest::qWait(300);
        const double before = kernel::volume(w.document().body());
        trigger("Home");
        trigger("&Loft");
        QTest::qWait(300);
        QDialog* loftPanel = panelTitled("Loft");
        click(at(60, -60, 0));
        QTest::qWait(200);
        click(at(60, -60, 25));
        QTest::qWait(400);
        screenshot("9i-loft");
        accept(loftPanel);
        const auto& tl2 = w.document().timeline();
        const auto& last = tl2.at(tl2.size() - 1);
        const double after = kernel::volume(w.document().body());
        // Between the frustum through the inscribed and circumscribed squares of the circle.
        std::printf("loft: %s %s, added %.3f\n", last.typeName().c_str(),
                    last.state() == core::FeatureState::Ok ? "ok" : last.errorMessage().c_str(), after - before);
        ok = ok && last.typeName() == "Loft" && last.state() == core::FeatureState::Ok && after - before > 4000.0 &&
             after - before < 6200.0;
    }

    // Split the thin cup (centred on y = 0) along the XZ plane, then join the halves back
    // with Combine.
    {
        trigger("Home");
        QTest::qWait(300);
        const double before = kernel::volume(w.document().body());
        const int bodiesBefore = kernel::solidCount(w.document().body());
        trigger("Split &Body");
        QTest::qWait(300);
        QDialog* splitPanel = panelTitled("Split Body");
        splitPanel->findChildren<QComboBox*>().at(0)->setCurrentIndex(0); // clicks pick bodies
        click(at(-113.3, -6.75, 5));                                      // the cup's outer wall
        QTest::qWait(200);
        click(at(30, 0, 90)); // the XZ origin plane, where nothing is in front of it
        QTest::qWait(400);
        screenshot("9j-split");
        accept(splitPanel);
        const int bodiesSplit = kernel::solidCount(w.document().body());
        const double volumeSplit = kernel::volume(w.document().body());

        trigger("C&ombine");
        QTest::qWait(300);
        QDialog* combinePanel = panelTitled("Combine");
        click(at(-113.3, -6.75, 5)); // target: the -y half
        QTest::qWait(200);
        click(at(-120, 8.1, 10)); // tool: the +y half's rim
        QTest::qWait(400);
        accept(combinePanel);
        const int bodiesJoined = kernel::solidCount(w.document().body());
        std::printf("split: %d -> %d bodies; combine: %d bodies; volume %.3f, %.3f, %.3f\n", bodiesBefore, bodiesSplit,
                    bodiesJoined, before, volumeSplit, kernel::volume(w.document().body()));
        ok = ok && bodiesSplit == bodiesBefore + 1 && bodiesJoined == bodiesBefore && near(volumeSplit, before, 1e-6) &&
             near(kernel::volume(w.document().body()), before, 1e-6);
    }

    // Navigation bar: Look At a face, then the visual styles.
    {
        trigger("Home");
        QTest::qWait(300);
        trigger("Look At");
        click(at(10, 5, 20));
        QTest::qWait(300);
        const bool looked = window->viewport()->navMode() == viewer::OcctViewport::NavMode::None;
        screenshot("9g-look-at");
        window->viewport()->setVisualStyle(viewer::OcctViewport::VisualStyle::Wireframe);
        trigger("Home");
        QTest::qWait(300);
        screenshot("9h-wireframe");
        window->viewport()->setVisualStyle(viewer::OcctViewport::VisualStyle::ShadedWithEdges);
        std::printf("look at %s\n", looked ? "worked" : "FAILED");
        ok = ok && looked;
    }
    // Draft the plate's +x end face 3 degrees from the XY plane (picked first, then the face).
    {
        trigger("Home");
        QTest::qWait(300);
        const double before = kernel::volume(w.document().body());
        trigger("&Draft");
        QTest::qWait(300);
        QDialog* draftPanel = panelTitled("Draft");
        click(at(20, -80, 0)); // the XY origin plane, clear of the bodies
        QTest::qWait(200);
        click(at(50, 12.5, 10)); // the plate's end face
        QTest::qWait(400);
        screenshot("9l-draft");
        accept(draftPanel);
        const auto& tl4 = w.document().timeline();
        const auto& last = tl4.at(tl4.size() - 1);
        const double after = kernel::volume(w.document().body());
        std::printf("draft: %s %s, volume change %.3f\n", last.typeName().c_str(),
                    last.state() == core::FeatureState::Ok ? "ok" : last.errorMessage().c_str(), after - before);
        ok = ok && last.typeName() == "Draft" && last.state() == core::FeatureState::Ok && std::abs(after - before) > 1.0;
    }

    // Measure: the plate's top and the loft's top are both flat and level.
    {
        trigger("Home");
        QTest::qWait(300);
        trigger("Measure");
        QTest::qWait(300);
        QDialog* measurePanel = panelTitled("Measure");
        click(at(30, 20, 20));
        QTest::qWait(200);
        click(at(60, -60, 25));
        QTest::qWait(300);
        screenshot("9k-measure");
        QString angle;
        QString size;
        for (QLabel* l : measurePanel->findChildren<QLabel*>()) {
            if (l->text().endsWith(QString::fromUtf8("\u00B0"))) {
                angle = l->text();
            }
        }
        std::printf("measure: angle %s\n", qPrintable(angle));
        ok = ok && angle == QString::fromUtf8("0.00\u00B0");
        const std::size_t features = w.document().timeline().size();
        accept(measurePanel);
        ok = ok && w.document().timeline().size() == features; // measuring adds nothing
        (void)size;
    }
    // Section Analysis on the XZ plane, then off again.
    {
        trigger("Home");
        QTest::qWait(300);
        trigger("Section Analysis");
        QTest::qWait(300);
        QDialog* sectionPanel = panelTitled("Section Analysis");
        click(at(30, 0, 90)); // the XZ origin plane, where nothing is in front of it
        QTest::qWait(400);
        accept(sectionPanel);
        QTest::qWait(300);
        screenshot("9m-section");
        const bool on = window->viewport()->hasSection();
        trigger("Section Analysis");
        QTest::qWait(200);
        std::printf("section: %s, then %s\n", on ? "on" : "NOT ON", window->viewport()->hasSection() ? "STILL ON" : "off");
        ok = ok && on && !window->viewport()->hasSection();
    }
    // Coil: a spring round a new 20 mm circle on XY.
    {
        trigger("Home");
        trigger("XY plane (top)");
        QTest::qWait(300);
        trigger("Circle");
        click(at(100, 60));
        hover(window->viewport(), at(106, 60));
        typeValues({"20"});
        clickFinish();
        QTest::qWait(300);
        trigger("Home");
        QTest::qWait(300);
        const int bodies = kernel::solidCount(w.document().body());
        trigger("C&oil");
        QTest::qWait(300);
        QDialog* coilPanel = panelTitled("Coil");
        click(at(110, 60, 0)); // on the circle
        QTest::qWait(400);
        window->viewport()->fitAll();
        screenshot("9o-coil");
        accept(coilPanel);
        const auto& tl5 = w.document().timeline();
        const auto& last = tl5.at(tl5.size() - 1);
        std::printf("coil: %s %s, %d -> %d bodies\n", last.typeName().c_str(),
                    last.state() == core::FeatureState::Ok ? "ok" : last.errorMessage().c_str(), bodies,
                    kernel::solidCount(w.document().body()));
        ok = ok && last.typeName() == "Coil" && last.state() == core::FeatureState::Ok &&
             kernel::solidCount(w.document().body()) == bodies + 1;
    }

    // Thread: a 10 mm shaft, 15 tall, threaded M10 x 1.5 over its whole length.
    {
        trigger("Home");
        trigger("XY plane (top)");
        QTest::qWait(300);
        trigger("Circle");
        click(at(140, 0));
        hover(window->viewport(), at(145, 0));
        typeValues({"10"});
        clickFinish();
        QTest::qWait(300);
        trigger("&Extrude");
        QTest::qWait(300);
        QDialog* shaftPanel = panelTitled("Extrude");
        shaftPanel->findChildren<QDoubleSpinBox*>().at(0)->setValue(15.0);
        for (QComboBox* op : shaftPanel->findChildren<QComboBox*>()) {
            if (op->findText("New body") >= 0) {
                op->setCurrentIndex(op->findText("New body"));
            }
        }
        QTest::qWait(300);
        accept(shaftPanel);
        trigger("Home");
        QTest::qWait(300);
        const double before = kernel::volume(w.document().body());
        trigger("&Thread");
        QTest::qWait(300);
        QDialog* threadPanel = panelTitled("Thread");
        const double s45 = 5.0 * std::sqrt(0.5);
        click(at(140 + s45, -s45, 7)); // the shaft's side, facing the camera
        QTest::qWait(600);
        QString size;
        for (QLabel* l : threadPanel->findChildren<QLabel*>()) {
            if (l->text().startsWith("M")) {
                size = l->text();
            }
        }
        // Not the full length: `wall / 4` (7.1 mm), kept linked to the parameter.
        for (QComboBox* c : threadPanel->findChildren<QComboBox*>()) {
            if (c->findText("No") >= 0) {
                c->setCurrentIndex(c->findText("No"));
            }
        }
        QTest::qWait(200);
        QLineEdit* lengthEdit = threadPanel->findChildren<QDoubleSpinBox*>().at(1)->findChild<QLineEdit*>();
        lengthEdit->selectAll();
        QTest::keyClicks(lengthEdit, "wall / 4");
        // What Tab does when the box has focus (the test window may not get it).
        static_cast<QAbstractSpinBox*>(lengthEdit->parentWidget())->interpretText();
        QTest::qWait(600);
        const QString shown = lengthEdit->text();
        screenshot("9p-thread");
        accept(threadPanel);
        const auto& tl6 = w.document().timeline();
        const auto& last = tl6.at(tl6.size() - 1);
        const double removed = before - kernel::volume(w.document().body());
        const auto linked = last.expressions();
        const auto* threadFeature = dynamic_cast<const features::ThreadFeature*>(&last);
        std::printf("thread: %s %s, size '%s', removed %.1f mm3 (about 90), length box '%s', linked %s, length %.3f\n",
                    last.typeName().c_str(), last.state() == core::FeatureState::Ok ? "ok" : last.errorMessage().c_str(),
                    qPrintable(size), removed, qPrintable(shown),
                    linked.count("Length") != 0 ? linked.at("Length").c_str() : "NOT LINKED",
                    threadFeature != nullptr ? threadFeature->params().length : -1.0);
        ok = ok && last.typeName() == "Thread" && last.state() == core::FeatureState::Ok &&
             size.startsWith("M10 x 1.5") && removed > 60.0 && removed < 130.0 && shown == "wall / 4" &&
             linked.count("Length") != 0 && linked.at("Length") == "wall / 4" && threadFeature != nullptr &&
             near(threadFeature->params().length, 7.1, 1e-9);
    }

    // Tangent Plane: touching the threaded shaft's side, turned 90 degrees about its axis.
    {
        trigger("Home");
        QTest::qWait(300);
        trigger("&Tangent Plane");
        QTest::qWait(300);
        QDialog* tangentPanel = panelTitled("Tangent Plane");
        const double s45 = 5.0 * std::sqrt(0.5);
        click(at(140 + s45, -s45, 12)); // above the thread, on the plain shaft
        QTest::qWait(300);
        tangentPanel->findChildren<QDoubleSpinBox*>().at(0)->setValue(90.0);
        QTest::qWait(300);
        screenshot("9q-tangent-plane");
        accept(tangentPanel);
        const auto& tl7 = w.document().timeline();
        const auto* plane = dynamic_cast<const features::ConstructionPlaneFeature*>(&tl7.at(tl7.size() - 1));
        // The shaft's centre was clicked, so measure from the axis the plane picked up
        // (near x = 140), which is vertical with the shaft's 5 mm radius.
        const kernel::Plane pl = plane != nullptr ? plane->plane() : kernel::Plane::xy();
        const kernel::Point3 axis = plane != nullptr ? plane->params().axisOrigin.value_or(kernel::Point3{})
                                                     : kernel::Point3{};
        const double radius = plane != nullptr ? plane->params().radius : 0.0;
        const double radial = std::hypot(pl.origin.x - axis.x, pl.origin.y - axis.y);
        const double square = (pl.origin.x - axis.x) * pl.normal.x + (pl.origin.y - axis.y) * pl.normal.y;
        std::printf("tangent plane: %s, radius %.3f, axis at (%.2f, %.2f), %.3f from it, normal radial %.3f\n",
                    plane != nullptr && plane->state() == core::FeatureState::Ok ? "ok" : "MISSING", radius, axis.x,
                    axis.y, radial, square);
        ok = ok && plane != nullptr && plane->state() == core::FeatureState::Ok && near(radius, 5.0, 1e-6) &&
             std::abs(axis.x - 140.0) < 1.0 && std::abs(axis.y) < 1.0 && near(radial, 5.0, 1e-6) &&
             near(square, 5.0, 1e-6);
    }

    // Axis Through Cylinder: down the shaft; Circular Pattern then offers it.
    {
        trigger("Axis Through &Cylinder");
        QTest::qWait(300);
        QDialog* axisPanel = panelTitled("Axis Through Cylinder");
        const double s45 = 5.0 * std::sqrt(0.5);
        click(at(140 + s45, -s45, 12));
        QTest::qWait(300);
        screenshot("9r-axis");
        accept(axisPanel);
        const auto& tl8 = w.document().timeline();
        const auto* axis = dynamic_cast<const features::ConstructionAxisFeature*>(&tl8.at(tl8.size() - 1));
        const bool found = axis != nullptr && axis->state() == core::FeatureState::Ok && axis->axis().has_value();
        const kernel::Line3 line = found ? *axis->axis() : kernel::Line3{};
        std::printf("axis: %s, through (%.2f, %.2f), direction z %.3f\n", found ? "ok" : "MISSING", line.origin.x,
                    line.origin.y, line.direction.z);
        ok = ok && found && std::abs(line.origin.x - 140.0) < 1.0 && std::abs(line.origin.y) < 1.0 &&
             near(std::abs(line.direction.z), 1.0, 1e-9);
        trigger("Circular Pattern");
        QTest::qWait(300);
        QDialog* circularPanel = panelTitled("Circular Pattern");
        bool offered = false;
        for (QComboBox* c : circularPanel->findChildren<QComboBox*>()) {
            offered = offered || (axis != nullptr && c->findText(QString::fromStdString(axis->name())) >= 0);
        }
        std::printf("circular pattern offers the axis: %s\n", offered ? "yes" : "NO");
        ok = ok && offered;
        circularPanel->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel)->click();
        QTest::qWait(300);
    }

    // Appearance: the raised copy of the plate in polished brass.
    {
        trigger("Home");
        QTest::qWait(300);
        trigger("Appea&rance...");
        QTest::qWait(300);
        QDialog* lookPanel = panelTitled("Appearance");
        auto* material = lookPanel->findChildren<QComboBox*>().at(0);
        material->setCurrentIndex(material->findText("Brass - Polished"));
        click(at(0, 12.5, 60));
        QTest::qWait(300);
        accept(lookPanel);
        screenshot("9n-appearance");
        std::printf("appearance: %zu applied\n", w.document().appearances().size());
        ok = ok && w.document().appearances().size() == 1;
    }
    // Properties of the brass plate: its mass at brass's density.
    {
        trigger("Properties");
        QTest::qWait(300);
        QDialog* propsPanel = panelTitled("Properties");
        click(at(0, 12.5, 60));
        QTest::qWait(300);
        QString material;
        QString mass;
        for (QLabel* l : propsPanel->findChildren<QLabel*>()) {
            if (l->text().startsWith("Brass")) {
                material = l->text();
            }
            if (l->text().endsWith(" g") || l->text().endsWith(" kg")) {
                mass = l->text();
            }
        }
        screenshot("9s-properties");
        accept(propsPanel);
        std::printf("properties: material '%s', mass '%s'\n", qPrintable(material), qPrintable(mass));
        ok = ok && material == "Brass - Polished" && !mass.isEmpty();
    }
    // Rectangular Pattern of bodies: the threaded shaft twice along X, 30 apart.
    {
        const kernel::Shape before = w.document().body();
        const int solidsBefore = kernel::solidCount(before);
        const double s45 = 5.0 * std::sqrt(0.5);
        const kernel::Point3 onShaft{140 + s45, -s45, 12};
        const auto shaft = kernel::solidAt(before, onShaft, 0.5);
        const double shaftVolume = shaft ? kernel::volume(kernel::solidsOf(before)[static_cast<std::size_t>(*shaft)]) : 0.0;
        trigger("Rectangular Pattern");
        QTest::qWait(300);
        QDialog* bodyPattern = panelTitled("Rectangular Pattern");
        for (QComboBox* c : bodyPattern->findChildren<QComboBox*>()) {
            if (c->findText("Bodies") >= 0 && c->findText("Features") >= 0) {
                c->setCurrentIndex(c->findText("Bodies"));
            }
        }
        QTest::qWait(300);
        click(at(onShaft.x, onShaft.y, onShaft.z));
        QTest::qWait(300);
        bodyPattern->findChildren<QSpinBox*>().at(0)->setValue(2);
        bodyPattern->findChildren<QDoubleSpinBox*>().at(0)->setValue(30.0);
        QTest::qWait(400);
        screenshot("9t-body-pattern");
        accept(bodyPattern);
        const kernel::Shape after = w.document().body();
        const double added = kernel::volume(after) - kernel::volume(before);
        std::printf("body pattern: %d -> %d bodies, added %.3f (expected %.3f)\n", solidsBefore,
                    kernel::solidCount(after), added, shaftVolume);
        ok = ok && shaft && kernel::solidCount(after) == solidsBefore + 1 && near(added, shaftVolume, 1e-4) &&
             kernel::solidAt(after, {onShaft.x + 30.0, onShaft.y, onShaft.z}, 0.5).has_value();
    }
    // Create > Cylinder from its fields, then a Sphere placed by clicking the cylinder's top
    // face and joined to it (its upper half shows).
    {
        const kernel::Shape before = w.document().body();
        trigger("Cylinder");
        QTest::qWait(300);
        QDialog* cylinderPanel = panelTitled("Cylinder");
        auto cylSpins = cylinderPanel->findChildren<QDoubleSpinBox*>();
        cylSpins.at(0)->setValue(8.0);   // diameter
        cylSpins.at(1)->setValue(12.0);  // height
        cylSpins.at(2)->setValue(300.0); // x: in front of the origin planes from the home view
        cylSpins.at(3)->setValue(-300.0); // y
        QTest::qWait(300);
        screenshot("9u-cylinder");
        accept(cylinderPanel);
        const double cylinder = kernel::volume(w.document().body()) - kernel::volume(before);
        trigger("Fit");
        QTest::qWait(400);
        trigger("Sphere");
        QTest::qWait(300);
        QDialog* spherePanel = panelTitled("Sphere");
        click(at(300.0, -300.0, 12.0));
        QTest::qWait(300);
        auto sphereSpins = spherePanel->findChildren<QDoubleSpinBox*>();
        sphereSpins.at(0)->setValue(4.0); // small enough to stay inside, wherever on the face the click lands
        for (QComboBox* c : spherePanel->findChildren<QComboBox*>()) {
            if (c->findText("New body") >= 0) {
                c->setCurrentIndex(c->findText("Join"));
            }
        }
        const kernel::Point3 centre{sphereSpins.at(1)->value(), sphereSpins.at(2)->value(), sphereSpins.at(3)->value()};
        QTest::qWait(300);
        screenshot("9v-sphere");
        accept(spherePanel);
        const kernel::Shape after = w.document().body();
        const double added = kernel::volume(after) - kernel::volume(before);
        const double expected = std::numbers::pi * 16.0 * 12.0 + 2.0 / 3.0 * std::numbers::pi * 8.0;
        std::printf("primitives: cylinder %.3f (%.3f), sphere at (%.2f, %.2f, %.2f), added %.3f (%.3f), %d -> %d bodies\n",
                    cylinder, std::numbers::pi * 16.0 * 12.0, centre.x, centre.y, centre.z, added, expected,
                    kernel::solidCount(before), kernel::solidCount(after));
        ok = ok && near(added, expected, 1e-4) && kernel::solidCount(after) == kernel::solidCount(before) + 1 &&
             std::abs(centre.x - 300.0) < 1.5 && std::abs(centre.y + 300.0) < 1.5 && std::abs(centre.z - 12.0) < 1e-3;
    }
    // Thicken: the cylinder's side, 1 mm outwards, as a new body (a tube around it).
    {
        const kernel::Shape before = w.document().body();
        trigger("Home");
        trigger("Fit");
        QTest::qWait(400);
        trigger("T&hicken");
        QTest::qWait(300);
        QDialog* thickenPanel = panelTitled("Thicken");
        const double s45 = 4.0 * std::sqrt(0.5);
        click(at(300.0 + s45, -300.0 - s45, 6.0)); // the side facing the camera
        QTest::qWait(300);
        thickenPanel->findChildren<QDoubleSpinBox*>().at(0)->setValue(1.0);
        QTest::qWait(600);
        screenshot("9x-thicken");
        accept(thickenPanel);
        const auto& tlT = w.document().timeline();
        const auto& last = tlT.at(tlT.size() - 1);
        const kernel::Shape after = w.document().body();
        const double added = kernel::volume(after) - kernel::volume(before);
        const double expected = std::numbers::pi * (25.0 - 16.0) * 12.0;
        std::printf("thicken: %s %s, added %.3f (%.3f), %d -> %d bodies\n", last.typeName().c_str(),
                    last.state() == core::FeatureState::Ok ? "ok" : last.errorMessage().c_str(), added, expected,
                    kernel::solidCount(before), kernel::solidCount(after));
        ok = ok && last.typeName() == "Thicken" && last.state() == core::FeatureState::Ok &&
             near(added, expected, 1e-3) && kernel::solidCount(after) == kernel::solidCount(before) + 1;
    }
    // Web: two 5 x 20 x 10 walls 35 apart, a line drawn between them on XY; the web
    // stretches both free ends to the walls: 35 long, 2 thick, 10 up.
    {
        for (const double x : {200.0, 240.0}) {
            trigger("Box");
            QTest::qWait(300);
            QDialog* boxPanel = panelTitled("Box");
            auto boxSpins = boxPanel->findChildren<QDoubleSpinBox*>();
            boxSpins.at(0)->setValue(5.0);
            boxSpins.at(1)->setValue(20.0);
            boxSpins.at(2)->setValue(10.0);
            boxSpins.at(3)->setValue(x);
            boxSpins.at(4)->setValue(-210.0);
            boxSpins.at(5)->setValue(0.0);
            QTest::qWait(300);
            accept(boxPanel);
        }
        trigger("Home");
        trigger("XY plane (top)");
        QTest::qWait(300);
        trigger("Line");
        click(at(215, -200));
        click(at(230, -200));
        trigger("Line");
        clickFinish();
        QTest::qWait(300);
        const double before = kernel::volume(w.document().body());
        trigger("Home");
        QTest::qWait(300);
        trigger("&Web");
        QTest::qWait(300);
        QDialog* webPanel = panelTitled("Web");
        click(at(222.5, -200, 0));
        QTest::qWait(600);
        screenshot("9y-web");
        accept(webPanel);
        const auto& tlW = w.document().timeline();
        const auto& last = tlW.at(tlW.size() - 1);
        const double added = kernel::volume(w.document().body()) - before;
        std::printf("web: %s %s, added %.3f (700)\n", last.typeName().c_str(),
                    last.state() == core::FeatureState::Ok ? "ok" : last.errorMessage().c_str(), added);
        ok = ok && last.typeName() == "Web" && last.state() == core::FeatureState::Ok && near(added, 700.0, 1e-4);
    }
    // Sketch Circular Pattern: an 80 mm circle at (150, -250) ringed four times about the
    // origin. The copies are tied to the original, so they stay put when re-solved.
    {
        trigger("Home");
        trigger("XY plane (top)");
        QTest::qWait(300);
        trigger("Circle");
        click(at(150, -250));
        hover(window->viewport(), at(190, -250));
        typeValues({"80"});
        QTest::qWait(300);
        trigger("Circular Pattern");
        QTest::qWait(300);
        QDialog* ringPanel = panelTitled("Circular Pattern");
        click(at(150, -210)); // on the circle (a click on its centre would set the pattern's centre)
        QTest::qWait(300);
        ringPanel->findChildren<QSpinBox*>().at(0)->setValue(4);
        QTest::qWait(300);
        screenshot("9w-sketch-circular-pattern");
        accept(ringPanel);
        clickFinish();
        QTest::qWait(300);
        const auto& ringTl = w.document().timeline();
        const auto* ringSketch = dynamic_cast<const features::SketchFeature*>(&ringTl.at(ringTl.size() - 1));
        int circles = 0;
        int patterned = 0;
        bool placed = false;
        if (ringSketch != nullptr) {
            const sketch::Sketch& sk = ringSketch->sketch();
            std::optional<sketch::Vec2> first;
            for (int g = 0; g < sk.geometryCount(); ++g) {
                if (sk.geometry(g).type == sketch::GeomType::Circle) {
                    ++circles;
                    const sketch::Vec2 c = sk.geometry(g).c;
                    if (!first) {
                        first = c; // the original, drawn by clicking near (150, -250)
                    }
                    // The copy a quarter turn on.
                    placed = placed || (std::abs(c.x + first->y) < 1e-6 && std::abs(c.y - first->x) < 1e-6);
                }
            }
            for (const sketch::Constraint& c : sk.constraints()) {
                patterned += c.type == sketch::ConstraintType::Pattern ? 1 : 0;
            }
        }
        std::printf("sketch circular pattern: %d circles (4), %d pattern constraints (3), quarter-turn copy %s\n",
                    circles, patterned, placed ? "placed" : "missing");
        ok = ok && circles == 4 && patterned == 3 && placed;
    }
    const double savedVolume = kernel::volume(w.document().body());

    // Save, reopen, and check the design rebuilds the same.
    const QString file = QDir::temp().filePath("fission540-smoke.f540");
    io::saveDesign(w.document(), file.toStdString());
    if (!w.openFile(file)) {
        ok = false;
    }
    QTest::qWait(400);
    const double reopened = kernel::volume(w.document().body());
    std::printf("reopened %.3f, %zu features\n", reopened, w.document().timeline().size());
    ok = ok && near(reopened, savedVolume, 1e-9) && w.document().timeline().size() == 37 &&
         w.document().appearances().size() == 1;
    screenshot("8-reopened");
    QFile::remove(file);

    std::printf(ok ? "PASS\n" : "FAIL\n");
    return ok ? 0 : 1;
}
