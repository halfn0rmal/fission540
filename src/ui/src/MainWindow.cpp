#include "fission/ui/MainWindow.h"

#include "fission/features/PrimitiveFeature.h"
#include "fission/features/ExtrudeFeature.h"
#include "fission/features/ImportedBodyFeature.h"
#include "fission/features/SketchFeature.h"
#include "fission/io/DesignFile.h"
#include "fission/io/F3dImport.h"
#include "fission/kernel/Compound.h"
#include "fission/kernel/Modify.h"
#include "fission/kernel/Properties.h"
#include "fission/ui/ExtrudePanel.h"
#include "fission/ui/FeaturePanel.h"
#include "fission/ui/MarkingMenu.h"
#include "fission/ui/ParametersDialog.h"
#include "fission/ui/SketchEditor.h"
#include "fission/ui/Theme.h"
#include "fission/viewer/OcctViewport.h"

#include <QAction>
#include <QCloseEvent>
#include <QActionGroup>
#include <QComboBox>
#include <QCursor>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QLabel>
#include <QPainter>
#include <QHBoxLayout>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QStatusBar>
#include <QStringList>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <exception>
#include <memory>

namespace fission::ui {

using features::ConstructionAxisFeature;
using features::ConstructionPlaneFeature;
using features::MirrorFeature;
using features::MoveFeature;
using features::PressPullFeature;
using features::ThickenFeature;
using features::LoftFeature;
using features::CombineFeature;
using features::SplitBodyFeature;
using features::ScaleFeature;
using features::DraftFeature;
using features::ThreadFeature;
using features::SweepFeature;
using features::PipeFeature;
using features::RibFeature;
using features::CoilFeature;
using features::PrimitiveFeature;
using features::DressUpFeature;
using features::HoleFeature;
using features::PatternFeature;
using features::ExtrudeFeature;
using features::RevolveFeature;
using features::SketchFeature;
using sketch::ConstraintType;

namespace {

constexpr int kFeatureIdRole = Qt::UserRole + 1;
constexpr int kTimelineIndexRole = Qt::UserRole + 2; // feature index; absent on the marker

// One ribbon page, laid out like Fusion's: a strip of tab names over groups of icon
// buttons, each group titled underneath ("CREATE v") with a dropdown of all its commands.
class Ribbon {
public:
    Ribbon(QToolBar* bar, const QStringList& tabs, int activeTab) {
        bar->setProperty("ribbon", true);
        bar->setMovable(false);
        bar->setFloatable(false);
        auto* page = new QWidget(bar);
        auto* column = new QVBoxLayout(page);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(0);

        auto* tabStrip = new QWidget(page);
        tabStrip->setObjectName("ribbonTabs");
        tabStrip->setAttribute(Qt::WA_StyledBackground);
        auto* tabRow = new QHBoxLayout(tabStrip);
        tabRow->setContentsMargins(110, 0, 0, 0);
        tabRow->setSpacing(0);
        for (int i = 0; i < tabs.size(); ++i) {
            auto* label = new QLabel(tabs[i], tabStrip);
            label->setProperty("ribbonTab", i == activeTab ? "active" : "true");
            tabRow->addWidget(label);
        }
        tabRow->addStretch(1);
        column->addWidget(tabStrip);

        auto* groups = new QWidget(page);
        m_row = new QHBoxLayout(groups);
        m_row->setContentsMargins(8, 3, 8, 1);
        m_row->setSpacing(0);
        column->addWidget(groups);

        auto* workspace = new QToolButton(groups);
        workspace->setObjectName("workspace");
        workspace->setText(QObject::tr("DESIGN"));
        workspace->setPopupMode(QToolButton::InstantPopup);
        auto* wsMenu = new QMenu(workspace);
        QAction* design = wsMenu->addAction(QObject::tr("Design"));
        design->setCheckable(true);
        design->setChecked(true);
        workspace->setMenu(wsMenu);
        workspace->setFixedWidth(94);
        m_row->addWidget(workspace, 0, Qt::AlignVCenter);
        m_row->addSpacing(8);
        bar->addWidget(page);
    }

    // `buttons` get icon buttons; `menu` fills the dropdown (nullptr: separator; a QMenu's
    // menuAction() shows as a submenu). Returns the title button.
    QToolButton* group(const QString& title, const std::vector<QAction*>& buttons, const std::vector<QAction*>& menu,
                       const char* titleStyle = "true") {
        if (m_groups++ > 0) {
            auto* line = new QFrame();
            line->setFrameShape(QFrame::VLine);
            line->setProperty("ribbonDivider", true);
            m_row->addSpacing(4);
            m_row->addWidget(line);
            m_row->addSpacing(4);
        }
        auto* box = new QWidget();
        auto* column = new QVBoxLayout(box);
        column->setContentsMargins(2, 0, 2, 0);
        column->setSpacing(0);
        auto* icons = new QHBoxLayout();
        icons->setSpacing(1);
        for (QAction* a : buttons) {
            auto* b = new QToolButton(box);
            b->setDefaultAction(a);
            b->setProperty("ribbonTool", true);
            b->setToolButtonStyle(Qt::ToolButtonIconOnly);
            b->setIconSize(QSize(26, 26));
            b->setAutoRaise(true);
            icons->addWidget(b);
        }
        icons->addStretch(0);
        column->addLayout(icons);

        auto* titleButton = new QToolButton(box);
        titleButton->setText(title + QString::fromUtf8(" \u25BE"));
        titleButton->setProperty("ribbonGroup", titleStyle);
        auto* dropdown = new QMenu(titleButton);
        for (QAction* a : menu) {
            if (a == nullptr) {
                dropdown->addSeparator();
            } else {
                dropdown->addAction(a);
            }
        }
        titleButton->setMenu(dropdown);
        titleButton->setPopupMode(QToolButton::InstantPopup);
        column->addWidget(titleButton, 0, Qt::AlignHCenter);
        m_row->addWidget(box);
        return titleButton;
    }

    void finish() { m_row->addStretch(1); }

private:
    QHBoxLayout* m_row = nullptr;
    int m_groups = 0;
};

const QColor kSketchCurve(40, 70, 140);
const QColor kConstructionCurve(205, 120, 40);
const QColor kProfileIdle(255, 215, 150);
const QColor kProfileSelected(255, 140, 30);

// Whether a stored profile reference picks profile `index` of the sketch.
bool refersTo(const SketchFeature& sketch, const ExtrudeFeature::ProfileRef& ref, int index) {
    return kernel::findProfile(sketch.plane(), sketch.profiles(), ref.u, ref.v) == index;
}

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle(tr("Fission540"));
    resize(1400, 900);

    m_viewport = new viewer::OcctViewport(this);
    setCentralWidget(m_viewport);
    connect(m_viewport, &viewer::OcctViewport::clicked, this, &MainWindow::onViewportClicked);
    connect(m_viewport, &viewer::OcctViewport::rightClicked, this, [this](QPoint pos) {
        m_menuPos = m_viewport->mapToGlobal(pos);
        if (m_sketchEditor == nullptr) { // the sketch editor asks for its own menu
            showMarkingMenu(m_menuPos);
        }
    });

    createActions();
    createSketchToolbar();
    createBrowser();
    createTimeline();
    refreshPanels();
    updateTitle();
    resetHistory();
    FeaturePanel::setParameterLookup([this](const std::string& name) { return m_document.parameters().value(name); });
    statusBar()->showMessage(tr("Ready. Create Sketch to start a design."));
}

void MainWindow::updateTitle() {
    const QString name = m_path.isEmpty() ? tr("Untitled") : QFileInfo(m_path).completeBaseName();
    setWindowTitle(name + "[*] - " + tr("Fission540"));
    setWindowModified(m_dirty);
}

bool MainWindow::maybeSave() {
    if (m_sketchEditor != nullptr) {
        finishSketch();
    }
    if (m_extrudePanel != nullptr) {
        finishExtrude(false);
    }
    if (m_panel != nullptr) {
        finishCommand(false);
    }
    if (m_pickingPlane) {
        endPlanePick();
    }
    if (!m_dirty) {
        return true;
    }
    const auto answer = QMessageBox::question(
        this, tr("Unsaved changes"), tr("Save changes to %1?").arg(m_path.isEmpty() ? tr("this design") : QFileInfo(m_path).fileName()),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (answer == QMessageBox::Save) {
        return save();
    }
    return answer == QMessageBox::Discard;
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (maybeSave()) {
        event->accept();
    } else {
        event->ignore();
    }
}

void MainWindow::newDesign() {
    if (!maybeSave()) {
        return;
    }
    m_document = core::Document();
    m_extrudeParams = {};
    m_path.clear();
    m_loading = true;
    recompute();
    resetHistory();
    m_loading = false;
    m_dirty = false;
    updateTitle();
    m_viewport->homeView();
    statusBar()->showMessage(tr("New design"));
}

void MainWindow::openDesign() {
    if (!maybeSave()) {
        return;
    }
    const QString path = QFileDialog::getOpenFileName(this, tr("Open design"), QFileInfo(m_path).absolutePath(),
                                                      tr("Fission540 design (*.f540)"));
    if (!path.isEmpty()) {
        openFile(path);
    }
}

bool MainWindow::openFile(const QString& path) {
    core::Document loaded;
    try {
        io::loadDesign(path.toStdString(), loaded);
    } catch (const std::exception& e) {
        QMessageBox::critical(this, tr("Open failed"), tr("%1\n\n%2").arg(path, QString::fromUtf8(e.what())));
        return false;
    }
    m_document = std::move(loaded);
    m_extrudeParams = {};
    m_path = path;
    m_loading = true;
    recompute();
    m_loading = false;
    m_dirty = false;
    resetHistory();
    updateTitle();
    m_viewport->homeView();
    return true;
}

bool MainWindow::save() {
    if (m_sketchEditor != nullptr) {
        finishSketch();
    }
    return m_path.isEmpty() ? saveAs() : saveTo(m_path);
}

bool MainWindow::saveAs() {
    QString path = QFileDialog::getSaveFileName(this, tr("Save design"),
                                                m_path.isEmpty() ? tr("Untitled.f540") : m_path,
                                                tr("Fission540 design (*.f540)"));
    if (path.isEmpty()) {
        return false;
    }
    if (!path.endsWith(".f540", Qt::CaseInsensitive)) {
        path += ".f540";
    }
    return saveTo(path);
}

bool MainWindow::saveTo(const QString& path) {
    try {
        io::saveDesign(m_document, path.toStdString());
    } catch (const std::exception& e) {
        QMessageBox::critical(this, tr("Save failed"), QString::fromUtf8(e.what()));
        return false;
    }
    m_path = path;
    m_dirty = false;
    updateTitle();
    refreshPanels();
    statusBar()->showMessage(tr("Saved %1").arg(path), 5000);
    return true;
}

MainWindow::~MainWindow() {
    delete m_sketchEditor;
    m_sketchEditor = nullptr;
}

void MainWindow::createActions() {
    auto* fileMenu = menuBar()->addMenu(tr("&File"));
    QAction* newAction = fileMenu->addAction(tr("&New"));
    newAction->setShortcut(QKeySequence::New);
    connect(newAction, &QAction::triggered, this, &MainWindow::newDesign);
    QAction* openAction = fileMenu->addAction(tr("&Open..."));
    openAction->setShortcut(QKeySequence::Open);
    connect(openAction, &QAction::triggered, this, &MainWindow::openDesign);
    QAction* saveAction = fileMenu->addAction(tr("&Save"));
    saveAction->setShortcut(QKeySequence::Save);
    connect(saveAction, &QAction::triggered, this, &MainWindow::save);
    QAction* saveAsAction = fileMenu->addAction(tr("Save &As..."));
    saveAsAction->setShortcut(QKeySequence::SaveAs);
    connect(saveAsAction, &QAction::triggered, this, &MainWindow::saveAs);
    fileMenu->addSeparator();
    QAction* importAction = fileMenu->addAction(icon("import"), tr("&Import..."));
    importAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_I));
    connect(importAction, &QAction::triggered, this, &MainWindow::importFile);
    fileMenu->addSeparator();
    QAction* quit = fileMenu->addAction(tr("&Quit"));
    quit->setShortcut(QKeySequence::Quit);
    connect(quit, &QAction::triggered, this, &QWidget::close);

    auto* toolbar = addToolBar(tr("Design"));
    m_designToolbar = toolbar;
    toolbar->setObjectName("design");

    auto* createMenu = menuBar()->addMenu(tr("&Create"));

    // Sketch: pick a plane.
    auto* sketchMenu = createMenu->addMenu(tr("Create &Sketch"));
    struct PlaneChoice {
        QString label;
        kernel::Plane plane;
        std::string name;
    };
    const PlaneChoice planes[] = {
        {tr("XY plane (top)"), kernel::Plane::xy(), "XY"},
        {tr("XZ plane (front)"), kernel::Plane::xz(), "XZ"},
        {tr("YZ plane (right)"), kernel::Plane::yz(), "YZ"},
    };
    for (const PlaneChoice& choice : planes) {
        QAction* a = sketchMenu->addAction(choice.label);
        const kernel::Plane plane = choice.plane;
        const std::string name = choice.name;
        connect(a, &QAction::triggered, this, [this, plane, name] { createSketch(plane, name); });
    }
    sketchMenu->addSeparator();
    QAction* onFace = sketchMenu->addAction(tr("On a plane or face..."));
    connect(onFace, &QAction::triggered, this, &MainWindow::pickSketchPlane);
    QAction* sketchButton = new QAction(icon("sketch"), tr("Create Sketch"), this);
    addAction(sketchButton);
    sketchButton->setToolTip(tr("Click an origin plane or a flat face to sketch on"));
    connect(sketchButton, &QAction::triggered, this, &MainWindow::pickSketchPlane);
    m_modelActions.push_back(sketchMenu->menuAction());
    m_modelActions.push_back(sketchButton);

    QAction* extrude = createMenu->addAction(tr("&Extrude"));
    extrude->setShortcut(QKeySequence(Qt::Key_E));
    extrude->setToolTip(tr("Extrude sketch profiles (E)"));
    connect(extrude, &QAction::triggered, this, [this] { startExtrude(); });
    extrude->setIcon(icon("extrude"));
    m_modelActions.push_back(extrude);

    QAction* revolve = createMenu->addAction(icon("revolve"), tr("&Revolve"));
    revolve->setToolTip(tr("Revolve sketch profiles around an axis"));
    connect(revolve, &QAction::triggered, this, [this] { startRevolve(); });
    m_modelActions.push_back(revolve);

    QAction* sweep = createMenu->addAction(icon("sweep"), tr("S&weep"));
    sweep->setToolTip(tr("Carry a profile along a path of sketch curves"));
    connect(sweep, &QAction::triggered, this, [this] { startSweep(); });
    QAction* loft = createMenu->addAction(icon("loft"), tr("&Loft"));
    loft->setToolTip(tr("A solid through two or more profiles"));
    connect(loft, &QAction::triggered, this, [this] { startLoft(); });
    QAction* ribAction = createMenu->addAction(icon("rib"), tr("&Rib"));
    ribAction->setToolTip(tr("A stiffening wall from an open sketch curve to the body"));
    connect(ribAction, &QAction::triggered, this, [this] { startRib(RibFeature::Kind::Rib); });
    QAction* webAction = createMenu->addAction(icon("web"), tr("&Web"));
    webAction->setToolTip(tr("Thin walls along sketch curves, stretched to meet the body"));
    connect(webAction, &QAction::triggered, this, [this] { startRib(RibFeature::Kind::Web); });
    QAction* pipeAction = createMenu->addAction(icon("pipe"), tr("&Pipe"));
    pipeAction->setToolTip(tr("A round (or hollow) tube along sketch curves"));
    connect(pipeAction, &QAction::triggered, this, [this] { startPipe(); });
    QAction* coilAction = createMenu->addAction(icon("coil"), tr("C&oil"));
    coilAction->setToolTip(tr("A spring around a sketch circle"));
    connect(coilAction, &QAction::triggered, this, [this] { startCoil(); });
    QAction* threadAction = createMenu->addAction(icon("thread"), tr("&Thread"));
    threadAction->setToolTip(tr("Cut a metric thread into a shaft or hole"));
    connect(threadAction, &QAction::triggered, this, [this] { startThread(); });
    for (QAction* a : {sweep, loft, ribAction, webAction, pipeAction, coilAction, threadAction}) {
        m_modelActions.push_back(a);
    }

    QAction* hole = createMenu->addAction(icon("hole"), tr("&Hole"));
    hole->setShortcut(QKeySequence(Qt::Key_H));
    hole->setToolTip(tr("Holes at the points of a sketch (H)"));
    connect(hole, &QAction::triggered, this, [this] { startHole(); });
    auto* patternMenu = createMenu->addMenu(icon("rectPattern"), tr("&Pattern"));
    QAction* rectPattern = patternMenu->addAction(icon("rectPattern"), tr("Rectangular Pattern"));
    rectPattern->setToolTip(tr("Repeat a feature in rows and columns"));
    connect(rectPattern, &QAction::triggered, this, [this] { startPattern(PatternFeature::Kind::Rectangular); });
    QAction* circPattern = patternMenu->addAction(icon("circPattern"), tr("Circular Pattern"));
    circPattern->setToolTip(tr("Repeat a feature around an axis"));
    connect(circPattern, &QAction::triggered, this, [this] { startPattern(PatternFeature::Kind::Circular); });
    for (QAction* a : {hole, rectPattern, circPattern, patternMenu->menuAction()}) {
        m_modelActions.push_back(a);
    }

    createMenu->addSeparator();
    auto primitive = [&](PrimitiveFeature::Kind kind, const char* iconName, const QString& tip) {
        QAction* a = createMenu->addAction(icon(iconName), tr(PrimitiveFeature::kindName(kind)));
        a->setToolTip(tip);
        connect(a, &QAction::triggered, this, [this, kind] { startPrimitive(kind); });
        m_modelActions.push_back(a);
        return a;
    };
    QAction* box = primitive(PrimitiveFeature::Kind::Box, "box", tr("A box from a corner"));
    QAction* cylinder = primitive(PrimitiveFeature::Kind::Cylinder, "cylinder", tr("A cylinder standing on a plane"));
    QAction* sphere = primitive(PrimitiveFeature::Kind::Sphere, "sphere", tr("A sphere about a centre"));
    QAction* torus = primitive(PrimitiveFeature::Kind::Torus, "torus", tr("A ring with a round section"));
    auto* modifyMenu = menuBar()->addMenu(tr("&Modify"));
    QAction* fillet = modifyMenu->addAction(icon("fillet"), tr("&Fillet"));
    fillet->setShortcut(QKeySequence(Qt::Key_F));
    fillet->setToolTip(tr("Round edges (F)"));
    connect(fillet, &QAction::triggered, this, [this] { startDressUp(DressUpFeature::Kind::Fillet); });
    QAction* chamfer = modifyMenu->addAction(icon("chamfer"), tr("&Chamfer"));
    chamfer->setToolTip(tr("Bevel edges"));
    connect(chamfer, &QAction::triggered, this, [this] { startDressUp(DressUpFeature::Kind::Chamfer); });
    QAction* shell = modifyMenu->addAction(icon("shell"), tr("&Shell"));
    shell->setToolTip(tr("Hollow the body, opening the faces you pick"));
    connect(shell, &QAction::triggered, this, [this] { startDressUp(DressUpFeature::Kind::Shell); });
    QAction* parameters = modifyMenu->addAction(icon("parameters"), tr("Change P&arameters..."));
    parameters->setToolTip(tr("Named values that sketch dimensions can use"));
    connect(parameters, &QAction::triggered, this, &MainWindow::editParameters);
    m_modelActions.push_back(parameters);
    modifyMenu->addSeparator();
    QAction* pressPull = modifyMenu->addAction(icon("pressPull"), tr("&Press Pull"));
    pressPull->setShortcut(QKeySequence(Qt::Key_Q));
    pressPull->setToolTip(tr("Push or pull faces (Q)"));
    connect(pressPull, &QAction::triggered, this, [this] { startPressPull(); });
    modifyMenu->addSeparator();
    QAction* move = modifyMenu->addAction(icon("move"), tr("&Move/Copy"));
    move->setShortcut(QKeySequence(Qt::Key_M));
    move->setToolTip(tr("Move, turn or copy bodies (M)"));
    connect(move, &QAction::triggered, this, [this] { startMove(); });
    QAction* draftAction = modifyMenu->addAction(icon("draft"), tr("&Draft"));
    draftAction->setToolTip(tr("Tilt faces for moulding, from a pull plane"));
    connect(draftAction, &QAction::triggered, this, [this] { startDraft(); });
    m_modelActions.push_back(draftAction);
    connect(draftAction, &QAction::triggered, this, [this, draftAction] { m_lastModelCommand = draftAction; });
    QAction* appearance = modifyMenu->addAction(icon("appearance"), tr("Appea&rance..."));
    appearance->setShortcut(QKeySequence(Qt::Key_A | Qt::SHIFT));
    appearance->setToolTip(tr("Show bodies in a material (Shift+A)"));
    connect(appearance, &QAction::triggered, this, &MainWindow::startAppearance);
    m_modelActions.push_back(appearance);
    QAction* combine = modifyMenu->addAction(icon("combine"), tr("C&ombine"));
    combine->setToolTip(tr("Join, cut or intersect bodies"));
    connect(combine, &QAction::triggered, this, [this] { startCombine(); });
    QAction* splitBody = modifyMenu->addAction(icon("splitBody"), tr("Split &Body"));
    splitBody->setToolTip(tr("Cut bodies in two along a plane"));
    connect(splitBody, &QAction::triggered, this, [this] { startSplit(); });
    QAction* scale = modifyMenu->addAction(icon("scale"), tr("Sc&ale"));
    scale->setToolTip(tr("Scale bodies"));
    connect(scale, &QAction::triggered, this, [this] { startScale(); });
    for (QAction* a : {combine, splitBody, scale}) {
        m_modelActions.push_back(a);
        connect(a, &QAction::triggered, this, [this, a] { m_lastModelCommand = a; });
    }
    QAction* mirror = createMenu->addAction(icon("mirrorBody"), tr("M&irror"));
    mirror->setToolTip(tr("Mirror bodies across a plane"));
    connect(mirror, &QAction::triggered, this, [this] { startMirror(); });
    QAction* thicken = createMenu->addAction(icon("thicken"), tr("T&hicken"));
    thicken->setToolTip(tr("Give faces a thickness, as a new body or joined to the body"));
    connect(thicken, &QAction::triggered, this, [this] { startThicken(); });
    for (QAction* a : {fillet, chamfer, shell, pressPull, move, mirror, thicken}) {
        m_modelActions.push_back(a);
    }

    auto* constructMenu = menuBar()->addMenu(tr("C&onstruct"));
    QAction* offsetPlane = constructMenu->addAction(icon("plane"), tr("Offset &Plane"));
    offsetPlane->setToolTip(tr("A plane parallel to an origin plane or a flat face"));
    connect(offsetPlane, &QAction::triggered, this, [this] { startPlane(ConstructionPlaneFeature::Kind::Offset); });
    m_modelActions.push_back(offsetPlane);
    QAction* anglePlane = constructMenu->addAction(icon("anglePlane"), tr("Plane at &Angle"));
    anglePlane->setToolTip(tr("A plane through a straight edge or origin axis, turned about it"));
    connect(anglePlane, &QAction::triggered, this, [this] { startPlane(ConstructionPlaneFeature::Kind::Angle); });
    QAction* tangentPlane = constructMenu->addAction(icon("tangentPlane"), tr("&Tangent Plane"));
    tangentPlane->setToolTip(tr("A plane touching a cylindrical face"));
    connect(tangentPlane, &QAction::triggered, this, [this] { startPlane(ConstructionPlaneFeature::Kind::Tangent); });
    QAction* midplane = constructMenu->addAction(icon("midplane"), tr("&Midplane"));
    midplane->setToolTip(tr("A plane halfway between two planes or flat faces"));
    connect(midplane, &QAction::triggered, this, [this] { startPlane(ConstructionPlaneFeature::Kind::Midplane); });
    QAction* threePointPlane = constructMenu->addAction(icon("threePointPlane"), tr("Plane Through Three &Points"));
    threePointPlane->setToolTip(tr("A plane through three corners"));
    connect(threePointPlane, &QAction::triggered, this,
            [this] { startPlane(ConstructionPlaneFeature::Kind::ThreePoints); });
    constructMenu->addSeparator();
    QAction* cylinderAxis = constructMenu->addAction(icon("cylinderAxis"), tr("Axis Through &Cylinder"));
    cylinderAxis->setToolTip(tr("An axis down the middle of a cylindrical or conical face"));
    connect(cylinderAxis, &QAction::triggered, this, [this] { startAxis(ConstructionAxisFeature::Kind::Cylinder); });
    QAction* twoPointAxis = constructMenu->addAction(icon("twoPointAxis"), tr("Axis Through T&wo Points"));
    twoPointAxis->setToolTip(tr("An axis through two corners"));
    connect(twoPointAxis, &QAction::triggered, this, [this] { startAxis(ConstructionAxisFeature::Kind::TwoPoints); });
    QAction* edgeAxis = constructMenu->addAction(icon("edgeAxis"), tr("Axis Through &Edge"));
    edgeAxis->setToolTip(tr("An axis along a straight edge"));
    connect(edgeAxis, &QAction::triggered, this, [this] { startAxis(ConstructionAxisFeature::Kind::Edge); });
    for (QAction* a : {anglePlane, tangentPlane, midplane, threePointPlane, cylinderAxis, twoPointAxis, edgeAxis}) {
        m_modelActions.push_back(a);
    }

    m_sketchPlaneAction = sketchButton;
    m_extrudeAction = extrude;
    m_boxAction = box;
    m_revolveAction = revolve;
    m_filletAction = fillet;
    m_chamferAction = chamfer;
    m_shellAction = shell;
    m_holeAction = hole;
    m_planeAction = offsetPlane;
    m_moveAction = move;
    m_mirrorAction = mirror;
    m_pressPullAction = pressPull;
    for (QAction* a : {sketchButton, extrude, revolve, box, fillet, chamfer, shell, hole, rectPattern, circPattern,
                       offsetPlane, pressPull, move, mirror, thicken, sweep, loft}) {
        connect(a, &QAction::triggered, this, [this, a] { m_lastModelCommand = a; });
    }

    auto* viewMenu = menuBar()->addMenu(tr("&View"));
    QAction* fit = viewMenu->addAction(icon("fit"), tr("Fit"));
    fit->setShortcut(QKeySequence(Qt::Key_F6));
    connect(fit, &QAction::triggered, m_viewport, &viewer::OcctViewport::fitAll);
    QAction* home = viewMenu->addAction(icon("home"), tr("Home"));
    home->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F6));
    connect(home, &QAction::triggered, m_viewport, &viewer::OcctViewport::homeView);
    m_fitAction = fit;
    m_homeAction = home;

    // The SOLID ribbon.
    Ribbon ribbon(toolbar, {tr("SOLID")}, 0);
    ribbon.group(tr("CREATE"), {sketchButton, extrude, revolve, sweep, loft, hole, rectPattern, mirror},
                 {sketchMenu->menuAction(), nullptr, extrude, revolve, sweep, loft, ribAction, webAction, nullptr, pipeAction, coilAction, hole, threadAction,
                  nullptr, rectPattern, circPattern, mirror, thicken, nullptr, box, cylinder, sphere, torus});
    ribbon.group(tr("MODIFY"), {pressPull, fillet, chamfer, shell, combine, move, appearance, parameters},
                 {pressPull, fillet, chamfer, nullptr, shell, draftAction, nullptr, combine, splitBody, scale, move,
                  nullptr, appearance, parameters});
    ribbon.group(tr("CONSTRUCT"), {offsetPlane, midplane, cylinderAxis},
                 {offsetPlane, anglePlane, tangentPlane, midplane, threePointPlane, nullptr, cylinderAxis,
                  twoPointAxis, edgeAxis});
    ribbon.group(tr("INSERT"), {importAction}, {importAction});
    QAction* measure = new QAction(icon("measure"), tr("Measure"), this);
    measure->setShortcut(QKeySequence(Qt::Key_I));
    measure->setToolTip(tr("Measure lengths, areas, distances and angles (I)"));
    connect(measure, &QAction::triggered, this, &MainWindow::startMeasure);
    addAction(measure);
    viewMenu->addSeparator();
    viewMenu->addAction(measure);
    m_modelActions.push_back(measure);
    QAction* properties = new QAction(icon("properties"), tr("Properties"), this);
    properties->setToolTip(tr("Mass, volume, area and centre of mass of a body"));
    connect(properties, &QAction::triggered, this, &MainWindow::startProperties);
    addAction(properties);
    m_modelActions.push_back(properties);
    viewMenu->addAction(properties);
    QAction* section = new QAction(icon("section"), tr("Section Analysis"), this);
    section->setCheckable(true);
    section->setToolTip(tr("Cut the view of the bodies along a plane (click again to remove)"));
    connect(section, &QAction::triggered, this, [this, section] {
        if (m_section) {
            m_section.reset();
            m_viewport->setSection(std::nullopt);
            section->setChecked(false);
            return;
        }
        section->setChecked(false);
        startSection();
    });
    viewMenu->addAction(section);
    m_modelActions.push_back(section);
    m_sectionAction = section;
    ribbon.group(tr("INSPECT"), {measure, section, fit, home}, {measure, properties, section, nullptr, fit, home});
    ribbon.finish();
    m_modelActions.push_back(importAction);

    // Esc belongs to whichever command is running.
    auto* escape = new QAction(this);
    escape->setShortcut(QKeySequence(Qt::Key_Escape));
    connect(escape, &QAction::triggered, this, [this] {
        if (m_viewport->navMode() != viewer::OcctViewport::NavMode::None) {
            m_viewport->setNavMode(viewer::OcctViewport::NavMode::None);
            for (QAction* a : m_navActions) {
                const QSignalBlocker block(a);
                a->setChecked(false);
            }
            return;
        }
        if (m_sketchEditor != nullptr) {
            m_sketchEditor->cancel();
        } else if (m_extrudePanel != nullptr) {
            finishExtrude(false);
        } else if (m_panel != nullptr) {
            finishCommand(false);
        } else if (m_pickingPlane) {
            endPlanePick();
            statusBar()->clearMessage();
        } else if (!m_extrudeParams.profiles.empty()) {
            m_extrudeParams = {}; // drop a profile preselection
            refreshSketchDisplay();
        }
    });
    addAction(escape);
}

void MainWindow::createSketchToolbar() {
    // Fusion's SKETCH tab: it replaces the design toolbar while a sketch is open.
    m_sketchToolbar = addToolBar(tr("Sketch"));
    m_sketchToolbar->setObjectName("sketch");

    // Every action also lives on the window, so its shortcut works whether or not it has a
    // button; all are disabled outside sketch mode.
    auto make = [this](const QString& text, const QKeySequence& key, auto&& fn) {
        auto* a = new QAction(text, this);
        if (!key.isEmpty()) {
            a->setShortcut(key);
            a->setToolTip(text + " (" + key.toString(QKeySequence::NativeText) + ")");
        }
        connect(a, &QAction::triggered, this, std::forward<decltype(fn)>(fn));
        addAction(a);
        m_sketchActions.push_back(a);
        return a;
    };
    auto* tools = new QActionGroup(this);
    tools->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    auto tool = [&](const QString& text, const QKeySequence& key, SketchEditor::Tool t, const char* iconName) {
        QAction* a = make(text, key, [this, t] {
            if (m_sketchEditor != nullptr) {
                m_sketchEditor->setTool(t);
            }
        });
        a->setIcon(icon(iconName));
        a->setCheckable(true);
        a->setData(static_cast<int>(t));
        connect(a, &QAction::triggered, this, [this, a] { m_lastSketchCommand = a; });
        tools->addAction(a);
        return a;
    };
    QAction* line = tool(tr("Line"), QKeySequence(Qt::Key_L), SketchEditor::Tool::Line, "line");
    QAction* rectangle = tool(tr("Rectangle"), QKeySequence(Qt::Key_R), SketchEditor::Tool::Rectangle, "rectangle");
    QAction* circle = tool(tr("Circle"), QKeySequence(Qt::Key_C), SketchEditor::Tool::Circle, "circle");
    QAction* arc = tool(tr("Arc"), QKeySequence(Qt::Key_A), SketchEditor::Tool::Arc, "arc");
    QAction* point = tool(tr("Point"), QKeySequence(), SketchEditor::Tool::Point, "point");
    QAction* project = tool(tr("Project"), QKeySequence(Qt::Key_P), SketchEditor::Tool::Project, "project");
    QAction* dimension = tool(tr("Sketch Dimension"), QKeySequence(Qt::Key_D), SketchEditor::Tool::Dimension, "dimension");
    QAction* trim = tool(tr("Trim"), QKeySequence(Qt::Key_T), SketchEditor::Tool::Trim, "trim");
    QAction* extend = tool(tr("Extend"), QKeySequence(), SketchEditor::Tool::Extend, "extend");
    QAction* centerRectangle =
        tool(tr("Center Rectangle"), QKeySequence(), SketchEditor::Tool::CenterRectangle, "centerRectangle");
    QAction* polygon = tool(tr("Polygon"), QKeySequence(), SketchEditor::Tool::Polygon, "polygon");
    QAction* slot = tool(tr("Slot"), QKeySequence(), SketchEditor::Tool::Slot, "slot");
    QAction* spline = tool(tr("Spline"), QKeySequence(), SketchEditor::Tool::Spline, "spline");
    QAction* offset = tool(tr("Offset"), QKeySequence(Qt::Key_O), SketchEditor::Tool::Offset, "offset");
    QAction* centerArc = tool(tr("Center Point Arc"), QKeySequence(), SketchEditor::Tool::CenterArc, "centerArc");
    QAction* tangentArc = tool(tr("Tangent Arc"), QKeySequence(), SketchEditor::Tool::TangentArc, "tangentArc");
    QAction* threePointRect =
        tool(tr("3-Point Rectangle"), QKeySequence(), SketchEditor::Tool::ThreePointRectangle, "threePointRectangle");
    QAction* ellipse = tool(tr("Ellipse"), QKeySequence(), SketchEditor::Tool::Ellipse, "ellipse");
    QAction* twoPointCircle =
        tool(tr("2-Point Circle"), QKeySequence(), SketchEditor::Tool::TwoPointCircle, "twoPointCircle");
    QAction* threePointCircle =
        tool(tr("3-Point Circle"), QKeySequence(), SketchEditor::Tool::ThreePointCircle, "threePointCircle");
    QAction* sketchFillet = tool(tr("Fillet"), QKeySequence(), SketchEditor::Tool::Fillet, "sketchFillet");
    QAction* mirror = tool(tr("Mirror"), QKeySequence(), SketchEditor::Tool::Mirror, "mirror");
    QAction* sketchRectPattern = tool(tr("Rectangular Pattern"), QKeySequence(), SketchEditor::Tool::RectangularPattern,
                                      "rectPattern");
    QAction* sketchCircPattern =
        tool(tr("Circular Pattern"), QKeySequence(), SketchEditor::Tool::CircularPattern, "circPattern");

    auto onEditor = [this](auto fn) {
        return [this, fn] {
            if (m_sketchEditor != nullptr) {
                fn(*m_sketchEditor);
            }
        };
    };
    QAction* construction =
        make(tr("Construction"), QKeySequence(Qt::Key_X), onEditor([](SketchEditor& e) { e.toggleConstruction(); }));
    construction->setIcon(icon("construction"));
    QAction* remove =
        make(tr("Delete"), QKeySequence(QKeySequence::Delete), onEditor([](SketchEditor& e) { e.deleteSelection(); }));
    remove->setIcon(icon("delete"));
    // Undo / Redo work on the sketch while one is open, otherwise on the design.
    QAction* undo = make(tr("Undo"), QKeySequence(QKeySequence::Undo), [this] {
        if (m_sketchEditor != nullptr) {
            m_sketchEditor->undo();
        } else {
            undoDesign();
        }
    });
    QAction* redo = make(tr("Redo"), QKeySequence(Qt::CTRL | Qt::Key_Y), [this] {
        if (m_sketchEditor != nullptr) {
            m_sketchEditor->redo();
        } else {
            redoDesign();
        }
    });
    // Always available, unlike the other sketch actions.
    std::erase(m_sketchActions, undo);
    std::erase(m_sketchActions, redo);
    m_undoAction = undo;
    m_redoAction = redo;
    undo->setIcon(icon("undo"));
    redo->setIcon(icon("redo"));
    auto* editMenu = new QMenu(tr("&Edit"), this);
    menuBar()->insertMenu(menuBar()->actions().value(1), editMenu);
    editMenu->addAction(undo);
    editMenu->addAction(redo);
    editMenu->addSeparator();
    editMenu->addAction(remove);

    std::vector<QAction*> constraintActions;
    const char* const constraintIcons[] = {"coincident", "collinear", "concentric", "midpoint", "fix", "parallel",
                                           "perpendicular", "horizontal", "vertical", "tangent", "equal", "symmetric"};
    const std::pair<QString, ConstraintType> constraints[] = {
        {tr("Coincident"), ConstraintType::Coincident},   {tr("Collinear"), ConstraintType::Collinear},
        {tr("Concentric"), ConstraintType::Concentric},   {tr("Midpoint"), ConstraintType::Midpoint},
        {tr("Fix/Unfix"), ConstraintType::Fix},           {tr("Parallel"), ConstraintType::Parallel},
        {tr("Perpendicular"), ConstraintType::Perpendicular}, {tr("Horizontal"), ConstraintType::Horizontal},
        {tr("Vertical"), ConstraintType::Vertical},       {tr("Tangent"), ConstraintType::Tangent},
        {tr("Equal"), ConstraintType::Equal},             {tr("Symmetry"), ConstraintType::Symmetric},
    };
    for (const auto& [text, type] : constraints) {
        const ConstraintType t = type;
        QAction* a = make(text, {}, onEditor([t](SketchEditor& e) { e.applyConstraint(t); }));
        a->setIcon(icon(constraintIcons[constraintActions.size()]));
        constraintActions.push_back(a);
    }

    // Fusion's SKETCH tab: CREATE, MODIFY, CONSTRAINTS, and FINISH SKETCH at the end.
    QAction* finish = make(tr("FINISH SKETCH"), QKeySequence(Qt::CTRL | Qt::Key_Return), [this] { finishSketch(); });
    finish->setIcon(icon("finish"));
    finish->setToolTip(tr("Finish Sketch (Ctrl+Enter)"));
    auto* projectMenu = new QMenu(tr("Project / Include"), this);
    projectMenu->setIcon(icon("project"));
    projectMenu->addAction(project);

    Ribbon ribbon(m_sketchToolbar, {tr("SOLID"), tr("SKETCH")}, 1);
    auto* rectangleMenu = new QMenu(tr("Rectangle"), this);
    rectangleMenu->setIcon(icon("rectangle"));
    rectangleMenu->addAction(rectangle);
    rectangleMenu->addAction(centerRectangle);
    rectangleMenu->addAction(threePointRect);
    auto* arcMenu = new QMenu(tr("Arc"), this);
    arcMenu->setIcon(icon("arc"));
    arcMenu->addAction(arc);
    arcMenu->addAction(centerArc);
    arcMenu->addAction(tangentArc);
    auto* circleMenu = new QMenu(tr("Circle"), this);
    circleMenu->setIcon(icon("circle"));
    circleMenu->addAction(circle);
    circleMenu->addAction(twoPointCircle);
    circleMenu->addAction(threePointCircle);
    ribbon.group(tr("CREATE"),
                 {line, rectangle, circle, arc, polygon, slot, spline, offset, mirror, project, dimension},
                 {line, rectangleMenu->menuAction(), circleMenu->menuAction(), arcMenu->menuAction(), polygon, ellipse,
                  slot, spline, point, nullptr,
                  offset,
                  mirror, sketchRectPattern, sketchCircPattern, nullptr, projectMenu->menuAction(), nullptr, dimension});
    ribbon.group(tr("MODIFY"), {sketchFillet, trim, extend, construction},
                 {sketchFillet, trim, extend, nullptr, construction, remove});
    ribbon.group(tr("CONSTRAINTS"), constraintActions, constraintActions);
    ribbon.group(tr("FINISH SKETCH"), {finish}, {finish}, "finish");
    ribbon.finish();

    m_sketchToolbar->hide();
    for (QAction* a : m_sketchActions) {
        a->setEnabled(false);
    }
    // Keep the tool buttons in step with the editor (Esc returns to Select).
    m_sketchToolbar->setProperty("toolGroup", QVariant::fromValue(static_cast<QObject*>(tools)));
}

void MainWindow::createBrowser() {
    m_browser = new QTreeWidget(this);
    m_browser->setHeaderHidden(true);
    m_browser->setIconSize(QSize(16, 16));
    m_browser->setIndentation(14);
    connect(m_browser, &QTreeWidget::itemDoubleClicked, this, &MainWindow::onBrowserActivated);
    connect(m_browser, &QTreeWidget::itemChanged, this, &MainWindow::onBrowserChanged);

    auto* dock = new QDockWidget(tr("BROWSER"), this);
    dock->setObjectName("browser");
    dock->setWidget(m_browser);
    addDockWidget(Qt::LeftDockWidgetArea, dock);
    m_browser->setMinimumWidth(190);
    resizeDocks({dock}, {220}, Qt::Horizontal);
}

void MainWindow::createTimeline() {
    // Fusion's bottom bar: playback controls that move the rollback marker, the features as
    // icons in order, and the view commands at the right.
    auto* bar = new QWidget(this);
    bar->setObjectName("timelineBar");
    bar->setAttribute(Qt::WA_StyledBackground);
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(6, 2, 6, 2);
    row->setSpacing(2);
    auto control = [this, bar, row](const QString& glyph, const QString& tip, auto&& fn) {
        auto* b = new QToolButton(bar);
        b->setText(glyph);
        b->setToolTip(tip);
        b->setProperty("timelineControl", true);
        b->setAutoRaise(true);
        connect(b, &QToolButton::clicked, this, std::forward<decltype(fn)>(fn));
        row->addWidget(b);
    };
    auto moveMarker = [this](auto target) {
        return [this, target] {
            if (busy()) {
                return;
            }
            auto& timeline = m_document.timeline();
            const std::size_t marker = target(timeline.marker(), timeline.size());
            if (marker != timeline.marker()) {
                timeline.setMarker(marker);
                recompute();
                recordHistory();
            }
        };
    };
    control(QString::fromUtf8("\u23EE"), tr("Roll back to the start"),
            moveMarker([](std::size_t, std::size_t) { return std::size_t{0}; }));
    control(QString::fromUtf8("\u25C0"), tr("Step back"),
            moveMarker([](std::size_t m, std::size_t) { return m > 0 ? m - 1 : 0; }));
    control(QString::fromUtf8("\u25B6"), tr("Step forward"),
            moveMarker([](std::size_t m, std::size_t n) { return std::min(m + 1, n); }));
    control(QString::fromUtf8("\u23ED"), tr("Roll to the end"),
            moveMarker([](std::size_t, std::size_t n) { return n; }));
    row->addSpacing(6);

    m_timeline = new QListWidget(bar);
    m_timeline->setObjectName("timeline");
    m_timeline->setFlow(QListView::LeftToRight);
    m_timeline->setWrapping(false);
    m_timeline->setViewMode(QListView::IconMode);
    m_timeline->setMovement(QListView::Static);
    m_timeline->setIconSize(QSize(22, 22));
    m_timeline->setGridSize(QSize(30, 30));
    m_timeline->setFixedHeight(34);
    m_timeline->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_timeline->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_timeline->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_timeline, &QListWidget::itemDoubleClicked, this, &MainWindow::onTimelineActivated);
    connect(m_timeline, &QWidget::customContextMenuRequested, this, &MainWindow::onTimelineMenu);
    row->addWidget(m_timeline, 1);

    // Fusion's navigation bar: left-drag tools, Look At, Fit, Home and Display Settings.
    auto* navGroup = new QActionGroup(this);
    navGroup->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    using Nav = viewer::OcctViewport::NavMode;
    auto navTool = [this, navGroup](const QString& text, const char* iconName, Nav mode, const QString& tip) {
        auto* a = new QAction(icon(iconName), text, this);
        a->setCheckable(true);
        a->setToolTip(tip);
        navGroup->addAction(a);
        connect(a, &QAction::toggled, this, [this, a, mode](bool on) {
            if (on) {
                m_viewport->setNavMode(mode);
            } else if (m_viewport->navMode() == mode) {
                m_viewport->setNavMode(Nav::None);
            }
            (void)a;
        });
        return a;
    };
    QAction* orbit = navTool(tr("Orbit"), "orbit", Nav::Orbit, tr("Orbit: drag to turn the view (Esc to stop)"));
    QAction* pan = navTool(tr("Pan"), "pan", Nav::Pan, tr("Pan: drag to move the view (Esc to stop)"));
    QAction* zoom = navTool(tr("Zoom"), "zoom", Nav::Zoom, tr("Zoom: drag up and down (Esc to stop)"));
    QAction* lookAt = navTool(tr("Look At"), "lookAt", Nav::LookAt, tr("Look At: click a face to look straight at it"));
    m_navActions = {orbit, pan, zoom, lookAt};
    connect(m_viewport, &viewer::OcctViewport::navModeChanged, this, [this](Nav mode) {
        if (mode == Nav::None) {
            for (QAction* a : m_navActions) {
                const QSignalBlocker block(a);
                a->setChecked(false);
            }
        }
    });

    auto* display = new QMenu(tr("Display Settings"), this);
    auto* styleMenu = display->addMenu(tr("Visual Style"));
    auto* styles = new QActionGroup(this);
    using Style = viewer::OcctViewport::VisualStyle;
    for (const auto& [text, style] : {std::pair{tr("Shaded with Visible Edges"), Style::ShadedWithEdges},
                                      std::pair{tr("Shaded"), Style::Shaded},
                                      std::pair{tr("Wireframe"), Style::Wireframe}}) {
        QAction* a = styleMenu->addAction(text);
        a->setCheckable(true);
        a->setChecked(style == Style::ShadedWithEdges);
        styles->addAction(a);
        const Style st = style;
        connect(a, &QAction::triggered, this, [this, st] { m_viewport->setVisualStyle(st); });
    }
    auto* cameraMenu = display->addMenu(tr("Camera"));
    auto* cameras = new QActionGroup(this);
    for (const auto& [text, ortho] : {std::pair{tr("Perspective"), false}, std::pair{tr("Orthographic"), true}}) {
        QAction* a = cameraMenu->addAction(text);
        a->setCheckable(true);
        a->setChecked(!ortho);
        cameras->addAction(a);
        const bool o = ortho;
        connect(a, &QAction::triggered, this, [this, o] { m_viewport->setOrthographic(o); });
    }

    auto navButton = [bar, row](QAction* a) {
        auto* b = new QToolButton(bar);
        b->setDefaultAction(a);
        b->setIconSize(QSize(18, 18));
        b->setAutoRaise(true);
        b->setProperty("timelineControl", true);
        row->addWidget(b);
        return b;
    };
    auto separator = [bar, row] {
        auto* line = new QFrame(bar);
        line->setFrameShape(QFrame::VLine);
        line->setObjectName("navSeparator");
        row->addWidget(line);
    };
    separator();
    for (QAction* a : {orbit, pan, zoom, lookAt}) {
        navButton(a);
    }
    separator();
    for (QAction* a : {m_fitAction, m_homeAction}) {
        navButton(a);
    }
    separator();
    QAction* displayAction = new QAction(icon("display"), tr("Display Settings"), this);
    displayAction->setMenu(display);
    QToolButton* displayButton = navButton(displayAction);
    displayButton->setPopupMode(QToolButton::InstantPopup);

    auto* dock = new QDockWidget(tr("Timeline"), this);
    dock->setObjectName("timeline");
    dock->setTitleBarWidget(new QWidget(dock)); // no title, as in Fusion
    dock->setWidget(bar);
    dock->setFeatures(QDockWidget::NoDockWidgetFeatures);
    addDockWidget(Qt::BottomDockWidgetArea, dock);
}

bool MainWindow::busy() const {
    if (m_sketchEditor != nullptr || m_extrudePanel != nullptr || m_panel != nullptr || m_pickingPlane) {
        statusBar()->showMessage(tr("Finish the current command first"), 4000);
        return true;
    }
    return false;
}

std::string MainWindow::uniqueName(const std::string& type) const {
    const auto& timeline = m_document.timeline();
    for (int n = 1;; ++n) {
        const std::string name = type + std::to_string(n);
        bool taken = false;
        for (std::size_t i = 0; i < timeline.size() && !taken; ++i) {
            taken = timeline.at(i).name() == name;
        }
        if (!taken) {
            return name;
        }
    }
}

// ---------------------------------------------------------------------------
// Commands

void MainWindow::importFile() {
    if (busy()) {
        return;
    }
    const QString path = QFileDialog::getOpenFileName(this, tr("Import"), QString(),
                                                      tr("Fusion 360 design (*.f3d)"));
    if (path.isEmpty()) {
        return;
    }
    io::F3dImportResult result;
    try {
        result = io::importF3d(path.toStdString());
    } catch (const std::exception& e) {
        QMessageBox::critical(this, tr("Import failed"), QString::fromUtf8(e.what()));
        return;
    }

    const std::string name = QFileInfo(path).completeBaseName().toStdString();
    m_document.timeline().insert(std::make_unique<features::ImportedBodyFeature>(
        m_document.nextFeatureId(), name, result.shape, path.toStdString()));
    recompute();
    recordHistory();

    QString summary = tr("Imported %1 bodies, %2 faces.").arg(result.bodies).arg(result.faces);
    if (result.skippedFaces > 0) {
        summary += tr(" %1 faces could not be read.").arg(result.skippedFaces);
    }
    if (!result.warnings.empty()) {
        QStringList lines;
        for (const auto& w : result.warnings) {
            lines << QString::fromStdString(w);
        }
        QMessageBox::warning(this, tr("Import"), summary + "\n\n" + lines.join('\n'));
    } else {
        statusBar()->showMessage(summary);
    }
    m_viewport->fitAll();
}

void MainWindow::createSketch(const kernel::Plane& plane, const std::string& planeName,
                              const std::string& planeFeatureId) {
    if (busy()) {
        return;
    }
    const std::string id = m_document.nextFeatureId();
    auto sketch = std::make_unique<SketchFeature>(id, uniqueName("Sketch"), plane, planeName);
    sketch->setPlaneFeatureId(planeFeatureId);
    m_document.timeline().insert(std::move(sketch));
    editSketch(id);
}

void MainWindow::pickSketchPlane() {
    if (busy()) {
        return;
    }
    m_pickingPlane = true;
    showPlaneChoices();
    refreshSketchDisplay(); // construction planes become pickable
    statusBar()->showMessage(tr("Create Sketch: click an origin plane, a construction plane or a flat face (Esc to cancel)"));
}

void MainWindow::showPlaneChoices(bool pickable) {
    const double size = std::max(30.0, kernel::boundingSize(m_document.body()) * 0.6);
    std::vector<viewer::DisplayItem> planes;
    const kernel::Plane origin[] = {kernel::Plane::xy(), kernel::Plane::xz(), kernel::Plane::yz()};
    for (int i = 0; i < 3; ++i) {
        viewer::DisplayItem item;
        item.shape = kernel::makePlaneSquare(origin[i], size);
        item.style.shaded = true;
        item.style.transparency = 0.6;
        item.style.color = QColor(245, 170, 50); // Fusion's translucent orange
        item.style.onTop = false;
        item.style.pickable = pickable;
        item.style.tag = i;
        planes.push_back(item);
    }
    // Shown only while a plane is being chosen, as in Fusion; otherwise they would sit
    // over the model.
    if (pickable) {
        m_viewport->setLayer("planes", planes);
    } else {
        m_viewport->clearLayer("planes");
    }
    m_planesPickable = pickable;
    m_viewport->setBody(m_document.body(), true);
}

QAction* MainWindow::sketchAction(const QString& text) const {
    for (QAction* a : {m_undoAction, m_redoAction}) {
        if (a != nullptr && a->text() == text) {
            return a;
        }
    }
    for (QAction* a : m_sketchActions) {
        if (a->text() == text) {
            return a;
        }
    }
    return nullptr;
}

// Laid out after Fusion's: Repeat at the top of the ring, the everyday commands around it,
// and the rest in the list underneath. Inside a command it offers OK / Cancel.
void MainWindow::showMarkingMenu(QPoint globalPos) {
    using Item = MarkingMenu::Item;
    auto* menu = new MarkingMenu(this);
    auto item = [](const QString& text, std::function<void()> run, bool bold = false) {
        Item i;
        i.text = text;
        i.run = std::move(run);
        i.bold = bold;
        return i;
    };
    auto repeat = [](QAction* last) {
        Item i = MarkingMenu::fromAction(last);
        i.text = tr("Repeat %1").arg(i.text);
        return i;
    };

    if (m_sketchEditor != nullptr) {
        auto slot = [&](MarkingMenu::Slot s, const char* text) {
            if (QAction* a = sketchAction(tr(text))) {
                menu->setSlot(s, MarkingMenu::fromAction(a));
            }
        };
        if (m_lastSketchCommand != nullptr) {
            menu->setSlot(MarkingMenu::North, repeat(m_lastSketchCommand));
        }
        slot(MarkingMenu::NorthEast, "Line");
        slot(MarkingMenu::East, "Rectangle");
        slot(MarkingMenu::SouthEast, "Circle");
        slot(MarkingMenu::South, "Sketch Dimension");
        slot(MarkingMenu::SouthWest, "Trim");
        slot(MarkingMenu::West, "Undo");
        slot(MarkingMenu::NorthWest, "Redo");

        menu->addItem(item(tr("Finish Sketch"), [this] { finishSketch(); }, true));
        menu->addSeparator();
        if (m_sketchEditor->hasSelection()) {
            for (const char* text : {"Delete", "Construction"}) {
                if (QAction* a = sketchAction(tr(text))) {
                    menu->addItem(MarkingMenu::fromAction(a, text == std::string("Construction")
                                                                 ? tr("Normal / Construction")
                                                                 : QString()));
                }
            }
            menu->addSeparator();
            for (const char* text : {"Coincident", "Horizontal", "Vertical", "Parallel", "Perpendicular",
                                     "Tangent", "Equal", "Fix/Unfix"}) {
                if (QAction* a = sketchAction(tr(text))) {
                    menu->addItem(MarkingMenu::fromAction(a));
                }
            }
        } else {
            for (const char* text : {"Arc", "Point", "Project", "Extend"}) {
                if (QAction* a = sketchAction(tr(text))) {
                    menu->addItem(MarkingMenu::fromAction(a));
                }
            }
        }
        menu->addSeparator();
        menu->addItem(MarkingMenu::fromAction(m_fitAction));
        menu->addItem(MarkingMenu::fromAction(m_homeAction, tr("Home View")));
    } else if (m_extrudePanel != nullptr) {
        menu->addItem(item(tr("OK"), [this] { finishExtrude(true); }, true));
        menu->addItem(item(tr("Cancel"), [this] { finishExtrude(false); }));
    } else if (m_panel != nullptr) {
        menu->addItem(item(tr("OK"), [this] { finishCommand(true); }, true));
        menu->addItem(item(tr("Cancel"), [this] { finishCommand(false); }));
    } else if (m_pickingPlane) {
        menu->addItem(item(tr("Cancel"), [this] {
            endPlanePick();
            statusBar()->clearMessage();
        }));
    } else {
        if (m_lastModelCommand != nullptr) {
            menu->setSlot(MarkingMenu::North, repeat(m_lastModelCommand));
        }
        menu->setSlot(MarkingMenu::NorthEast, MarkingMenu::fromAction(m_extrudeAction, tr("Extrude")));
        menu->setSlot(MarkingMenu::East, MarkingMenu::fromAction(m_sketchPlaneAction));
        menu->setSlot(MarkingMenu::SouthEast, MarkingMenu::fromAction(m_filletAction));
        menu->setSlot(MarkingMenu::South, MarkingMenu::fromAction(m_revolveAction));
        menu->setSlot(MarkingMenu::SouthWest, MarkingMenu::fromAction(m_fitAction));
        menu->setSlot(MarkingMenu::West, MarkingMenu::fromAction(m_homeAction, tr("Home View")));
        menu->setSlot(MarkingMenu::NorthWest, MarkingMenu::fromAction(m_pressPullAction));

        menu->addItem(MarkingMenu::fromAction(m_sketchPlaneAction));
        menu->addItem(MarkingMenu::fromAction(m_extrudeAction, tr("Extrude")));
        menu->addItem(MarkingMenu::fromAction(m_revolveAction));
        menu->addItem(MarkingMenu::fromAction(m_holeAction));
        menu->addItem(MarkingMenu::fromAction(m_mirrorAction));
        menu->addItem(MarkingMenu::fromAction(m_planeAction));
        menu->addItem(MarkingMenu::fromAction(m_boxAction));
        menu->addSeparator();
        menu->addItem(MarkingMenu::fromAction(m_pressPullAction));
        menu->addItem(MarkingMenu::fromAction(m_filletAction));
        menu->addItem(MarkingMenu::fromAction(m_chamferAction));
        menu->addItem(MarkingMenu::fromAction(m_shellAction));
        menu->addItem(MarkingMenu::fromAction(m_moveAction));
        menu->addSeparator();
        menu->addItem(MarkingMenu::fromAction(m_fitAction));
        menu->addItem(MarkingMenu::fromAction(m_homeAction, tr("Home View")));
    }
    menu->popupAt(globalPos);
}

void MainWindow::endPlanePick() {
    m_pickingPlane = false;
    m_viewport->clearLayer("planes");
    m_viewport->setBody(m_document.body());
    refreshSketchDisplay();
}

void MainWindow::editSketch(const std::string& featureId) {
    if (m_sketchEditor != nullptr || m_extrudePanel != nullptr || m_panel != nullptr) {
        return;
    }
    auto* feature = dynamic_cast<SketchFeature*>(m_document.timeline().find(featureId));
    if (feature == nullptr) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_markerBeforeEdit = timeline.marker();
    // Show the model as it was when the sketch was made.
    timeline.setMarker(static_cast<std::size_t>(timeline.indexOf(*feature)));
    m_sketchFeatureId = featureId;
    recompute();

    m_sketchEditor = new SketchEditor(m_viewport, this, feature->plane(), feature->sketch());
    m_sketchEditor->setParameterLookup([this](const std::string& name) { return m_document.parameters().value(name); });
    {
        // Project can pick the model as it stands at this sketch, and other visible sketches.
        std::vector<kernel::Shape> sources{m_document.body()};
        for (std::size_t i = 0; i < timeline.marker(); ++i) {
            const auto* other = dynamic_cast<const SketchFeature*>(&timeline.at(i));
            if (other == nullptr || other->isSuppressed() || !other->isVisible()) {
                continue;
            }
            std::vector<kernel::Shape> curves;
            for (const sketch::Geometry& g : other->sketch().geometries()) {
                if (g.type != sketch::GeomType::Point) {
                    curves.push_back(kernel::makeEdge(other->plane(), SketchFeature::toPlanarCurve(g)));
                }
            }
            sources.push_back(kernel::makeCompound(curves));
        }
        m_sketchEditor->setProjectionSources(std::move(sources));
    }
    connect(m_sketchEditor, &SketchEditor::contextMenuRequested, this, [this] { showMarkingMenu(m_menuPos); });
    connect(m_sketchEditor, &SketchEditor::statusChanged, this,
            [this](const QString& text) { statusBar()->showMessage(text); });
    auto* group = qobject_cast<QActionGroup*>(m_sketchToolbar->property("toolGroup").value<QObject*>());
    connect(m_sketchEditor, &SketchEditor::toolChanged, this, [group](SketchEditor::Tool tool) {
        for (QAction* a : group->actions()) {
            a->setChecked(a->data().toInt() == static_cast<int>(tool));
        }
    });
    for (QAction* a : group->actions()) {
        a->setChecked(false);
    }

    for (QAction* a : m_modelActions) {
        a->setEnabled(false);
    }
    for (QAction* a : m_sketchActions) {
        a->setEnabled(true);
    }
    m_undoAction->setEnabled(true); // the sketch's own undo while it is open
    m_redoAction->setEnabled(true);
    m_designToolbar->hide();
    m_sketchToolbar->show();
    refreshSketchDisplay();
    refreshPanels();
    m_sketchEditor->setTool(feature->sketch().geometryCount() <= 1 ? SketchEditor::Tool::Line
                                                                   : SketchEditor::Tool::Select);
    m_viewport->setFocus();
}

void MainWindow::finishSketch() {
    if (m_sketchEditor == nullptr) {
        return;
    }
    sketch::Sketch result = m_sketchEditor->sketch();
    delete m_sketchEditor;
    m_sketchEditor = nullptr;

    if (auto* feature = dynamic_cast<SketchFeature*>(m_document.timeline().find(m_sketchFeatureId))) {
        feature->setSketch(std::move(result));
    }
    m_sketchFeatureId.clear();
    m_document.timeline().setMarker(m_markerBeforeEdit);

    for (QAction* a : m_sketchActions) {
        a->setEnabled(false);
    }
    for (QAction* a : m_modelActions) {
        a->setEnabled(true);
    }
    m_sketchToolbar->hide();
    m_designToolbar->show();
    recompute();
    recordHistory();
    updateUndoActions();
    statusBar()->showMessage(tr("Sketch finished. Press E to extrude its profiles."));
}

void MainWindow::startExtrude(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_extrudeFeatureId = editFeatureId;
    m_markerBeforeEdit = timeline.marker();

    if (!editFeatureId.empty()) {
        auto* feature = dynamic_cast<ExtrudeFeature*>(timeline.find(editFeatureId));
        if (feature == nullptr) {
            return;
        }
        m_extrudeParams = feature->params();
        timeline.setMarker(static_cast<std::size_t>(timeline.indexOf(*feature)));
        recompute();
    } else {
        // Default to the most recent sketch with profiles; keep profiles clicked beforehand.
        const bool preselected = !m_extrudeParams.profiles.empty() && !m_extrudeParams.sketchId.empty();
        const SketchFeature* latest = nullptr;
        for (std::size_t i = 0; i < timeline.marker(); ++i) {
            const auto* s = dynamic_cast<const SketchFeature*>(&timeline.at(i));
            if (s != nullptr && !s->isSuppressed() && !s->profiles().empty()) {
                latest = s;
            }
        }
        if (latest == nullptr) {
            statusBar()->showMessage(tr("Nothing to extrude: draw a closed shape in a sketch first."), 6000);
            return;
        }
        const ExtrudeFeature::Params defaults;
        if (!preselected) {
            m_extrudeParams = defaults;
            m_extrudeParams.sketchId = latest->id();
            if (latest->profiles().size() == 1) {
                m_extrudeParams.profiles = {{latest->profiles()[0].u, latest->profiles()[0].v}};
            }
        } else {
            ExtrudeFeature::Params fresh = defaults;
            fresh.sketchId = m_extrudeParams.sketchId;
            fresh.profiles = m_extrudeParams.profiles;
            m_extrudeParams = fresh;
        }
    }

    m_extrudePanel = new ExtrudePanel(this, m_extrudeParams);
    if (!m_extrudeFeatureId.empty()) {
        if (const core::Feature* f = m_document.timeline().find(m_extrudeFeatureId)) {
            m_extrudePanel->setExpressions(f->expressions());
        }
    }
    connect(m_extrudePanel, &ExtrudePanel::changed, this, &MainWindow::updateExtrudePreview);
    connect(m_extrudePanel, &QDialog::accepted, this, [this] { finishExtrude(true); });
    connect(m_extrudePanel, &QDialog::rejected, this, [this] { finishExtrude(false); });
    m_extrudePanel->adjustSize();
    const QRect vp = m_viewport->geometry();
    m_extrudePanel->move(
        mapToGlobal(QPoint(vp.right() - m_extrudePanel->width() - 16, vp.top() + 110)));
    m_extrudePanel->show();
    for (QAction* a : m_modelActions) {
        a->setEnabled(false);
    }
    refreshSketchDisplay();
    updateExtrudePreview();
    statusBar()->showMessage(tr("Extrude: click profiles to add or remove them"));
}

void MainWindow::finishExtrude(bool accepted) {
    if (m_extrudePanel == nullptr) {
        return;
    }
    ExtrudePanel* panel = m_extrudePanel;
    m_extrudePanel = nullptr;
    m_extrudePicksTarget = false;
    panel->applyTo(m_extrudeParams);
    const auto expressions = panel->expressions();
    panel->hide();
    panel->deleteLater();
    m_viewport->clearLayer("preview");
    for (QAction* a : m_modelActions) {
        a->setEnabled(true);
    }

    auto& timeline = m_document.timeline();
    if (accepted && m_extrudeParams.profiles.empty()) {
        statusBar()->showMessage(tr("Extrude cancelled: no profiles were selected"), 6000);
        accepted = false;
    }
    if (accepted) {
        if (!m_extrudeFeatureId.empty()) {
            if (auto* feature = dynamic_cast<ExtrudeFeature*>(timeline.find(m_extrudeFeatureId))) {
                feature->setParams(m_extrudeParams);
                feature->setExpressions(expressions);
            }
            timeline.setMarker(m_markerBeforeEdit);
        } else {
            auto extrude = std::make_unique<ExtrudeFeature>(m_document.nextFeatureId(), uniqueName("Extrude"),
                                                            m_extrudeParams);
            extrude->setExpressions(expressions);
            timeline.insert(std::move(extrude));
            // As in Fusion, a sketch is hidden once a feature uses it.
            if (auto* sketch = dynamic_cast<SketchFeature*>(timeline.find(m_extrudeParams.sketchId))) {
                sketch->setVisible(false);
            }
        }
    } else if (!m_extrudeFeatureId.empty()) {
        timeline.setMarker(m_markerBeforeEdit);
    }
    m_extrudeFeatureId.clear();
    m_extrudeParams = {};
    recompute();
    recordHistory();
}

// ---------------------------------------------------------------------------
// Revolve, Fillet, Chamfer, Shell

namespace {

const QColor kPickHighlight(255, 115, 0);

// The appearance library: a short list in the spirit of Fusion's.
struct Material {
    const char* name;
    QColor color;
    bool metal;
    double density; // g/cm3, for Properties' mass
};
const Material kMaterials[] = {
    {"Aluminum - Satin", QColor(196, 201, 208), true, 2.70},  {"Steel - Satin", QColor(150, 155, 162), true, 7.85},
    {"Stainless Steel", QColor(182, 186, 192), true, 8.00},   {"Brass - Polished", QColor(207, 172, 92), true, 8.47},
    {"Copper", QColor(194, 114, 74), true, 8.96},             {"Gold", QColor(222, 182, 64), true, 19.32},
    {"Plastic - White", QColor(238, 238, 234), false, 1.05},  {"Plastic - Black", QColor(42, 44, 48), false, 1.05},
    {"Plastic - Red", QColor(196, 46, 40), false, 1.05},      {"Plastic - Blue", QColor(40, 92, 190), false, 1.05},
    {"Plastic - Green", QColor(52, 148, 72), false, 1.05},    {"Plastic - Orange", QColor(236, 128, 38), false, 1.05},
    {"Plastic - Yellow", QColor(240, 198, 52), false, 1.05},  {"Rubber - Black", QColor(56, 56, 60), false, 1.20},
    {"Wood - Oak", QColor(172, 124, 78), false, 0.75},
};

const Material* findMaterial(const std::string& name) {
    for (const Material& m : kMaterials) {
        if (name == m.name) {
            return &m;
        }
    }
    return nullptr;
}

// What earlier features a preview may refer to: those before the marker that computed.
class TimelineContext : public core::ComputeContext {
public:
    explicit TimelineContext(const core::Timeline& timeline) : m_timeline(timeline) {}
    [[nodiscard]] const core::Feature* earlier(const std::string& id) const override {
        for (std::size_t i = 0; i < m_timeline.marker() && i < m_timeline.size(); ++i) {
            const core::Feature& f = m_timeline.at(i);
            if (f.id() == id) {
                return f.isSuppressed() || f.state() != core::FeatureState::Ok ? nullptr : &f;
            }
        }
        return nullptr;
    }

private:
    const core::Timeline& m_timeline;
};

const char* const kAxisNames[] = {"X axis", "Y axis", "Z axis"};

// Rolls the timeline back to just before an edited feature (or leaves it for a new one).
// Returns the feature being edited, or null.
template <typename F>
F* beginEdit(core::Timeline& timeline, const std::string& id, std::size_t& markerBefore) {
    markerBefore = timeline.marker();
    if (id.empty()) {
        return nullptr;
    }
    auto* feature = dynamic_cast<F*>(timeline.find(id));
    if (feature != nullptr) {
        timeline.setMarker(static_cast<std::size_t>(timeline.indexOf(*feature)));
    }
    return feature;
}


QString dressUpTitle(DressUpFeature::Kind kind) {
    switch (kind) {
    case DressUpFeature::Kind::Fillet:
        return QObject::tr("Fillet");
    case DressUpFeature::Kind::Chamfer:
        return QObject::tr("Chamfer");
    case DressUpFeature::Kind::Shell:
        return QObject::tr("Shell");
    }
    return {};
}

} // namespace

void MainWindow::startRevolve(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    m_markerBeforeEdit = timeline.marker();
    if (!editFeatureId.empty()) {
        auto* feature = dynamic_cast<RevolveFeature*>(timeline.find(editFeatureId));
        if (feature == nullptr) {
            return;
        }
        m_revolveParams = feature->params();
        timeline.setMarker(static_cast<std::size_t>(timeline.indexOf(*feature)));
        recompute();
        m_extrudeParams = {};
        m_extrudeParams.sketchId = m_revolveParams.sketchId;
        m_extrudeParams.profiles = m_revolveParams.profiles;
    } else {
        const SketchFeature* latest = nullptr;
        for (std::size_t i = 0; i < timeline.marker(); ++i) {
            const auto* s = dynamic_cast<const SketchFeature*>(&timeline.at(i));
            if (s != nullptr && !s->isSuppressed() && !s->profiles().empty()) {
                latest = s;
            }
        }
        if (latest == nullptr) {
            statusBar()->showMessage(tr("Nothing to revolve: draw a closed shape in a sketch first."), 6000);
            return;
        }
        m_revolveParams = {};
        if (m_extrudeParams.profiles.empty() || m_extrudeParams.sketchId.empty()) {
            m_extrudeParams = {};
            m_extrudeParams.sketchId = latest->id();
            if (latest->profiles().size() == 1) {
                m_extrudeParams.profiles = {{latest->profiles()[0].u, latest->profiles()[0].v}};
            }
        }
    }

    m_command = Command::Revolve;
    m_panel = new FeaturePanel(this, tr("Revolve"));
    m_panelSelection = m_panel->addSelection(tr("Profiles"));
    m_panelAxis = m_panel->addChoice(tr("Axis"), {});
    m_axisSketchId.clear();
    m_panelSize = m_panel->addAngle(tr("Angle"), m_revolveParams.angle);
    m_panelOperation = m_panel->addChoice(tr("Operation"), {tr("Join"), tr("Cut"), tr("Intersect"), tr("New body")},
                                          static_cast<int>(m_revolveParams.operation));
    fillAxisChoices();
    connect(m_panel, &FeaturePanel::changed, this, &MainWindow::updateCommandPreview);
    connect(m_panel, &QDialog::accepted, this, [this] { finishCommand(true); });
    connect(m_panel, &QDialog::rejected, this, [this] { finishCommand(false); });
    m_panel->showBeside(QRect(mapToGlobal(m_viewport->geometry().topLeft()), m_viewport->size()));
    for (QAction* a : m_modelActions) {
        a->setEnabled(false);
    }
    updateCommandPreview();
    statusBar()->showMessage(tr("Revolve: click profiles, and a sketch line (or choose an axis) to turn them around"));
}

// Lists the profile sketch's lines and the origin axes; keeps the current choice if it
// is still there, else prefers a construction line, else an axis lying in the sketch plane.
void MainWindow::fillAxisChoices() {
    if (m_panelAxis == nullptr || m_axisSketchId == m_extrudeParams.sketchId) {
        return;
    }
    const bool firstFill = m_axisSketchId.empty();
    m_axisSketchId = m_extrudeParams.sketchId;
    const QSignalBlocker block(m_panelAxis);
    m_panelAxis->clear();
    m_axisChoices.clear();
    m_axisChoiceIds.clear();
    const auto* sketch = dynamic_cast<const SketchFeature*>(m_document.timeline().find(m_axisSketchId));
    int preferred = -1;
    if (sketch != nullptr) {
        const auto& geoms = sketch->sketch().geometries();
        int n = 0;
        for (std::size_t i = 0; i < geoms.size(); ++i) {
            if (geoms[i].type != sketch::GeomType::Line) {
                continue;
            }
            ++n;
            QString label = tr("Sketch line %1").arg(n);
            if (geoms[i].construction) {
                label += tr(" (construction)");
                if (preferred < 0) {
                    preferred = static_cast<int>(m_axisChoices.size());
                }
            }
            m_panelAxis->addItem(label);
            m_axisChoices.push_back(static_cast<int>(i));
            m_axisChoiceIds.emplace_back();
        }
    }
    const char* axes[] = {"X axis", "Y axis", "Z axis"};
    for (int k = 0; k < 3; ++k) {
        m_panelAxis->addItem(tr(axes[k]));
        m_axisChoices.push_back(-1 - k);
        m_axisChoiceIds.emplace_back();
    }
    for (const ConstructionAxisFeature* a : availableAxes()) {
        m_panelAxis->addItem(QString::fromStdString(a->name()));
        m_axisChoices.push_back(-10);
        m_axisChoiceIds.push_back(a->id());
    }
    // Keep the feature's own axis when editing.
    int current = -1;
    if (firstFill && !m_commandFeatureId.empty() && !m_revolveParams.axisFeatureId.empty()) {
        const auto it = std::find(m_axisChoiceIds.begin(), m_axisChoiceIds.end(), m_revolveParams.axisFeatureId);
        if (it != m_axisChoiceIds.end()) {
            current = static_cast<int>(it - m_axisChoiceIds.begin());
        }
    } else if (firstFill && !m_commandFeatureId.empty()) {
        const int wanted = m_revolveParams.axis == RevolveFeature::Axis::SketchLine
                               ? m_revolveParams.axisLine
                               : -static_cast<int>(m_revolveParams.axis);
        const auto it = std::find(m_axisChoices.begin(), m_axisChoices.end(), wanted);
        if (it != m_axisChoices.end()) {
            current = static_cast<int>(it - m_axisChoices.begin());
        }
    }
    if (current < 0) {
        current = preferred;
    }
    if (current < 0 && sketch != nullptr) {
        // An origin axis in the sketch plane: Y for XY, Z otherwise.
        const bool flat = std::abs(sketch->plane().normal.z) > 0.9;
        const int axisChoice = flat ? -2 : -3;
        current = static_cast<int>(std::find(m_axisChoices.begin(), m_axisChoices.end(), axisChoice) - m_axisChoices.begin());
    }
    m_panelAxis->setCurrentIndex(std::max(0, current));
}

void MainWindow::startDressUp(DressUpFeature::Kind kind, const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    m_markerBeforeEdit = timeline.marker();
    if (!editFeatureId.empty()) {
        auto* feature = dynamic_cast<DressUpFeature*>(timeline.find(editFeatureId));
        if (feature == nullptr) {
            return;
        }
        m_dressParams = feature->params();
        timeline.setMarker(static_cast<std::size_t>(timeline.indexOf(*feature)));
        recompute();
    } else {
        m_dressParams = {};
        m_dressParams.kind = kind;
        m_dressParams.size = kind == DressUpFeature::Kind::Shell ? 2.0 : 1.0;
    }
    if (m_document.body().isNull()) {
        if (!editFeatureId.empty()) {
            timeline.setMarker(m_markerBeforeEdit);
            recompute();
        }
        m_commandFeatureId.clear();
        statusBar()->showMessage(tr("There is no body to modify yet"), 6000);
        return;
    }
    m_commandInput = m_document.body();
    m_command = Command::DressUp;
    m_extrudeParams = {}; // no profile selection while picking edges
    const QString title = dressUpTitle(m_dressParams.kind);
    m_panel = new FeaturePanel(this, title);
    const bool shell = m_dressParams.kind == DressUpFeature::Kind::Shell;
    m_panelSelection = m_panel->addSelection(shell ? tr("Faces to remove") : tr("Edges"));
    const QString sizeLabel = m_dressParams.kind == DressUpFeature::Kind::Fillet ? tr("Radius")
                              : shell                                             ? tr("Inside thickness")
                                                                                  : tr("Distance");
    m_panelSize = m_panel->addLength(sizeLabel, m_dressParams.size, 0.001);
    m_panelSize->setSingleStep(0.5);
    connect(m_panel, &FeaturePanel::changed, this, &MainWindow::updateCommandPreview);
    connect(m_panel, &QDialog::accepted, this, [this] { finishCommand(true); });
    connect(m_panel, &QDialog::rejected, this, [this] { finishCommand(false); });
    m_panel->showBeside(QRect(mapToGlobal(m_viewport->geometry().topLeft()), m_viewport->size()));
    for (QAction* a : m_modelActions) {
        a->setEnabled(false);
    }
    refreshSketchDisplay();
    updateCommandPreview();
    statusBar()->showMessage(shell ? tr("Shell: click faces to open (none gives a closed hollow body)")
                                   : tr("%1: click edges, or a face for all its edges").arg(title));
}

void MainWindow::readCommandPanel() {
    if (m_panel == nullptr) {
        return;
    }
    if (m_command == Command::DressUp) {
        m_dressParams.size = m_panelSize->value();
        return;
    }
    if (m_command == Command::Axis) {
        return; // picks only
    }
    if (m_command == Command::Plane) {
        if (m_panelSize == nullptr) {
            return;
        }
        if (m_planeParams.kind == ConstructionPlaneFeature::Kind::Offset) {
            m_planeParams.offset = m_panelSize->value();
        } else {
            m_planeParams.angle = m_panelSize->value();
        }
        return;
    }
    if (m_command == Command::Hole) {
        HoleFeature::Params& p = m_holeParams;
        const int sketch = m_panelChoices[0]->currentIndex();
        const std::string chosen = sketch >= 0 && sketch < static_cast<int>(m_choiceIds.size())
                                       ? m_choiceIds[static_cast<std::size_t>(sketch)]
                                       : std::string();
        if (chosen != p.sketchId) {
            p.points.clear(); // they were points of the other sketch
        }
        p.sketchId = chosen;
        p.kind = static_cast<HoleFeature::Kind>(m_panelChoices[1]->currentIndex());
        p.throughAll = m_panelChoices[2]->currentIndex() == 1;
        p.diameter = m_panelLengths[0]->value();
        p.depth = m_panelLengths[1]->value();
        p.tipAngle = m_panelLengths[2]->value();
        p.boreDiameter = m_panelLengths[3]->value();
        p.boreDepth = m_panelLengths[4]->value();
        p.sinkDiameter = m_panelLengths[5]->value();
        p.sinkAngle = m_panelLengths[6]->value();
        return;
    }
    if (m_command == Command::Move) {
        MoveFeature::Params& p = m_moveParams;
        p.copy = m_panelChoices[0]->currentIndex() == 1;
        p.dx = m_panelLengths[0]->value();
        p.dy = m_panelLengths[1]->value();
        p.dz = m_panelLengths[2]->value();
        p.axis = static_cast<MoveFeature::Axis>(m_panelChoices[1]->currentIndex());
        p.angle = m_panelLengths[3]->value();
        return;
    }
    if (m_command == Command::Mirror) {
        m_mirrorParams.join = m_panelChoices[1]->currentIndex() == 0;
        return;
    }
    if (m_command == Command::PressPull) {
        m_pressParams.distance = m_panelSize->value();
        return;
    }
    if (m_command == Command::Thicken) {
        m_thickenParams.thickness = m_panelSize->value();
        m_thickenParams.symmetric = m_panelChoices[0]->currentIndex() == 1;
        m_thickenParams.operation = static_cast<features::BodyOperation>(m_panelOperation->currentIndex());
        return;
    }
    if (m_command == Command::Combine) {
        m_combineParams.operation = static_cast<CombineFeature::Operation>(m_panelChoices[1]->currentIndex());
        m_combineParams.keepTools = m_panelChoices[2]->currentIndex() == 1;
        return;
    }
    if (m_command == Command::Draft) {
        m_draftParams.angle = m_panelSize->value();
        return;
    }
    if (m_command == Command::Thread) {
        m_threadParams.pitch = m_panelSize->value();
        const bool full = m_panelChoices[0]->currentIndex() == 0;
        m_panelLengths[0]->setEnabled(!full);
        m_threadParams.length = full ? 0.0 : m_panelLengths[0]->value();
        updateThreadSize();
        return;
    }
    if (m_command == Command::Scale) {
        m_scaleParams.factor = m_panelSize->value();
        m_scaleParams.aboutOrigin = m_panelChoices[0]->currentIndex() == 1;
        return;
    }
    if (m_command == Command::Split || m_command == Command::Measure || m_command == Command::Properties) {
        return;
    }
    if (m_command == Command::Section) {
        m_sectionParams.offset = m_panelSize->value();
        return;
    }
    if (m_command == Command::Appearance) {
        return;
    }
    if (m_command == Command::Loft) {
        m_loftParams.ruled = m_panelChoices[0]->currentIndex() == 1;
        m_loftParams.operation = static_cast<features::BodyOperation>(m_panelOperation->currentIndex());
        return;
    }
    if (m_command == Command::Rib) {
        m_ribParams.thickness = m_panelLengths[0]->value();
        if (m_ribParams.kind == RibFeature::Kind::Web) {
            m_ribParams.depth = m_panelLengths[1]->value();
        } else {
            m_ribParams.symmetric = m_panelChoices[0]->currentIndex() == 0;
        }
        m_ribParams.operation = static_cast<features::BodyOperation>(m_panelOperation->currentIndex());
        return;
    }
    if (m_command == Command::Pipe) {
        m_pipeParams.diameter = m_panelLengths[0]->value();
        m_pipeParams.wall = m_panelChoices[0]->currentIndex() == 1 ? m_panelLengths[1]->value() : 0.0;
        m_pipeParams.operation = static_cast<features::BodyOperation>(m_panelOperation->currentIndex());
        return;
    }
    if (m_command == Command::Primitive) {
        PrimitiveFeature::Params& p = m_primitiveParams;
        std::size_t i = 0;
        switch (p.kind) {
        case PrimitiveFeature::Kind::Box:
            p.dx = m_panelLengths[i++]->value();
            p.dy = m_panelLengths[i++]->value();
            p.dz = m_panelLengths[i++]->value();
            break;
        case PrimitiveFeature::Kind::Cylinder:
            p.diameter = m_panelLengths[i++]->value();
            p.height = m_panelLengths[i++]->value();
            break;
        case PrimitiveFeature::Kind::Sphere:
            p.diameter = m_panelLengths[i++]->value();
            break;
        case PrimitiveFeature::Kind::Torus:
            p.diameter = m_panelLengths[i++]->value();
            p.tubeDiameter = m_panelLengths[i++]->value();
            break;
        }
        p.origin = {m_panelLengths[i]->value(), m_panelLengths[i + 1]->value(), m_panelLengths[i + 2]->value()};
        p.operation = static_cast<features::BodyOperation>(m_panelOperation->currentIndex());
        return;
    }
    if (m_command == Command::Coil) {
        m_coilParams.turns = m_panelLengths[0]->value();
        m_coilParams.height = m_panelLengths[1]->value();
        m_coilParams.section = m_panelLengths[2]->value();
        m_coilParams.operation = static_cast<features::BodyOperation>(m_panelOperation->currentIndex());
        return;
    }
    if (m_command == Command::Sweep) {
        m_sweepParams.operation = static_cast<features::BodyOperation>(m_panelOperation->currentIndex());
        return;
    }
    if (m_command == Command::Pattern) {
        PatternFeature::Params& p = m_patternParams;
        p.objects = m_panelObjects->currentIndex() == 1 ? PatternFeature::Objects::Bodies
                                                        : PatternFeature::Objects::Features;
        const bool bodies = p.objects == PatternFeature::Objects::Bodies;
        m_panelChoices[0]->setEnabled(!bodies);
        m_panelSelection->setEnabled(bodies);
        const int source = m_panelChoices[0]->currentIndex();
        p.features.clear();
        if (source >= 0 && source < static_cast<int>(m_choiceIds.size())) {
            p.features.push_back(m_choiceIds[static_cast<std::size_t>(source)]);
        }
        // An origin axis (0-2) or a construction axis (3 on) from an axis list.
        auto readAxis = [this](const QComboBox* box, PatternFeature::Axis& axis, std::string& featureId) {
            const int index = box->currentIndex();
            if (index >= 3 && index < static_cast<int>(m_axisChoiceIds.size())) {
                featureId = m_axisChoiceIds[static_cast<std::size_t>(index)];
            } else {
                axis = static_cast<PatternFeature::Axis>(std::clamp(index, 0, 2));
                featureId.clear();
            }
        };
        if (p.kind == PatternFeature::Kind::Circular) {
            readAxis(m_panelChoices[1], p.axis, p.axisFeatureId);
            p.count = m_panelCounts[0]->value();
            p.angle = m_panelLengths[0]->value();
        } else {
            readAxis(m_panelChoices[1], p.direction1, p.direction1FeatureId);
            p.count1 = m_panelCounts[0]->value();
            p.spacing1 = m_panelLengths[0]->value();
            readAxis(m_panelChoices[2], p.direction2, p.direction2FeatureId);
            p.count2 = m_panelCounts[1]->value();
            p.spacing2 = m_panelLengths[1]->value();
        }
        return;
    }
    m_revolveParams.sketchId = m_extrudeParams.sketchId;
    m_revolveParams.profiles = m_extrudeParams.profiles;
    m_revolveParams.angle = m_panelSize->value();
    m_revolveParams.operation = static_cast<features::BodyOperation>(m_panelOperation->currentIndex());
    const int index = m_panelAxis->currentIndex();
    if (index >= 0 && index < static_cast<int>(m_axisChoices.size())) {
        const int choice = m_axisChoices[static_cast<std::size_t>(index)];
        m_revolveParams.axisFeatureId = m_axisChoiceIds[static_cast<std::size_t>(index)];
        if (choice == -10) {
            // a construction axis: axis / axisLine stay as they were
        } else if (choice >= 0) {
            m_revolveParams.axis = RevolveFeature::Axis::SketchLine;
            m_revolveParams.axisLine = choice;
        } else {
            m_revolveParams.axis = static_cast<RevolveFeature::Axis>(-choice);
            m_revolveParams.axisLine = -1;
        }
    }
}

void MainWindow::updateCommandPreview() {
    if (m_panel == nullptr) {
        return;
    }
    readCommandPanel();
    if (m_command == Command::Axis) {
        const auto& p = m_axisParams;
        const auto axis = ConstructionAxisFeature::resolve(m_document.body(), p);
        if (p.kind == ConstructionAxisFeature::Kind::TwoPoints) {
            m_panelSelection->setText(tr("%1 of 2").arg(p.points.size()));
        } else {
            m_panelSelection->setText(axis ? tr("1 selected") : tr("Select"));
        }
        std::vector<viewer::DisplayItem> items;
        for (const kernel::Point3& q : p.points) {
            viewer::DisplayItem dot;
            dot.shape = kernel::makeVertex(q);
            dot.style.color = QColor(40, 120, 230);
            items.push_back(dot);
        }
        if (axis) {
            items.push_back(axisLineItem(*axis, QColor(40, 120, 230), 2.5));
        }
        m_viewport->setLayer("preview", items);
        return;
    }
    if (m_command == Command::Plane) {
        m_panelSelection->setText(planeSelectionText());
        const auto plane = ConstructionPlaneFeature::planeFor(m_planeParams);
        if (!plane) {
            m_viewport->clearLayer("preview");
            return;
        }
        viewer::DisplayItem item;
        const double size = std::max(20.0, kernel::boundingSize(m_document.body()) * 0.45);
        item.shape = kernel::makePlaneSquare(*plane, size);
        item.style.shaded = true;
        item.style.transparency = 0.5;
        item.style.color = QColor(245, 150, 40);
        item.style.onTop = false;
        m_viewport->setLayer("preview", {item});
        return;
    }
    if (m_command == Command::Hole) {
        const bool counterbore = m_holeParams.kind == HoleFeature::Kind::Counterbore;
        const bool countersink = m_holeParams.kind == HoleFeature::Kind::Countersink;
        m_panel->setRowVisible(m_panelLengths[1], !m_holeParams.throughAll);
        m_panel->setRowVisible(m_panelLengths[2], !m_holeParams.throughAll);
        m_panel->setRowVisible(m_panelLengths[3], counterbore);
        m_panel->setRowVisible(m_panelLengths[4], counterbore);
        m_panel->setRowVisible(m_panelLengths[5], countersink);
        m_panel->setRowVisible(m_panelLengths[6], countersink);
        const auto* sketch = dynamic_cast<const SketchFeature*>(m_document.timeline().find(m_holeParams.sketchId));
        // The sketch's points: orange where a hole goes; click to toggle.
        std::vector<viewer::DisplayItem> dots;
        if (sketch != nullptr) {
            const auto all = HoleFeature::pointIndices(*sketch);
            std::erase_if(m_holeParams.points, [&](int i) { return std::find(all.begin(), all.end(), i) == all.end(); });
            for (int i : all) {
                const bool on = m_holeParams.points.empty() ||
                                std::find(m_holeParams.points.begin(), m_holeParams.points.end(), i) != m_holeParams.points.end();
                viewer::DisplayItem dot;
                const auto& g = sketch->sketch().geometry(i);
                dot.shape = kernel::makeVertex(sketch->plane().toWorld(g.a.x, g.a.y));
                dot.style.color = on ? kPickHighlight : QColor(120, 125, 135);
                dot.style.pointSize = 4.0;
                dot.style.pickable = true;
                dot.style.tag = i;
                dots.push_back(dot);
            }
            const int count = m_holeParams.points.empty() ? static_cast<int>(all.size())
                                                          : static_cast<int>(m_holeParams.points.size());
            m_panelLabels[0]->setText(tr("%1 of %2 (click to toggle)").arg(count).arg(all.size()));
        }
        m_viewport->setLayer("holePoints", dots);
        try {
            if (sketch == nullptr) {
                throw std::runtime_error("No sketch chosen");
            }
            viewer::DisplayItem item;
            item.shape = HoleFeature::buildTool(*sketch, m_holeParams);
            item.style.shaded = true;
            item.style.transparency = 0.4;
            item.style.color = QColor(220, 60, 60);
            m_viewport->setLayer("preview", {item});
            m_panel->setMessage({});
        } catch (const std::exception& e) {
            m_viewport->clearLayer("preview");
            m_panel->setMessage(QString::fromUtf8(e.what()));
        }
        return;
    }
    if (m_command == Command::Pattern) {
        const bool bodies = m_patternParams.objects == PatternFeature::Objects::Bodies;
        if (bodies) {
            showBodySelection();
        } else {
            m_viewport->clearLayer("picked");
            m_panelSelection->setText(tr("Choose Bodies to pick them"));
        }
        try {
            const TimelineContext context(m_document.timeline());
            m_viewport->setBody(PatternFeature::apply(m_commandInput, m_patternParams, context), bodies);
            m_panel->setMessage({});
        } catch (const std::exception& e) {
            m_viewport->setBody(m_commandInput, bodies);
            m_panel->setMessage(bodies && m_patternParams.bodies.empty() ? QString() : QString::fromUtf8(e.what()));
        }
        return;
    }
    if (m_command == Command::Appearance) {
        m_panelSelection->setText(tr("Click bodies to apply"));
        updateBodyLooks(m_commandInput, m_appearanceWork);
        m_viewport->setBody(m_commandInput, true);
        return;
    }
    if (m_command == Command::Section) {
        m_panelSelection->setText(QString::fromStdString(m_sectionParams.baseName));
        m_viewport->setSection(ConstructionPlaneFeature::offsetPlane(m_sectionParams.base, m_sectionParams.offset));
        return;
    }
    if (m_command == Command::Properties) {
        const auto solids = kernel::solidsOf(m_commandInput);
        if (m_propertiesBody < 0 || m_propertiesBody >= static_cast<int>(solids.size())) {
            m_panelLabels[0]->setText(tr("Click a body"));
            for (std::size_t i = 1; i < m_panelLabels.size(); ++i) {
                m_panelLabels[i]->setText(QStringLiteral("-"));
            }
            m_viewport->clearLayer("picked");
            return;
        }
        const kernel::Shape& solid = solids[static_cast<std::size_t>(m_propertiesBody)];
        // Its appearance's material, else steel as Fusion assumes.
        const Material* material = &kMaterials[1];
        for (const auto& a : m_document.appearances()) {
            if (kernel::solidAt(m_commandInput, a.at, 1e-4) == m_propertiesBody) {
                if (const Material* m = findMaterial(a.material)) {
                    material = m;
                }
            }
        }
        const kernel::MassProperties m = kernel::massProperties(solid);
        const double grams = m.volume / 1000.0 * material->density;
        auto num = [](double v, int decimals = 3) { return QString::number(v, 'f', decimals); };
        auto point = [&](kernel::Point3 p) { return tr("%1, %2, %3 mm").arg(num(p.x), num(p.y), num(p.z)); };
        m_panelLabels[0]->setText(tr("Body%1").arg(m_propertiesBody + 1));
        m_panelLabels[1]->setText(tr(material->name));
        m_panelLabels[2]->setText(grams >= 1000.0 ? tr("%1 kg").arg(num(grams / 1000.0)) : tr("%1 g").arg(num(grams)));
        m_panelLabels[3]->setText(QString::fromUtf8("%1 mm\xC2\xB3").arg(num(m.volume)));
        m_panelLabels[4]->setText(QString::fromUtf8("%1 mm\xC2\xB2").arg(num(m.area)));
        m_panelLabels[5]->setText(QString::fromUtf8("%1 g/cm\xC2\xB3").arg(num(material->density, 2)));
        m_panelLabels[6]->setText(point(m.centre));
        m_panelLabels[7]->setText(tr("%1 x %2 x %3 mm")
                                      .arg(num(m.boxMax.x - m.boxMin.x), num(m.boxMax.y - m.boxMin.y),
                                           num(m.boxMax.z - m.boxMin.z)));
        viewer::DisplayItem item;
        item.shape = solid;
        item.style.shaded = true;
        item.style.transparency = 0.4;
        item.style.color = QColor(40, 120, 230);
        item.style.onTop = false;
        viewer::DisplayItem centre;
        centre.shape = kernel::makeVertex(m.centre);
        centre.style.color = QColor(220, 60, 60);
        m_viewport->setLayer("picked", {item, centre});
        m_panel->refit();
        return;
    }
    if (m_command == Command::Measure) {
        auto describe = [](const kernel::Shape& s) {
            return kernel::faceCount(s) > 0 ? tr("Face") : tr("Edge");
        };
        auto mm = [](double v) { return QString::number(v, 'f', 3) + " mm"; };
        std::vector<viewer::DisplayItem> picked;
        for (const kernel::Shape& s : m_measurePicks) {
            viewer::DisplayItem item;
            item.shape = s;
            item.style.color = kPickHighlight;
            const bool face = kernel::faceCount(s) > 0;
            item.style.shaded = face;
            item.style.transparency = face ? 0.5 : 0.0;
            item.style.lineWidth = 3.0;
            picked.push_back(item);
        }
        m_viewport->setLayer("picked", picked);
        m_panelLabels[0]->setText(m_measurePicks.empty() ? tr("Click an edge or face") : describe(m_measurePicks[0]));
        m_panelLabels[1]->setText(m_measurePicks.size() < 2 ? tr("(optional)") : describe(m_measurePicks[1]));
        QString size;
        QString distance;
        QString angle;
        std::vector<viewer::DisplayItem> lines;
        std::vector<viewer::DisplayLabel> labels;
        if (m_measurePicks.size() == 1) {
            const kernel::Shape& s = m_measurePicks[0];
            size = kernel::faceCount(s) > 0 ? tr("Area %1 mm²").arg(QString::number(kernel::surfaceArea(s), 'f', 3))
                                            : tr("Length %1").arg(mm(kernel::edgeLength(s)));
        } else if (m_measurePicks.size() == 2) {
            try {
                const kernel::Closest c = kernel::closest(m_measurePicks[0], m_measurePicks[1]);
                distance = mm(c.distance);
                const double dx = c.b.x - c.a.x;
                const double dy = c.b.y - c.a.y;
                const double dz = c.b.z - c.a.z;
                distance += tr("   (X %1  Y %2  Z %3)")
                                .arg(QString::number(dx, 'f', 2), QString::number(dy, 'f', 2), QString::number(dz, 'f', 2));
                if (c.distance > 1e-9) {
                    viewer::DisplayItem line;
                    line.shape = kernel::makeSegment(c.a, c.b);
                    line.style.color = QColor(6, 150, 215);
                    line.style.lineWidth = 2.0;
                    lines.push_back(line);
                    viewer::DisplayLabel label;
                    label.position = {(c.a.x + c.b.x) / 2.0, (c.a.y + c.b.y) / 2.0, (c.a.z + c.b.z) / 2.0};
                    label.text = mm(c.distance);
                    label.color = QColor(6, 110, 180);
                    labels.push_back(label);
                }
            } catch (const std::exception& e) {
                distance = QString::fromUtf8(e.what());
            }
            if (const auto a = kernel::angleBetween(m_measurePicks[0], m_measurePicks[1])) {
                angle = QString::number(*a * 180.0 / std::numbers::pi, 'f', 2) + QString::fromUtf8("\u00B0");
            }
        }
        m_panelLabels[2]->setText(size.isEmpty() ? QString::fromUtf8("\u2014") : size);
        m_panelLabels[3]->setText(distance.isEmpty() ? QString::fromUtf8("\u2014") : distance);
        m_panelLabels[4]->setText(angle.isEmpty() ? QString::fromUtf8("\u2014") : angle);
        m_viewport->setLayer("preview", lines, labels);
        m_panel->refit();
        return;
    }
    if (m_command == Command::Primitive) {
        try {
            viewer::DisplayItem item;
            item.shape = PrimitiveFeature::tool(m_primitiveParams);
            item.style.shaded = true;
            item.style.transparency = 0.45;
            item.style.onTop = false;
            item.style.color = m_primitiveParams.operation == features::BodyOperation::Cut ? QColor(220, 60, 60)
                                                                                           : QColor(60, 140, 230);
            m_viewport->setLayer("preview", {item});
            m_panel->setMessage({});
        } catch (const std::exception& e) {
            m_viewport->clearLayer("preview");
            m_panel->setMessage(QString::fromUtf8(e.what()));
        }
        return;
    }
    if (m_command == Command::Rib) {
        const auto count = static_cast<int>(m_ribParams.curves.size());
        m_panelSelection->setText(count == 0 ? tr("Click open sketch curves") : tr("%n selected", nullptr, count));
        refreshSketchDisplay();
        try {
            const TimelineContext context(m_document.timeline());
            viewer::DisplayItem item;
            item.shape = RibFeature::buildTool(m_ribParams, m_commandInput, [&context](const std::string& id) {
                return dynamic_cast<const SketchFeature*>(context.earlier(id));
            });
            item.style.shaded = true;
            item.style.transparency = 0.45;
            item.style.onTop = false;
            item.style.color = m_ribParams.operation == features::BodyOperation::Cut ? QColor(220, 60, 60)
                                                                                      : QColor(60, 140, 230);
            m_viewport->setLayer("preview", {item});
            m_panel->setMessage({});
        } catch (const std::exception& e) {
            m_viewport->clearLayer("preview");
            m_panel->setMessage(count == 0 ? QString() : QString::fromUtf8(e.what()));
        }
        return;
    }
    if (m_command == Command::Pipe || m_command == Command::Coil) {
        const auto find = [this](const std::string& id) {
            const TimelineContext context(m_document.timeline());
            return dynamic_cast<const SketchFeature*>(context.earlier(id));
        };
        const bool pipe = m_command == Command::Pipe;
        const std::string& sid = pipe ? m_pipeParams.pathSketchId : m_coilParams.sketchId;
        m_panelSelection->setText(sid.empty() ? (pipe ? tr("Click a sketch curve") : tr("Click a sketch circle"))
                                              : tr("Selected"));
        if (pipe) {
            m_panel->setRowVisible(m_panelLengths[1], m_panelChoices[0]->currentIndex() == 1);
        }
        refreshSketchDisplay();
        try {
            viewer::DisplayItem item;
            item.shape = pipe ? PipeFeature::buildTool(m_pipeParams, find) : CoilFeature::buildTool(m_coilParams, find);
            item.style.shaded = true;
            item.style.transparency = 0.45;
            item.style.onTop = false;
            const auto op = pipe ? m_pipeParams.operation : m_coilParams.operation;
            item.style.color = op == features::BodyOperation::Cut ? QColor(220, 60, 60) : QColor(60, 140, 230);
            m_viewport->setLayer("preview", {item});
            m_panel->setMessage({});
        } catch (const std::exception& e) {
            m_viewport->clearLayer("preview");
            m_panel->setMessage(sid.empty() ? QString() : QString::fromUtf8(e.what()));
        }
        return;
    }
    if (m_command == Command::Loft || m_command == Command::Sweep) {
        const auto find = [this](const std::string& id) {
            const TimelineContext context(m_document.timeline());
            return dynamic_cast<const SketchFeature*>(context.earlier(id));
        };
        features::BodyOperation op = features::BodyOperation::Join;
        std::vector<viewer::DisplayItem> path;
        if (m_command == Command::Loft) {
            const auto n = static_cast<int>(m_loftParams.sections.size());
            m_panelSelection->setText(n == 0 ? tr("Click profiles in order") : tr("%n in order", nullptr, n));
            op = m_loftParams.operation;
        } else {
            m_panelSelection->setText(m_sweepParams.profile.sketchId.empty() ? tr("Click a profile") : tr("1 selected"));
            const SketchFeature* pathSketch = find(m_sweepParams.pathSketchId);
            m_panelLabels[0]->setText(pathSketch == nullptr ? tr("Click a sketch curve") : tr("Selected"));
            if (pathSketch != nullptr) {
                try {
                    for (const kernel::Shape& e : SweepFeature::pathEdges(*pathSketch, m_sweepParams.pathCurve)) {
                        viewer::DisplayItem item;
                        item.shape = e;
                        item.style.color = kPickHighlight;
                        item.style.lineWidth = 3.0;
                        path.push_back(item);
                    }
                } catch (const std::exception&) {
                }
            }
            op = m_sweepParams.operation;
        }
        m_viewport->setLayer("picked", path);
        refreshSketchDisplay();
        try {
            viewer::DisplayItem item;
            item.shape = m_command == Command::Loft ? LoftFeature::buildTool(m_loftParams, find)
                                                    : SweepFeature::buildTool(m_sweepParams, find);
            item.style.shaded = true;
            item.style.transparency = 0.45;
            item.style.onTop = false;
            item.style.color = op == features::BodyOperation::Cut ? QColor(220, 60, 60) : QColor(60, 140, 230);
            m_viewport->setLayer("preview", {item});
            m_panel->setMessage({});
        } catch (const std::exception& e) {
            m_viewport->clearLayer("preview");
            const bool started = m_command == Command::Loft ? m_loftParams.sections.size() >= 2
                                                            : !m_sweepParams.profile.sketchId.empty() &&
                                                                  !m_sweepParams.pathSketchId.empty();
            m_panel->setMessage(started ? QString::fromUtf8(e.what()) : QString());
        }
        return;
    }
    if (m_command == Command::Move || m_command == Command::Mirror || m_command == Command::PressPull ||
        m_command == Command::Combine || m_command == Command::Split || m_command == Command::Scale ||
        m_command == Command::Draft || m_command == Command::Thread || m_command == Command::Thicken) {
        if (m_command == Command::Mirror || m_command == Command::Split || m_command == Command::Draft) {
            // Planes can be clicked only while the panel picks the plane; else bodies win.
            const bool planeMode = m_panelChoices[0]->currentIndex() == 1;
            if (planeMode != m_planesPickable) {
                showPlaneChoices(planeMode);
                refreshSketchDisplay();
            }
        }
        showBodySelection();
        try {
            kernel::Shape result;
            if (m_command == Command::Move) {
                result = MoveFeature::apply(m_commandInput, m_moveParams);
            } else if (m_command == Command::Mirror) {
                result = MirrorFeature::apply(m_commandInput, m_mirrorParams);
            } else if (m_command == Command::Combine) {
                result = CombineFeature::apply(m_commandInput, m_combineParams);
            } else if (m_command == Command::Split) {
                result = SplitBodyFeature::apply(m_commandInput, m_splitParams);
            } else if (m_command == Command::Scale) {
                result = ScaleFeature::apply(m_commandInput, m_scaleParams);
            } else if (m_command == Command::Draft) {
                result = DraftFeature::apply(m_commandInput, m_draftParams);
            } else if (m_command == Command::Thread) {
                result = m_threadHasFace ? ThreadFeature::apply(m_commandInput, m_threadParams) : m_commandInput;
            } else if (m_command == Command::Thicken) {
                result = ThickenFeature::apply(m_commandInput, m_thickenParams);
            } else {
                result = PressPullFeature::apply(m_commandInput, m_pressParams);
            }
            m_viewport->setBody(result, true);
            m_panel->setMessage({});
        } catch (const std::exception& e) {
            m_viewport->setBody(m_commandInput, true);
            const bool nothing = m_command == Command::PressPull ? m_pressParams.faces.empty()
                                 : m_command == Command::Draft   ? m_draftParams.faces.empty()
                                 : m_command == Command::Thicken ? m_thickenParams.faces.empty()
                                 : m_command == Command::Thread  ? !m_threadHasFace
                                 : m_command == Command::Combine ? !m_combineHasTarget || m_combineParams.tools.empty()
                                                                 : pickedBodies()->empty();
            m_panel->setMessage(nothing ? QString() : QString::fromUtf8(e.what()));
        }
        return;
    }
    if (m_command == Command::Revolve) {
        const auto count = static_cast<int>(m_revolveParams.profiles.size());
        m_panelSelection->setText(count == 0 ? tr("Click profiles in the view") : tr("%n selected", nullptr, count));
        refreshSketchDisplay();
        const auto* sketch = dynamic_cast<const SketchFeature*>(m_document.timeline().find(m_revolveParams.sketchId));
        if (sketch == nullptr || m_revolveParams.profiles.empty()) {
            m_viewport->clearLayer("preview");
            m_panel->setMessage({});
            return;
        }
        try {
            viewer::DisplayItem item;
            std::optional<kernel::Line3> axis;
            if (const auto* a = dynamic_cast<const ConstructionAxisFeature*>(
                    m_document.timeline().find(m_revolveParams.axisFeatureId))) {
                axis = a->axis();
            }
            item.shape = RevolveFeature::buildTool(*sketch, m_revolveParams, axis);
            item.style.shaded = true;
            item.style.transparency = 0.45;
            item.style.onTop = false;
            item.style.color = m_revolveParams.operation == features::BodyOperation::Cut ? QColor(220, 60, 60)
                                                                                         : QColor(60, 140, 230);
            m_viewport->setLayer("preview", {item});
            m_panel->setMessage({});
        } catch (const std::exception& e) {
            m_viewport->clearLayer("preview");
            m_panel->setMessage(QString::fromUtf8(e.what()));
        }
        return;
    }

    // Dress-up: show the result, with the picked edges or faces highlighted.
    const bool shell = m_dressParams.kind == DressUpFeature::Kind::Shell;
    const auto count = static_cast<int>(m_dressParams.refs.size());
    m_panelSelection->setText(count == 0 ? (shell ? tr("None (closed hollow)") : tr("Click edges in the view"))
                                         : tr("%n selected", nullptr, count));
    std::vector<viewer::DisplayItem> picked;
    try {
        for (const kernel::Shape& s : DressUpFeature::resolve(m_commandInput, m_dressParams)) {
            viewer::DisplayItem item;
            item.shape = s;
            item.style.color = kPickHighlight;
            if (shell) {
                item.style.shaded = true;
                item.style.transparency = 0.5;
            } else {
                item.style.lineWidth = 3.0;
            }
            picked.push_back(item);
        }
    } catch (const std::exception&) {
        // Reported below by apply().
    }
    m_viewport->setLayer("picked", picked);
    if (m_dressParams.refs.empty() && !shell) {
        m_viewport->setBody(m_commandInput, true);
        m_panel->setMessage({});
        return;
    }
    try {
        m_viewport->setBody(DressUpFeature::apply(m_commandInput, m_dressParams), true);
        m_panel->setMessage({});
    } catch (const std::exception& e) {
        m_viewport->setBody(m_commandInput, true);
        m_panel->setMessage(QString::fromUtf8(e.what()));
    }
}

void MainWindow::dressUpClick(const kernel::Point3& at) {
    const double px = m_viewport->pixelSize();
    auto& refs = m_dressParams.refs;
    // Whether a reference points at `shape` of the input body.
    auto refersTo = [this](const kernel::Point3& ref, const kernel::Shape& shape, bool face) {
        const auto found = face ? kernel::findFace(m_commandInput, ref, 1e-4) : kernel::findEdge(m_commandInput, ref, 1e-4);
        return found && kernel::sameShape(*found, shape);
    };
    if (m_dressParams.kind == DressUpFeature::Kind::Shell) {
        const auto face = kernel::findFace(m_commandInput, at, std::max(8.0 * px, m_dressParams.size * 1.5));
        if (!face) {
            return;
        }
        const auto before = refs.size();
        std::erase_if(refs, [&](const kernel::Point3& r) { return refersTo(r, *face, true); });
        if (refs.size() == before) {
            refs.push_back(kernel::pointOnFace(*face, at));
        }
        updateCommandPreview();
        return;
    }
    // An edge near the click (the preview may already have rounded it away), else every
    // edge of the face under the click.
    const double reach = std::max(8.0 * px, m_dressParams.size * 1.5);
    std::vector<kernel::Shape> edges;
    if (const auto edge = kernel::findEdge(m_commandInput, at, std::max(8.0 * px, 1e-3))) {
        edges = {*edge};
    } else if (const auto near = kernel::findEdge(m_commandInput, at, reach)) {
        edges = {*near};
    } else if (const auto face = kernel::findFace(m_commandInput, at, reach)) {
        edges = kernel::edgesOf(*face);
    }
    if (edges.empty()) {
        return;
    }
    auto selected = [&](const kernel::Shape& e) {
        return std::any_of(refs.begin(), refs.end(), [&](const kernel::Point3& r) { return refersTo(r, e, false); });
    };
    const bool allSelected = std::all_of(edges.begin(), edges.end(), selected);
    for (const kernel::Shape& e : edges) {
        if (allSelected) {
            std::erase_if(refs, [&](const kernel::Point3& r) { return refersTo(r, e, false); });
        } else if (!selected(e)) {
            refs.push_back(kernel::edgeMidpoint(e));
        }
    }
    updateCommandPreview();
}

void MainWindow::finishCommand(bool accepted) {
    if (m_panel == nullptr) {
        return;
    }
    readCommandPanel();
    FeaturePanel* panel = m_panel;
    const auto expressions = panel->expressions();
    m_panel = nullptr;
    panel->hide();
    panel->deleteLater();
    const Command command = m_command;
    m_command = Command::None;
    m_panelSelection = nullptr;
    m_panelSize = nullptr;
    m_panelAxis = nullptr;
    m_panelOperation = nullptr;
    m_panelChoices.clear();
    m_panelLengths.clear();
    m_panelCounts.clear();
    m_panelLabels.clear();
    m_viewport->clearLayer("preview");
    m_viewport->clearLayer("picked");
    m_viewport->clearLayer("planes");
    m_viewport->clearLayer("axes");
    m_viewport->clearLayer("holePoints");
    for (QAction* a : m_modelActions) {
        a->setEnabled(true);
    }

    if (command == Command::Appearance) {
        if (accepted) {
            m_document.appearances() = m_appearanceWork;
        }
        m_appearanceWork.clear();
        m_commandInput = {};
        recompute();
        recordHistory();
        return;
    }
    if (command == Command::Section) {
        if (accepted) {
            m_section = ConstructionPlaneFeature::offsetPlane(m_sectionParams.base, m_sectionParams.offset);
        }
        m_viewport->setSection(m_section);
        m_sectionAction->setChecked(m_section.has_value());
        refreshSketchDisplay();
        return;
    }
    auto& timeline = m_document.timeline();
    const bool shell = m_dressParams.kind == DressUpFeature::Kind::Shell;
    QString problem;
    switch (command) {
    case Command::Revolve:
        problem = m_revolveParams.profiles.empty() ? tr("Revolve cancelled: no profiles were selected") : QString();
        break;
    case Command::DressUp:
        problem = !shell && m_dressParams.refs.empty()
                      ? tr("%1 cancelled: no edges were selected").arg(dressUpTitle(m_dressParams.kind))
                      : QString();
        break;
    case Command::Hole:
        problem = m_holeParams.sketchId.empty() ? tr("Hole cancelled: no sketch with points") : QString();
        break;
    case Command::Pattern:
        problem = (m_patternParams.objects == PatternFeature::Objects::Bodies ? m_patternParams.bodies.empty()
                                                                              : m_patternParams.features.empty())
                      ? tr("Pattern cancelled: nothing to pattern")
                      : QString();
        break;
    case Command::Move:
        problem = m_moveParams.bodies.empty() ? tr("Move cancelled: no bodies were selected") : QString();
        break;
    case Command::Mirror:
        problem = m_mirrorParams.bodies.empty() ? tr("Mirror cancelled: no bodies were selected") : QString();
        break;
    case Command::PressPull:
        problem = m_pressParams.faces.empty() ? tr("Press Pull cancelled: no faces were selected") : QString();
        break;
    case Command::Combine:
        problem = !m_combineHasTarget || m_combineParams.tools.empty()
                      ? tr("Combine cancelled: pick a target body and tool bodies")
                      : QString();
        break;
    case Command::Draft:
        problem = m_draftParams.faces.empty() ? tr("Draft cancelled: no faces were selected") : QString();
        break;
    case Command::Thicken:
        problem = m_thickenParams.faces.empty() ? tr("Thicken cancelled: no faces were selected") : QString();
        break;
    case Command::Thread:
        problem = !m_threadHasFace ? tr("Thread cancelled: no face was selected") : QString();
        break;
    case Command::Axis:
        problem = !ConstructionAxisFeature::resolve(m_document.body(), m_axisParams)
                      ? tr("%1 cancelled: pick what it goes through")
                            .arg(tr(ConstructionAxisFeature::kindName(m_axisParams.kind)))
                      : QString();
        break;
    case Command::Plane:
        problem = !ConstructionPlaneFeature::planeFor(m_planeParams)
                      ? tr("%1 cancelled: its references don't define a plane")
                            .arg(tr(ConstructionPlaneFeature::kindName(m_planeParams.kind)))
                      : QString();
        break;
    case Command::Split:
        problem = m_splitParams.bodies.empty() ? tr("Split Body cancelled: no bodies were selected") : QString();
        break;
    case Command::Scale:
        problem = m_scaleParams.bodies.empty() ? tr("Scale cancelled: no bodies were selected") : QString();
        break;
    case Command::Loft:
        problem = m_loftParams.sections.size() < 2 ? tr("Loft cancelled: it needs two or more profiles") : QString();
        break;
    case Command::Rib:
        problem = m_ribParams.curves.empty() ? tr("%1 cancelled: no curves were picked")
                                                   .arg(m_ribParams.kind == RibFeature::Kind::Web ? tr("Web") : tr("Rib"))
                                             : QString();
        break;
    case Command::Pipe:
        problem = m_pipeParams.pathSketchId.empty() ? tr("Pipe cancelled: no path was picked") : QString();
        break;
    case Command::Coil:
        problem = m_coilParams.sketchId.empty() ? tr("Coil cancelled: no circle was picked") : QString();
        break;
    case Command::Primitive:
        try {
            PrimitiveFeature::tool(m_primitiveParams);
        } catch (const std::exception& e) {
            problem = tr("%1 cancelled: %2")
                          .arg(tr(PrimitiveFeature::kindName(m_primitiveParams.kind)), QString::fromUtf8(e.what()));
        }
        break;
    case Command::Sweep:
        problem = m_sweepParams.profile.sketchId.empty() || m_sweepParams.pathSketchId.empty()
                      ? tr("Sweep cancelled: it needs a profile and a path")
                      : QString();
        break;
    default:
        break;
    }
    if (accepted && !problem.isEmpty()) {
        statusBar()->showMessage(problem, 6000);
        accepted = false;
    }
    if (accepted && m_commandFeatureId.empty()) {
        const std::string id = m_document.nextFeatureId();
        switch (command) {
        case Command::Revolve:
            timeline.insert(std::make_unique<RevolveFeature>(id, uniqueName("Revolve"), m_revolveParams));
            if (auto* sketch = dynamic_cast<SketchFeature*>(timeline.find(m_revolveParams.sketchId))) {
                sketch->setVisible(false);
            }
            break;
        case Command::DressUp:
            timeline.insert(std::make_unique<DressUpFeature>(
                id, uniqueName(dressUpTitle(m_dressParams.kind).toStdString()), m_dressParams));
            break;
        case Command::Plane:
            timeline.insert(std::make_unique<ConstructionPlaneFeature>(id, uniqueName("Plane"), m_planeParams));
            break;
        case Command::Axis:
            timeline.insert(std::make_unique<ConstructionAxisFeature>(id, uniqueName("Axis"), m_axisParams));
            break;
        case Command::Hole:
            timeline.insert(std::make_unique<HoleFeature>(id, uniqueName("Hole"), m_holeParams));
            if (auto* sketch = dynamic_cast<SketchFeature*>(timeline.find(m_holeParams.sketchId))) {
                sketch->setVisible(false);
            }
            break;
        case Command::Pattern:
            timeline.insert(std::make_unique<PatternFeature>(
                id, uniqueName(m_patternParams.kind == PatternFeature::Kind::Circular ? "CircularPattern" : "RectangularPattern"),
                m_patternParams));
            break;
        case Command::Move:
            timeline.insert(std::make_unique<MoveFeature>(id, uniqueName(m_moveParams.copy ? "Copy" : "Move"), m_moveParams));
            break;
        case Command::Mirror:
            timeline.insert(std::make_unique<MirrorFeature>(id, uniqueName("Mirror"), m_mirrorParams));
            break;
        case Command::PressPull:
            timeline.insert(std::make_unique<PressPullFeature>(id, uniqueName("PressPull"), m_pressParams));
            break;
        case Command::Combine:
            timeline.insert(std::make_unique<CombineFeature>(id, uniqueName("Combine"), m_combineParams));
            break;
        case Command::Measure:
        case Command::Properties:
            break; // measuring changes nothing
        case Command::Section:
        case Command::Appearance:
            break; // handled above
        case Command::Draft:
            timeline.insert(std::make_unique<DraftFeature>(id, uniqueName("Draft"), m_draftParams));
            break;
        case Command::Thicken:
            timeline.insert(std::make_unique<ThickenFeature>(id, uniqueName("Thicken"), m_thickenParams));
            break;
        case Command::Thread:
            timeline.insert(std::make_unique<ThreadFeature>(id, uniqueName("Thread"), m_threadParams));
            break;
        case Command::Split:
            timeline.insert(std::make_unique<SplitBodyFeature>(id, uniqueName("SplitBody"), m_splitParams));
            break;
        case Command::Scale:
            timeline.insert(std::make_unique<ScaleFeature>(id, uniqueName("Scale"), m_scaleParams));
            break;
        case Command::Loft:
            timeline.insert(std::make_unique<LoftFeature>(id, uniqueName("Loft"), m_loftParams));
            for (const auto& section : m_loftParams.sections) {
                if (auto* sketch = dynamic_cast<SketchFeature*>(timeline.find(section.sketchId))) {
                    sketch->setVisible(false);
                }
            }
            break;
        case Command::Rib:
            timeline.insert(std::make_unique<RibFeature>(
                id, uniqueName(m_ribParams.kind == RibFeature::Kind::Web ? "Web" : "Rib"), m_ribParams));
            if (auto* sketch = dynamic_cast<SketchFeature*>(timeline.find(m_ribParams.sketchId))) {
                sketch->setVisible(false);
            }
            break;
        case Command::Pipe:
            timeline.insert(std::make_unique<PipeFeature>(id, uniqueName("Pipe"), m_pipeParams));
            if (auto* sketch = dynamic_cast<SketchFeature*>(timeline.find(m_pipeParams.pathSketchId))) {
                sketch->setVisible(false);
            }
            break;
        case Command::Primitive:
            timeline.insert(std::make_unique<PrimitiveFeature>(
                id, uniqueName(PrimitiveFeature::kindName(m_primitiveParams.kind)), m_primitiveParams));
            break;
        case Command::Coil:
            timeline.insert(std::make_unique<CoilFeature>(id, uniqueName("Coil"), m_coilParams));
            if (auto* sketch = dynamic_cast<SketchFeature*>(timeline.find(m_coilParams.sketchId))) {
                sketch->setVisible(false);
            }
            break;
        case Command::Sweep:
            timeline.insert(std::make_unique<SweepFeature>(id, uniqueName("Sweep"), m_sweepParams));
            for (const std::string& sid : {m_sweepParams.profile.sketchId, m_sweepParams.pathSketchId}) {
                if (auto* sketch = dynamic_cast<SketchFeature*>(timeline.find(sid))) {
                    sketch->setVisible(false);
                }
            }
            break;
        case Command::None:
            break;
        }
        if (core::Feature* added = timeline.find(id)) {
            added->setExpressions(expressions);
        }
    } else if (!m_commandFeatureId.empty()) {
        if (accepted) {
            core::Feature* f = timeline.find(m_commandFeatureId);
            if (f != nullptr) {
                f->setExpressions(expressions);
            }
            if (auto* r = dynamic_cast<RevolveFeature*>(f)) {
                r->setParams(m_revolveParams);
            } else if (auto* d = dynamic_cast<DressUpFeature*>(f)) {
                d->setParams(m_dressParams);
            } else if (auto* pl = dynamic_cast<ConstructionPlaneFeature*>(f)) {
                pl->setParams(m_planeParams);
            } else if (auto* ax = dynamic_cast<ConstructionAxisFeature*>(f)) {
                ax->setParams(m_axisParams);
            } else if (auto* h = dynamic_cast<HoleFeature*>(f)) {
                h->setParams(m_holeParams);
            } else if (auto* pt = dynamic_cast<PatternFeature*>(f)) {
                pt->setParams(m_patternParams);
            } else if (auto* mv = dynamic_cast<MoveFeature*>(f)) {
                mv->setParams(m_moveParams);
            } else if (auto* mi = dynamic_cast<MirrorFeature*>(f)) {
                mi->setParams(m_mirrorParams);
            } else if (auto* pp = dynamic_cast<PressPullFeature*>(f)) {
                pp->setParams(m_pressParams);
            } else if (auto* tk = dynamic_cast<ThickenFeature*>(f)) {
                tk->setParams(m_thickenParams);
            } else if (auto* lo = dynamic_cast<LoftFeature*>(f)) {
                lo->setParams(m_loftParams);
            } else if (auto* df = dynamic_cast<DraftFeature*>(f)) {
                df->setParams(m_draftParams);
            } else if (auto* th = dynamic_cast<ThreadFeature*>(f)) {
                th->setParams(m_threadParams);
            } else if (auto* cb = dynamic_cast<CombineFeature*>(f)) {
                cb->setParams(m_combineParams);
            } else if (auto* spf = dynamic_cast<SplitBodyFeature*>(f)) {
                spf->setParams(m_splitParams);
            } else if (auto* scf = dynamic_cast<ScaleFeature*>(f)) {
                scf->setParams(m_scaleParams);
            } else if (auto* sw = dynamic_cast<SweepFeature*>(f)) {
                sw->setParams(m_sweepParams);
            } else if (auto* rb = dynamic_cast<RibFeature*>(f)) {
                rb->setParams(m_ribParams);
            } else if (auto* pi = dynamic_cast<PipeFeature*>(f)) {
                pi->setParams(m_pipeParams);
            } else if (auto* co = dynamic_cast<CoilFeature*>(f)) {
                co->setParams(m_coilParams);
            } else if (auto* pr = dynamic_cast<PrimitiveFeature*>(f)) {
                pr->setParams(m_primitiveParams);
            }
        }
        timeline.setMarker(m_markerBeforeEdit);
    }
    m_commandFeatureId.clear();
    m_commandInput = {};
    m_measurePicks.clear();
    m_extrudeParams = {};
    m_axisSketchId.clear();
    m_choiceIds.clear();
    recompute();
    recordHistory();
}

void MainWindow::openCommandPanel() {
    if (!m_commandFeatureId.empty()) {
        if (const core::Feature* f = m_document.timeline().find(m_commandFeatureId)) {
            m_panel->setExpressions(f->expressions());
        }
    }
    connect(m_panel, &FeaturePanel::changed, this, &MainWindow::updateCommandPreview);
    connect(m_panel, &QDialog::accepted, this, [this] { finishCommand(true); });
    connect(m_panel, &QDialog::rejected, this, [this] { finishCommand(false); });
    m_panel->showBeside(QRect(mapToGlobal(m_viewport->geometry().topLeft()), m_viewport->size()));
    for (QAction* a : m_modelActions) {
        a->setEnabled(false);
    }
    refreshSketchDisplay();
    updateCommandPreview();
}

void MainWindow::startPlane(ConstructionPlaneFeature::Kind kind, const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    using Kind = ConstructionPlaneFeature::Kind;
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<ConstructionPlaneFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_planeParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_planeParams = {};
        m_planeParams.kind = kind;
        if (kind != Kind::Offset) {
            m_planeParams.baseName.clear();
            m_planeParams.offset = 0.0;
        }
    }
    kind = m_planeParams.kind;
    m_command = Command::Plane;
    m_panel = new FeaturePanel(this, tr(ConstructionPlaneFeature::kindName(kind)));
    m_panelSize = nullptr;
    QString hint;
    switch (kind) {
    case Kind::Offset:
        m_panelSelection = m_panel->addSelection(tr("Plane"));
        m_panelSize = m_panel->addLength(tr("Distance"), m_planeParams.offset);
        hint = tr("Offset Plane: click an origin plane, construction plane or flat face, then set the distance");
        break;
    case Kind::Angle:
        m_panelSelection = m_panel->addSelection(tr("Line"));
        m_panelSize = m_panel->addAngle(tr("Angle"), m_planeParams.angle);
        hint = tr("Plane at Angle: click a straight edge or an origin axis, then set the angle");
        break;
    case Kind::Midplane:
        m_panelSelection = m_panel->addSelection(tr("Planes"));
        hint = tr("Midplane: click two origin planes, construction planes or flat faces");
        break;
    case Kind::ThreePoints:
        m_panelSelection = m_panel->addSelection(tr("Points"));
        hint = tr("Plane Through Three Points: click three corners of the body");
        break;
    case Kind::Tangent:
        m_panelSelection = m_panel->addSelection(tr("Face"));
        m_panelSize = m_panel->addAngle(tr("Angle"), m_planeParams.angle);
        hint = tr("Tangent Plane: click a cylindrical face where the plane should touch it");
        break;
    }
    // Origin planes to pick from (Offset, Midplane); the body's faces are pickable either way.
    showPlaneChoices(kind == Kind::Offset || kind == Kind::Midplane);
    showOriginAxes(kind == Kind::Angle);
    openCommandPanel();
    statusBar()->showMessage(hint);
}

// A plane picked for Offset or Midplane: an origin plane, a construction plane or a flat face.
std::optional<std::pair<kernel::Plane, std::string>> MainWindow::pickedPlane(const viewer::Pick& pick) {
    if (pick.layer == "planes" && pick.tag >= 0 && pick.tag < 3) {
        const kernel::Plane planes[] = {kernel::Plane::xy(), kernel::Plane::xz(), kernel::Plane::yz()};
        const char* names[] = {"XY", "XZ", "YZ"};
        return std::make_pair(planes[pick.tag], std::string(names[pick.tag]));
    }
    if (pick.layer == "construction" && pick.tag >= 0 && pick.tag < static_cast<int>(m_constructionIds.size())) {
        const auto* f = dynamic_cast<const ConstructionPlaneFeature*>(
            m_document.timeline().find(m_constructionIds[static_cast<std::size_t>(pick.tag)]));
        if (f == nullptr || f->id() == m_commandFeatureId) {
            return std::nullopt;
        }
        return std::make_pair(f->plane(), f->name());
    }
    if (pick.layer == "body" && !pick.face.isNull()) {
        const auto plane = kernel::planeOfFace(pick.face);
        if (!plane) {
            statusBar()->showMessage(tr("That face is not flat"), 4000);
            return std::nullopt;
        }
        return std::make_pair(*plane, std::string("Face"));
    }
    return std::nullopt;
}

void MainWindow::planeClicked(const viewer::Pick& pick) {
    using Kind = ConstructionPlaneFeature::Kind;
    auto& p = m_planeParams;
    const double reach = std::max(10.0 * m_viewport->pixelSize(), 1e-3);
    switch (p.kind) {
    case Kind::Offset: {
        const auto picked = pickedPlane(pick);
        if (!picked) {
            return;
        }
        p.base = picked->first;
        p.baseName = picked->second;
        break;
    }
    case Kind::Midplane: {
        const auto picked = pickedPlane(pick);
        if (!picked) {
            return;
        }
        if (p.baseName.empty() || p.base2) {
            p.base = picked->first; // first pick, or starting again after two
            p.baseName = picked->second;
            p.base2.reset();
            p.base2Name.clear();
        } else {
            p.base2 = picked->first;
            p.base2Name = picked->second;
        }
        break;
    }
    case Kind::Angle: {
        if (pick.layer == "axes" && pick.tag >= 0 && pick.tag < 3) {
            const char* names[] = {"X axis", "Y axis", "Z axis"};
            p.axisOrigin = kernel::Point3{};
            p.axisDirection = {pick.tag == 0 ? 1.0 : 0.0, pick.tag == 1 ? 1.0 : 0.0, pick.tag == 2 ? 1.0 : 0.0};
            p.baseName = names[pick.tag];
            break;
        }
        if (pick.layer != "body" || !pick.point) {
            return;
        }
        const auto edge = kernel::findEdge(m_document.body(), *pick.point, reach);
        const auto line = edge ? kernel::lineOfEdge(*edge) : std::nullopt;
        if (!line) {
            statusBar()->showMessage(tr("Click a straight edge"), 4000);
            return;
        }
        p.axisOrigin = line->origin;
        p.axisDirection = line->direction;
        p.baseName = "Edge";
        break;
    }
    case Kind::ThreePoints: {
        if (pick.layer != "body" || !pick.point) {
            return;
        }
        const auto vertex = kernel::findVertex(m_document.body(), *pick.point, std::max(reach * 2.0, 0.5));
        if (!vertex) {
            statusBar()->showMessage(tr("Click near a corner"), 4000);
            return;
        }
        if (p.points.size() >= 3) {
            p.points.clear();
        }
        p.points.push_back(*vertex);
        break;
    }
    case Kind::Tangent: {
        if (pick.layer != "body" || pick.face.isNull() || !pick.point) {
            return;
        }
        const auto cylinder = kernel::cylinderOf(pick.face);
        if (!cylinder) {
            statusBar()->showMessage(tr("Click a cylindrical face"), 4000);
            return;
        }
        p.axisOrigin = cylinder->base;
        p.axisDirection = cylinder->axis;
        p.radius = cylinder->radius;
        p.points = {*pick.point};
        p.baseName = "Face";
        break;
    }
    }
    updateCommandPreview();
}

QString MainWindow::planeSelectionText() const {
    using Kind = ConstructionPlaneFeature::Kind;
    const auto& p = m_planeParams;
    switch (p.kind) {
    case Kind::Offset:
    case Kind::Angle:
    case Kind::Tangent:
        return p.baseName.empty() ? tr("Select") : QString::fromStdString(p.baseName);
    case Kind::Midplane:
        if (p.baseName.empty()) {
            return tr("Select two");
        }
        return p.base2 ? tr("%1, %2").arg(QString::fromStdString(p.baseName), QString::fromStdString(p.base2Name))
                       : tr("%1, select another").arg(QString::fromStdString(p.baseName));
    case Kind::ThreePoints:
        return tr("%1 of 3").arg(p.points.size());
    }
    return {};
}

void MainWindow::startAxis(ConstructionAxisFeature::Kind kind, const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    using Kind = ConstructionAxisFeature::Kind;
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<ConstructionAxisFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_axisParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_axisParams = {};
        m_axisParams.kind = kind;
    }
    kind = m_axisParams.kind;
    m_command = Command::Axis;
    m_panel = new FeaturePanel(this, tr(ConstructionAxisFeature::kindName(kind)));
    QString hint;
    switch (kind) {
    case Kind::Cylinder:
        m_panelSelection = m_panel->addSelection(tr("Face"));
        hint = tr("Axis Through Cylinder: click a cylindrical or conical face");
        break;
    case Kind::TwoPoints:
        m_panelSelection = m_panel->addSelection(tr("Points"));
        hint = tr("Axis Through Two Points: click two corners of the body");
        break;
    case Kind::Edge:
        m_panelSelection = m_panel->addSelection(tr("Edge"));
        hint = tr("Axis Through Edge: click a straight edge");
        break;
    }
    showPlaneChoices(false); // the body's faces become pickable
    openCommandPanel();
    statusBar()->showMessage(hint);
}

void MainWindow::axisClicked(const viewer::Pick& pick) {
    using Kind = ConstructionAxisFeature::Kind;
    if (pick.layer != "body" || !pick.point) {
        return;
    }
    auto& p = m_axisParams;
    const kernel::Shape& body = m_document.body();
    const double reach = std::max(10.0 * m_viewport->pixelSize(), 1e-3);
    switch (p.kind) {
    case Kind::Cylinder: {
        if (pick.face.isNull() || !kernel::axisOfFace(pick.face)) {
            statusBar()->showMessage(tr("Click a cylindrical or conical face"), 4000);
            return;
        }
        p.points = {kernel::pointOnFace(pick.face, *pick.point)};
        break;
    }
    case Kind::Edge: {
        const auto edge = kernel::findEdge(body, *pick.point, reach);
        if (!edge || !kernel::lineOfEdge(*edge)) {
            statusBar()->showMessage(tr("Click a straight edge"), 4000);
            return;
        }
        p.points = {kernel::edgeMidpoint(*edge)};
        break;
    }
    case Kind::TwoPoints: {
        const auto vertex = kernel::findVertex(body, *pick.point, std::max(reach * 2.0, 0.5));
        if (!vertex) {
            statusBar()->showMessage(tr("Click near a corner"), 4000);
            return;
        }
        if (p.points.size() >= 2) {
            p.points.clear();
        }
        p.points.push_back(*vertex);
        break;
    }
    }
    updateCommandPreview();
}

std::vector<const ConstructionAxisFeature*> MainWindow::availableAxes() const {
    std::vector<const ConstructionAxisFeature*> out;
    const auto& timeline = m_document.timeline();
    for (std::size_t i = 0; i < timeline.marker() && i < timeline.size(); ++i) {
        const auto* a = dynamic_cast<const ConstructionAxisFeature*>(&timeline.at(i));
        if (a != nullptr && !a->isSuppressed() && a->axis()) {
            out.push_back(a);
        }
    }
    return out;
}

void MainWindow::showOriginAxes(bool shown) {
    if (!shown) {
        m_viewport->clearLayer("axes");
        return;
    }
    const double size = std::max(30.0, kernel::boundingSize(m_document.body()) * 0.6);
    const QColor colors[] = {QColor(220, 60, 60), QColor(60, 170, 60), QColor(60, 110, 230)};
    std::vector<viewer::DisplayItem> axes;
    for (int i = 0; i < 3; ++i) {
        kernel::Point3 a{};
        kernel::Point3 b{};
        (i == 0 ? a.x : i == 1 ? a.y : a.z) = -size;
        (i == 0 ? b.x : i == 1 ? b.y : b.z) = size;
        viewer::DisplayItem item;
        item.shape = kernel::makeSegment(a, b);
        item.style.color = colors[i];
        item.style.lineWidth = 3.0;
        item.style.pickable = true;
        item.style.tag = i;
        axes.push_back(item);
    }
    m_viewport->setLayer("axes", axes);
}

void MainWindow::startHole(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<HoleFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_holeParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_holeParams = {};
    }
    // Sketches that have points to drill at, latest first.
    m_choiceIds.clear();
    QStringList names;
    for (std::size_t i = timeline.marker(); i-- > 0;) {
        const auto* sketch = dynamic_cast<const SketchFeature*>(&timeline.at(i));
        if (sketch != nullptr && !sketch->isSuppressed() && HoleFeature::pointCount(*sketch) > 0) {
            m_choiceIds.push_back(sketch->id());
            names << tr("%1 (%n point(s))", nullptr, HoleFeature::pointCount(*sketch))
                         .arg(QString::fromStdString(sketch->name()));
        }
    }
    if (m_choiceIds.empty()) {
        if (!m_commandFeatureId.empty()) {
            timeline.setMarker(m_markerBeforeEdit);
            recompute();
        }
        m_commandFeatureId.clear();
        statusBar()->showMessage(tr("Hole: first sketch points where the holes go (Point tool), then Finish Sketch"), 8000);
        return;
    }
    int current = 0;
    for (std::size_t i = 0; i < m_choiceIds.size(); ++i) {
        if (m_choiceIds[i] == m_holeParams.sketchId) {
            current = static_cast<int>(i);
        }
    }
    m_command = Command::Hole;
    m_panel = new FeaturePanel(this, tr("Hole"));
    const HoleFeature::Params& p = m_holeParams;
    m_panelChoices = {
        m_panel->addChoice(tr("Positions"), names, current),
        m_panel->addChoice(tr("Hole type"), {tr("Simple"), tr("Counterbore"), tr("Countersink")}, static_cast<int>(p.kind)),
        m_panel->addChoice(tr("Extent"), {tr("Distance"), tr("All")}, p.throughAll ? 1 : 0),
    };
    m_panelLengths = {
        m_panel->addLength(tr("Diameter"), p.diameter, 0.01),
        m_panel->addLength(tr("Depth"), p.depth, 0.01),
        m_panel->addAngle(tr("Drill point"), p.tipAngle),
        m_panel->addLength(tr("Counterbore diameter"), p.boreDiameter, 0.01),
        m_panel->addLength(tr("Counterbore depth"), p.boreDepth, 0.01),
        m_panel->addLength(tr("Countersink diameter"), p.sinkDiameter, 0.01),
        m_panel->addAngle(tr("Countersink angle"), p.sinkAngle),
    };
    m_panelLabels = {m_panel->addSelection(tr("Points"))};
    openCommandPanel();
    statusBar()->showMessage(tr("Hole: one hole at every point of the chosen sketch"));
}

namespace {

// A point on a solid, to refer to it by.
kernel::Point3 bodyRef(const kernel::Shape& solid) {
    const auto edges = kernel::edgesOf(solid);
    return edges.empty() ? kernel::boxCentre(solid) : kernel::edgeMidpoint(edges.front());
}

bool noBody(const kernel::Shape& body) { return body.isNull() || kernel::solidCount(body) == 0; }

} // namespace

void MainWindow::startPattern(PatternFeature::Kind kind, const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<PatternFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_patternParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_patternParams = {};
        m_patternParams.kind = kind;
    }
    // Features that make a tool (Extrude, Revolve, Hole), latest first.
    m_choiceIds.clear();
    QStringList names;
    for (std::size_t i = timeline.marker(); i-- > 0;) {
        const core::Feature& f = timeline.at(i);
        if (dynamic_cast<const features::ToolFeature*>(&f) != nullptr && !f.isSuppressed() &&
            f.state() == core::FeatureState::Ok) {
            m_choiceIds.push_back(f.id());
            names << QString::fromStdString(f.name());
        }
    }
    if (noBody(m_document.body())) {
        if (!m_commandFeatureId.empty()) {
            timeline.setMarker(m_markerBeforeEdit);
            recompute();
        }
        m_commandFeatureId.clear();
        statusBar()->showMessage(tr("Pattern: there is no body or feature to repeat yet"), 6000);
        return;
    }
    if (m_choiceIds.empty()) {
        m_patternParams.objects = PatternFeature::Objects::Bodies; // nothing else to repeat
    }
    if (m_patternParams.objects == PatternFeature::Objects::Bodies && m_patternParams.bodies.empty()) {
        const auto solids = kernel::solidsOf(m_document.body());
        if (solids.size() == 1) {
            m_patternParams.bodies = {bodyRef(solids.front())};
        }
    }
    int current = 0;
    for (std::size_t i = 0; i < m_choiceIds.size(); ++i) {
        if (!m_patternParams.features.empty() && m_choiceIds[i] == m_patternParams.features.front()) {
            current = static_cast<int>(i);
        }
    }
    m_commandInput = m_document.body();
    m_command = Command::Pattern;
    const PatternFeature::Params& p = m_patternParams;
    const bool circular = p.kind == PatternFeature::Kind::Circular;
    m_panel = new FeaturePanel(this, circular ? tr("Circular Pattern") : tr("Rectangular Pattern"));
    const QStringList axes{tr(kAxisNames[0]), tr(kAxisNames[1]), tr(kAxisNames[2])};
    m_panelObjects = m_panel->addChoice(tr("Object Type"), {tr("Features"), tr("Bodies")},
                                        p.objects == PatternFeature::Objects::Bodies ? 1 : 0);
    m_panelSelection = m_panel->addSelection(tr("Bodies"));
    m_panelChoices.push_back(m_panel->addChoice(tr("Feature"), names, current));
    if (m_choiceIds.empty()) {
        m_panelObjects->setEnabled(false);
    }
    // The origin axes, then any construction axes.
    QStringList axisNames = axes;
    m_axisChoiceIds = {{}, {}, {}};
    for (const ConstructionAxisFeature* a : availableAxes()) {
        axisNames << QString::fromStdString(a->name());
        m_axisChoiceIds.push_back(a->id());
    }
    auto indexOf = [this](PatternFeature::Axis axis, const std::string& featureId) {
        const auto it = featureId.empty() ? m_axisChoiceIds.end()
                                          : std::find(m_axisChoiceIds.begin(), m_axisChoiceIds.end(), featureId);
        return it != m_axisChoiceIds.end() ? static_cast<int>(it - m_axisChoiceIds.begin()) : static_cast<int>(axis);
    };
    if (circular) {
        m_panelChoices.push_back(m_panel->addChoice(tr("Axis"), axisNames, indexOf(p.axis, p.axisFeatureId)));
        m_panelCounts.push_back(m_panel->addCount(tr("Quantity"), p.count, 1));
        m_panelLengths.push_back(m_panel->addAngle(tr("Angle"), p.angle));
    } else {
        m_panelChoices.push_back(
            m_panel->addChoice(tr("Direction 1"), axisNames, indexOf(p.direction1, p.direction1FeatureId)));
        m_panelCounts.push_back(m_panel->addCount(tr("Quantity"), p.count1, 1));
        m_panelLengths.push_back(m_panel->addLength(tr("Spacing"), p.spacing1));
        m_panelChoices.push_back(
            m_panel->addChoice(tr("Direction 2"), axisNames, indexOf(p.direction2, p.direction2FeatureId)));
        m_panelCounts.push_back(m_panel->addCount(tr("Quantity 2"), p.count2, 1));
        m_panelLengths.push_back(m_panel->addLength(tr("Spacing 2"), p.spacing2));
    }
    openCommandPanel();
    statusBar()->showMessage(circular ? tr("Circular Pattern: copies of a feature or bodies around an axis")
                                      : tr("Rectangular Pattern: copies of a feature or bodies along one or two directions"));
}

bool MainWindow::pickingBody() const {
    return m_command == Command::DressUp || m_command == Command::Move || m_command == Command::Mirror ||
           m_command == Command::PressPull || m_command == Command::Combine || m_command == Command::Split ||
           m_command == Command::Scale || m_command == Command::Measure || m_command == Command::Properties ||
           m_command == Command::Draft || m_command == Command::Thicken ||
           m_command == Command::Appearance || m_command == Command::Thread ||
           (m_command == Command::Pattern && m_patternParams.objects == PatternFeature::Objects::Bodies);
}

std::vector<kernel::Point3>* MainWindow::pickedBodies() {
    switch (m_command) {
    case Command::Move:
        return &m_moveParams.bodies;
    case Command::Mirror:
        return &m_mirrorParams.bodies;
    case Command::Split:
        return &m_splitParams.bodies;
    case Command::Scale:
        return &m_scaleParams.bodies;
    case Command::Combine:
        return &m_combineParams.tools;
    case Command::Pattern:
        return &m_patternParams.bodies;
    default:
        return &m_moveParams.bodies;
    }
}

void MainWindow::startMove(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<MoveFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_moveParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_moveParams = {};
    }
    if (noBody(m_document.body())) {
        if (!m_commandFeatureId.empty()) {
            timeline.setMarker(m_markerBeforeEdit);
            recompute();
        }
        m_commandFeatureId.clear();
        statusBar()->showMessage(tr("There is no body to move yet"), 6000);
        return;
    }
    m_commandInput = m_document.body();
    const auto solids = kernel::solidsOf(m_commandInput);
    if (m_moveParams.bodies.empty() && solids.size() == 1) {
        m_moveParams.bodies = {bodyRef(solids.front())};
    }
    m_command = Command::Move;
    m_extrudeParams = {};
    const MoveFeature::Params& p = m_moveParams;
    m_panel = new FeaturePanel(this, tr("Move/Copy"));
    m_panelSelection = m_panel->addSelection(tr("Bodies"));
    m_panelChoices = {m_panel->addChoice(tr("Result"), {tr("Move"), tr("Copy")}, p.copy ? 1 : 0)};
    m_panelLengths = {
        m_panel->addLength(tr("X distance"), p.dx),
        m_panel->addLength(tr("Y distance"), p.dy),
        m_panel->addLength(tr("Z distance"), p.dz),
    };
    m_panelChoices.push_back(m_panel->addChoice(tr("Rotate about"), {tr(kAxisNames[0]), tr(kAxisNames[1]), tr(kAxisNames[2])},
                                                static_cast<int>(p.axis)));
    m_panelLengths.push_back(m_panel->addAngle(tr("Angle"), p.angle));
    m_panelLengths[3]->setMinimum(-360.0);
    openCommandPanel();
    statusBar()->showMessage(tr("Move/Copy: click bodies, then type the distances and angle"));
}

void MainWindow::startMirror(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<MirrorFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_mirrorParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_mirrorParams = {};
    }
    if (noBody(m_document.body())) {
        if (!m_commandFeatureId.empty()) {
            timeline.setMarker(m_markerBeforeEdit);
            recompute();
        }
        m_commandFeatureId.clear();
        statusBar()->showMessage(tr("There is no body to mirror yet"), 6000);
        return;
    }
    m_commandInput = m_document.body();
    const auto solids = kernel::solidsOf(m_commandInput);
    if (m_mirrorParams.bodies.empty() && solids.size() == 1) {
        m_mirrorParams.bodies = {bodyRef(solids.front())};
    }
    m_command = Command::Mirror;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Mirror"));
    m_panelSelection = m_panel->addSelection(tr("Bodies"));
    m_panelLabels = {m_panel->addSelection(tr("Mirror plane"))};
    m_panelLabels[0]->setText(QString::fromStdString(m_mirrorParams.planeName));
    // With one body already picked, clicks on faces choose the plane.
    m_panelChoices = {
        m_panel->addChoice(tr("Clicking a face picks"), {tr("Bodies"), tr("Mirror plane")},
                           m_mirrorParams.bodies.empty() ? 0 : 1),
        m_panel->addChoice(tr("Operation"), {tr("Join"), tr("New body")}, m_mirrorParams.join ? 0 : 1),
    };
    showPlaneChoices(!m_mirrorParams.bodies.empty());
    openCommandPanel();
    statusBar()->showMessage(tr("Mirror: click bodies, then an origin plane, construction plane or flat face"));
}

void MainWindow::startPressPull(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<PressPullFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_pressParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_pressParams = {};
    }
    if (noBody(m_document.body())) {
        if (!m_commandFeatureId.empty()) {
            timeline.setMarker(m_markerBeforeEdit);
            recompute();
        }
        m_commandFeatureId.clear();
        statusBar()->showMessage(tr("There is no body to press or pull yet"), 6000);
        return;
    }
    m_commandInput = m_document.body();
    m_command = Command::PressPull;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Press Pull"));
    m_panelSelection = m_panel->addSelection(tr("Faces"));
    m_panelSize = m_panel->addLength(tr("Distance"), m_pressParams.distance);
    m_panelSize->setSingleStep(0.5);
    openCommandPanel();
    statusBar()->showMessage(tr("Press Pull: click faces, then type how far to move them (negative pushes in)"));
}

void MainWindow::startThicken(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<ThickenFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_thickenParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_thickenParams = {};
    }
    if (noBody(m_document.body())) {
        if (!m_commandFeatureId.empty()) {
            timeline.setMarker(m_markerBeforeEdit);
            recompute();
        }
        m_commandFeatureId.clear();
        statusBar()->showMessage(tr("There is no body with faces to thicken yet"), 6000);
        return;
    }
    m_commandInput = m_document.body();
    m_command = Command::Thicken;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Thicken"));
    m_panelSelection = m_panel->addSelection(tr("Faces"));
    m_panelSize = m_panel->addLength(tr("Thickness"), m_thickenParams.thickness);
    m_panelSize->setSingleStep(0.5);
    m_panelChoices = {m_panel->addChoice(tr("Direction"), {tr("One side"), tr("Symmetric")},
                                         m_thickenParams.symmetric ? 1 : 0)};
    m_panelOperation = m_panel->addChoice(tr("Operation"), {tr("Join"), tr("Cut"), tr("Intersect"), tr("New body")},
                                          static_cast<int>(m_thickenParams.operation));
    openCommandPanel();
    statusBar()->showMessage(tr("Thicken: click faces, then type the thickness (negative goes into the body)"));
}

void MainWindow::startThread(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<ThreadFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_threadParams = f->params();
        m_threadHasFace = true;
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_threadParams = {};
        m_threadHasFace = false;
    }
    if (noBody(m_document.body())) {
        if (!m_commandFeatureId.empty()) {
            timeline.setMarker(m_markerBeforeEdit);
            recompute();
        }
        m_commandFeatureId.clear();
        statusBar()->showMessage(tr("There is no body to thread yet"), 6000);
        return;
    }
    m_commandInput = m_document.body();
    m_command = Command::Thread;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Thread"));
    m_panelSelection = m_panel->addSelection(tr("Face"));
    m_panelLabels = {m_panel->addSelection(tr("Size"))};
    m_panelSize = m_panel->addLength(tr("Pitch"), m_threadParams.pitch, 0.05);
    m_panelSize->setSingleStep(0.05);
    const bool full = m_threadParams.length <= 0.0;
    m_panelChoices = {m_panel->addChoice(tr("Full Length"), {tr("Yes"), tr("No")}, full ? 0 : 1)};
    m_panelLengths = {m_panel->addLength(tr("Length"), full ? 10.0 : m_threadParams.length, 0.1)};
    m_panelLengths[0]->setEnabled(!full);
    updateThreadSize();
    openCommandPanel();
    statusBar()->showMessage(tr("Thread: click a cylindrical face (a shaft or a hole)"));
}

void MainWindow::updateThreadSize() {
    QString size;
    if (m_threadHasFace) {
        try {
            PressPullFeature::Params faces;
            faces.faces = {m_threadParams.face};
            const auto picked = PressPullFeature::resolve(m_commandInput, faces);
            if (const auto c = kernel::cylinderOf(picked.front())) {
                size = QString("M%1 x %2 (%3)")
                           .arg(QString::number(2.0 * c->radius, 'g', 4), QString::number(m_threadParams.pitch, 'g', 4),
                                c->external ? tr("external") : tr("internal"));
            }
        } catch (const std::exception&) {
        }
    }
    m_panelLabels[0]->setText(size);
}

void MainWindow::startDraft(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<DraftFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_draftParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_draftParams = {};
    }
    if (noBody(m_document.body())) {
        if (!m_commandFeatureId.empty()) {
            timeline.setMarker(m_markerBeforeEdit);
            recompute();
        }
        m_commandFeatureId.clear();
        statusBar()->showMessage(tr("There is no body to draft yet"), 6000);
        return;
    }
    m_commandInput = m_document.body();
    m_command = Command::Draft;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Draft"));
    m_panelLabels = {m_panel->addSelection(tr("Pull plane"))};
    m_panelLabels[0]->setText(QString::fromStdString(m_draftParams.planeName));
    m_panelSelection = m_panel->addSelection(tr("Faces"));
    // As in Fusion: the plane first (when new), then the faces.
    m_panelChoices = {m_panel->addChoice(tr("Clicking a face picks"), {tr("Faces"), tr("Pull plane")},
                                         m_commandFeatureId.empty() ? 1 : 0)};
    m_panelSize = m_panel->addAngle(tr("Angle"), m_draftParams.angle);
    m_panelSize->setRange(-89.0, 89.0);
    showPlaneChoices(m_commandFeatureId.empty());
    openCommandPanel();
    statusBar()->showMessage(tr("Draft: click the pull plane (a flat face or origin plane), then the faces to tilt"));
}

void MainWindow::startSection() {
    if (busy()) {
        return;
    }
    m_commandFeatureId.clear();
    m_markerBeforeEdit = m_document.timeline().marker();
    m_sectionParams = {};
    m_sectionParams.offset = 0.0;
    m_command = Command::Section;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Section Analysis"));
    m_panelSelection = m_panel->addSelection(tr("Plane"));
    m_panelSize = m_panel->addLength(tr("Offset"), m_sectionParams.offset);
    showPlaneChoices();
    openCommandPanel();
    statusBar()->showMessage(tr("Section Analysis: click an origin plane, construction plane or flat face; set the offset"));
}

void MainWindow::startMeasure() {
    if (busy()) {
        return;
    }
    if (noBody(m_document.body())) {
        statusBar()->showMessage(tr("There is nothing to measure yet"), 6000);
        return;
    }
    m_commandFeatureId.clear();
    m_markerBeforeEdit = m_document.timeline().marker();
    m_commandInput = m_document.body();
    m_measurePicks.clear();
    m_command = Command::Measure;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Measure"));
    m_panelLabels = {
        m_panel->addSelection(tr("Selection 1")), m_panel->addSelection(tr("Selection 2")),
        m_panel->addSelection(tr("Size")),        m_panel->addSelection(tr("Distance")),
        m_panel->addSelection(tr("Angle")),
    };
    openCommandPanel();
    m_viewport->setBody(m_commandInput, true);
    statusBar()->showMessage(tr("Measure: click an edge or face, and a second one to measure between them"));
}

void MainWindow::startProperties() {
    if (busy()) {
        return;
    }
    if (noBody(m_document.body())) {
        statusBar()->showMessage(tr("There is no body yet"), 6000);
        return;
    }
    m_commandFeatureId.clear();
    m_markerBeforeEdit = m_document.timeline().marker();
    m_commandInput = m_document.body();
    m_propertiesBody = kernel::solidsOf(m_commandInput).size() == 1 ? 0 : -1;
    m_command = Command::Properties;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Properties"));
    m_panelLabels = {
        m_panel->addSelection(tr("Body")),    m_panel->addSelection(tr("Material")),
        m_panel->addSelection(tr("Mass")),    m_panel->addSelection(tr("Volume")),
        m_panel->addSelection(tr("Area")),    m_panel->addSelection(tr("Density")),
        m_panel->addSelection(tr("Center of mass")), m_panel->addSelection(tr("Bounding box")),
    };
    // Wide enough for coordinates from the start: a shown panel may not be let grow.
    const QFontMetrics metrics = m_panel->fontMetrics();
    m_panel->setMinimumWidth(metrics.horizontalAdvance(tr("Center of mass")) +
                             metrics.horizontalAdvance(QStringLiteral("-0000.000, -0000.000, -0000.000 mm")) + 90);
    openCommandPanel();
    m_viewport->setBody(m_commandInput, true);
    statusBar()->showMessage(tr("Properties: click a body"));
}

void MainWindow::startCombine(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<CombineFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_combineParams = f->params();
        m_combineHasTarget = true;
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_combineParams = {};
        m_combineHasTarget = false;
    }
    if (kernel::solidCount(m_document.body()) < 2 && m_commandFeatureId.empty()) {
        statusBar()->showMessage(tr("Combine needs two or more bodies"), 6000);
        return;
    }
    m_commandInput = m_document.body();
    m_command = Command::Combine;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Combine"));
    m_panelLabels = {m_panel->addSelection(tr("Target body"))};
    m_panelSelection = m_panel->addSelection(tr("Tool bodies"));
    m_panelChoices = {
        m_panel->addChoice(tr("Clicking picks"), {tr("Target"), tr("Tools")}, m_combineHasTarget ? 1 : 0),
        m_panel->addChoice(tr("Operation"), {tr("Join"), tr("Cut"), tr("Intersect")},
                           static_cast<int>(m_combineParams.operation)),
        m_panel->addChoice(tr("Keep tools"), {tr("No"), tr("Yes")}, m_combineParams.keepTools ? 1 : 0),
    };
    openCommandPanel();
    statusBar()->showMessage(tr("Combine: click the target body, then the tool bodies"));
}

void MainWindow::startSplit(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<SplitBodyFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_splitParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_splitParams = {};
    }
    if (noBody(m_document.body())) {
        if (!m_commandFeatureId.empty()) {
            timeline.setMarker(m_markerBeforeEdit);
            recompute();
        }
        m_commandFeatureId.clear();
        statusBar()->showMessage(tr("There is no body to split yet"), 6000);
        return;
    }
    m_commandInput = m_document.body();
    const auto solids = kernel::solidsOf(m_commandInput);
    if (m_splitParams.bodies.empty() && solids.size() == 1) {
        m_splitParams.bodies = {bodyRef(solids.front())};
    }
    m_command = Command::Split;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Split Body"));
    m_panelSelection = m_panel->addSelection(tr("Bodies"));
    m_panelLabels = {m_panel->addSelection(tr("Splitting plane"))};
    m_panelLabels[0]->setText(QString::fromStdString(m_splitParams.planeName));
    m_panelChoices = {m_panel->addChoice(tr("Clicking a face picks"), {tr("Bodies"), tr("Splitting plane")},
                                         m_splitParams.bodies.empty() ? 0 : 1)};
    showPlaneChoices(!m_splitParams.bodies.empty());
    openCommandPanel();
    statusBar()->showMessage(tr("Split Body: click bodies, then an origin plane, construction plane or flat face"));
}

void MainWindow::startScale(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<ScaleFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_scaleParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_scaleParams = {};
    }
    if (noBody(m_document.body())) {
        if (!m_commandFeatureId.empty()) {
            timeline.setMarker(m_markerBeforeEdit);
            recompute();
        }
        m_commandFeatureId.clear();
        statusBar()->showMessage(tr("There is no body to scale yet"), 6000);
        return;
    }
    m_commandInput = m_document.body();
    const auto solids = kernel::solidsOf(m_commandInput);
    if (m_scaleParams.bodies.empty() && solids.size() == 1) {
        m_scaleParams.bodies = {bodyRef(solids.front())};
    }
    m_command = Command::Scale;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Scale"));
    m_panelSelection = m_panel->addSelection(tr("Bodies"));
    m_panelSize = m_panel->addNumber(tr("Scale factor"), m_scaleParams.factor, 0.001);
    m_panelSize->setSingleStep(0.1);
    m_panelChoices = {m_panel->addChoice(tr("About"), {tr("The bodies' middle"), tr("The origin")},
                                         m_scaleParams.aboutOrigin ? 1 : 0)};
    openCommandPanel();
    statusBar()->showMessage(tr("Scale: click bodies and set the factor"));
}

void MainWindow::startRib(RibFeature::Kind kind, const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<RibFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_ribParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_ribParams = {};
        m_ribParams.kind = kind;
    }
    const bool web = m_ribParams.kind == RibFeature::Kind::Web;
    if (noBody(m_document.body())) {
        if (!m_commandFeatureId.empty()) {
            timeline.setMarker(m_markerBeforeEdit);
            recompute();
        }
        m_commandFeatureId.clear();
        statusBar()->showMessage(web ? tr("A web needs a body to meet") : tr("A rib needs a body to meet"), 6000);
        return;
    }
    m_commandInput = m_document.body();
    m_command = Command::Rib;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, web ? tr("Web") : tr("Rib"));
    m_panelSelection = m_panel->addSelection(tr("Curves"));
    m_panelLengths = {m_panel->addLength(tr("Thickness"), m_ribParams.thickness, 0.01)};
    m_panelChoices.clear();
    if (web) {
        m_panelLengths.push_back(m_panel->addLength(tr("Depth"), m_ribParams.depth));
    } else {
        m_panelChoices = {m_panel->addChoice(tr("Thickness Options"), {tr("Symmetric"), tr("One side")},
                                             m_ribParams.symmetric ? 0 : 1)};
    }
    m_panelOperation = m_panel->addChoice(tr("Operation"), {tr("Join"), tr("Cut"), tr("Intersect"), tr("New body")},
                                          static_cast<int>(m_ribParams.operation));
    openCommandPanel();
    statusBar()->showMessage(web ? tr("Web: click open sketch curves; free line ends stretch to meet the body")
                                 : tr("Rib: click an open sketch curve drawn across the gap to fill"));
}

void MainWindow::startPipe(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<PipeFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_pipeParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_pipeParams = {};
    }
    m_command = Command::Pipe;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Pipe"));
    m_panelSelection = m_panel->addSelection(tr("Path"));
    m_panelLengths = {m_panel->addLength(tr("Section size"), m_pipeParams.diameter, 0.01)};
    m_panelChoices = {m_panel->addChoice(tr("Hollow"), {tr("No"), tr("Yes")}, m_pipeParams.wall > 0.0 ? 1 : 0)};
    m_panelLengths.push_back(
        m_panel->addLength(tr("Section thickness"), m_pipeParams.wall > 0.0 ? m_pipeParams.wall : 0.5, 0.01));
    m_panelOperation = m_panel->addChoice(tr("Operation"), {tr("Join"), tr("Cut"), tr("Intersect"), tr("New body")},
                                          static_cast<int>(m_pipeParams.operation));
    openCommandPanel();
    statusBar()->showMessage(tr("Pipe: click a curve of the path (its connected chain is used)"));
}

void MainWindow::startCoil(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<CoilFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_coilParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_coilParams = {};
    }
    m_command = Command::Coil;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Coil"));
    m_panelSelection = m_panel->addSelection(tr("Circle"));
    m_panelLengths = {
        m_panel->addNumber(tr("Revolutions"), m_coilParams.turns, 0.1),
        m_panel->addLength(tr("Height"), m_coilParams.height),
        m_panel->addLength(tr("Section size"), m_coilParams.section, 0.01),
    };
    m_panelOperation = m_panel->addChoice(tr("Operation"), {tr("Join"), tr("Cut"), tr("Intersect"), tr("New body")},
                                          static_cast<int>(m_coilParams.operation));
    openCommandPanel();
    statusBar()->showMessage(tr("Coil: click a sketch circle to wind around"));
}

namespace {

// The name of the plane a primitive stands on, from its normal.
QString primitivePlaneName(const kernel::Vec3& up) {
    auto along = [&](const kernel::Vec3& n) {
        return std::abs(up.x - n.x) < 1e-9 && std::abs(up.y - n.y) < 1e-9 && std::abs(up.z - n.z) < 1e-9;
    };
    if (along(kernel::Plane::xy().normal)) {
        return QStringLiteral("XY");
    }
    if (along(kernel::Plane::xz().normal)) {
        return QStringLiteral("XZ");
    }
    if (along(kernel::Plane::yz().normal)) {
        return QStringLiteral("YZ");
    }
    return QObject::tr("Face");
}

} // namespace

void MainWindow::startPrimitive(PrimitiveFeature::Kind kind, const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    using Kind = PrimitiveFeature::Kind;
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<PrimitiveFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_primitiveParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_primitiveParams = {};
        m_primitiveParams.kind = kind;
        // On an empty design the first primitive is the body; after that, a new body.
        if (!m_document.body().isNull()) {
            m_primitiveParams.operation = features::BodyOperation::NewBody;
        }
    }
    PrimitiveFeature::Params& p = m_primitiveParams;
    kind = p.kind;
    m_command = Command::Primitive;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr(PrimitiveFeature::kindName(kind)));
    m_panelSelection = m_panel->addSelection(tr("Plane"));
    m_panelSelection->setText(primitivePlaneName(p.up));
    m_panelLengths.clear();
    switch (kind) {
    case Kind::Box:
        m_panelLengths = {m_panel->addLength(tr("Length"), p.dx, 0.001), m_panel->addLength(tr("Width"), p.dy, 0.001),
                          m_panel->addLength(tr("Height"), p.dz, 0.001)};
        break;
    case Kind::Cylinder:
        m_panelLengths = {m_panel->addLength(tr("Diameter"), p.diameter, 0.001),
                          m_panel->addLength(tr("Height"), p.height, 0.001)};
        break;
    case Kind::Sphere:
        m_panelLengths = {m_panel->addLength(tr("Diameter"), p.diameter, 0.001)};
        break;
    case Kind::Torus:
        m_panelLengths = {m_panel->addLength(tr("Diameter"), p.diameter, 0.001),
                          m_panel->addLength(tr("Tube diameter"), p.tubeDiameter, 0.001)};
        break;
    }
    m_panelLengths.push_back(m_panel->addLength(tr("X"), p.origin.x));
    m_panelLengths.push_back(m_panel->addLength(tr("Y"), p.origin.y));
    m_panelLengths.push_back(m_panel->addLength(tr("Z"), p.origin.z));
    m_panelOperation = m_panel->addChoice(tr("Operation"), {tr("Join"), tr("Cut"), tr("Intersect"), tr("New body")},
                                          static_cast<int>(p.operation));
    showPlaneChoices(true);
    openCommandPanel();
    statusBar()->showMessage(kind == Kind::Box
                                 ? tr("Box: click an origin plane, construction plane or flat face for its corner")
                                 : tr("%1: click an origin plane, construction plane or flat face for its centre")
                                       .arg(tr(PrimitiveFeature::kindName(kind))));
}

// A click while placing a primitive: a plane or flat face it stands on, at the clicked point.
void MainWindow::primitiveClicked(const viewer::Pick& pick) {
    const auto picked = pickedPlane(pick);
    if (!picked) {
        return;
    }
    const kernel::Plane& plane = picked->first;
    m_primitiveParams.up = plane.normal;
    const kernel::Point3 at = pick.point.value_or(plane.origin);
    m_panelSelection->setText(QString::fromStdString(picked->second));
    const std::size_t first = m_panelLengths.size() - 3;
    const double xyz[] = {at.x, at.y, at.z};
    for (std::size_t i = 0; i < 3; ++i) {
        const QSignalBlocker block(m_panelLengths[first + i]);
        m_panelLengths[first + i]->setValue(xyz[i]);
    }
    updateCommandPreview();
}

void MainWindow::startLoft(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<LoftFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_loftParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_loftParams = {};
    }
    m_command = Command::Loft;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Loft"));
    m_panelSelection = m_panel->addSelection(tr("Profiles"));
    m_panelChoices = {m_panel->addChoice(tr("Sections"), {tr("Smooth"), tr("Ruled")}, m_loftParams.ruled ? 1 : 0)};
    m_panelOperation = m_panel->addChoice(tr("Operation"), {tr("Join"), tr("Cut"), tr("Intersect"), tr("New body")},
                                          static_cast<int>(m_loftParams.operation));
    openCommandPanel();
    statusBar()->showMessage(tr("Loft: click the profiles in order (sketch them on offset planes)"));
}

void MainWindow::startSweep(const std::string& editFeatureId) {
    if (busy()) {
        return;
    }
    auto& timeline = m_document.timeline();
    m_commandFeatureId = editFeatureId;
    if (auto* f = beginEdit<SweepFeature>(timeline, editFeatureId, m_markerBeforeEdit)) {
        m_sweepParams = f->params();
        recompute();
    } else {
        m_commandFeatureId.clear();
        m_sweepParams = {};
    }
    m_command = Command::Sweep;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Sweep"));
    m_panelSelection = m_panel->addSelection(tr("Profile"));
    m_panelLabels = {m_panel->addSelection(tr("Path"))};
    m_panelOperation = m_panel->addChoice(tr("Operation"), {tr("Join"), tr("Cut"), tr("Intersect"), tr("New body")},
                                          static_cast<int>(m_sweepParams.operation));
    openCommandPanel();
    statusBar()->showMessage(tr("Sweep: click a profile, then a curve of the path"));
}

void MainWindow::bodyCommandClick(const kernel::Point3& at) {
    const double reach = std::max(8.0 * m_viewport->pixelSize(), 1e-3);
    if (m_command == Command::Thread) {
        // One cylindrical face: a click picks it (or another one instead).
        const auto face = kernel::findFace(m_commandInput, at, reach);
        if (!face) {
            return;
        }
        const auto cylinder = kernel::cylinderOf(*face);
        if (!cylinder) {
            m_panel->setMessage(tr("Pick a cylindrical face: a shaft or a hole"));
            return;
        }
        const bool fresh = !m_threadHasFace;
        m_threadParams.face = kernel::pointOnFace(*face, at);
        m_threadHasFace = true;
        if (fresh || m_panelLabels[0]->text().isEmpty()) {
            // As Fusion does: the standard coarse pitch for the diameter.
            const QSignalBlocker block(m_panelSize);
            m_threadParams.pitch = kernel::isoCoarsePitch(2.0 * cylinder->radius);
            m_panelSize->setValue(m_threadParams.pitch);
        }
        updateThreadSize();
        updateCommandPreview();
        return;
    }
    if (m_command == Command::PressPull || m_command == Command::Draft || m_command == Command::Thicken) {
        auto& refs = m_command == Command::Draft     ? m_draftParams.faces
                     : m_command == Command::Thicken ? m_thickenParams.faces
                                                     : m_pressParams.faces;
        const auto face = kernel::findFace(m_commandInput, at, reach);
        if (!face) {
            return;
        }
        const auto before = refs.size();
        std::erase_if(refs, [&](const kernel::Point3& r) {
            const auto f = kernel::findFace(m_commandInput, r, 1e-4);
            return f && kernel::sameShape(*f, *face);
        });
        if (refs.size() == before) {
            refs.push_back(kernel::pointOnFace(*face, at));
        }
        updateCommandPreview();
        return;
    }
    const auto index = kernel::solidAt(m_commandInput, at, reach);
    if (!index) {
        return;
    }
    if (m_command == Command::Combine && m_panelChoices[0]->currentIndex() == 0) {
        // The target: one body; then clicks pick tools.
        m_combineParams.target = bodyRef(kernel::solidsOf(m_commandInput)[static_cast<std::size_t>(*index)]);
        m_combineHasTarget = true;
        std::erase_if(m_combineParams.tools,
                      [&](const kernel::Point3& r) { return kernel::solidAt(m_commandInput, r, 1e-4) == index; });
        m_panelChoices[0]->setCurrentIndex(1);
        updateCommandPreview();
        return;
    }
    if ((m_command == Command::Mirror || m_command == Command::Split) && m_panelChoices[0]->currentIndex() == 0) {
        // As Fusion moves on to the next input: the plane comes next.
        const QSignalBlocker block(m_panelChoices[0]);
        m_panelChoices[0]->setCurrentIndex(1);
    }
    auto& refs = *pickedBodies();
    const auto before = refs.size();
    std::erase_if(refs, [&](const kernel::Point3& r) { return kernel::solidAt(m_commandInput, r, 1e-4) == index; });
    if (refs.size() == before) {
        refs.push_back(bodyRef(kernel::solidsOf(m_commandInput)[static_cast<std::size_t>(*index)]));
    }
    updateCommandPreview();
}

// Highlights what the running Move, Mirror or Press Pull has picked.
void MainWindow::showBodySelection() {
    std::vector<viewer::DisplayItem> picked;
    int count = 0;
    if (m_command == Command::PressPull || m_command == Command::Draft || m_command == Command::Thread ||
        m_command == Command::Thicken) {
        try {
            PressPullFeature::Params faces = m_pressParams;
            if (m_command == Command::Draft) {
                faces.faces = m_draftParams.faces;
            } else if (m_command == Command::Thicken) {
                faces.faces = m_thickenParams.faces;
            } else if (m_command == Command::Thread) {
                faces.faces.clear();
                if (m_threadHasFace) {
                    faces.faces = {m_threadParams.face};
                }
            }
            for (const kernel::Shape& f : PressPullFeature::resolve(m_commandInput, faces)) {
                viewer::DisplayItem item;
                item.shape = f;
                item.style.color = kPickHighlight;
                item.style.shaded = true;
                item.style.transparency = 0.5;
                picked.push_back(item);
                ++count;
            }
        } catch (const std::exception&) {
        }
        m_panelSelection->setText(count == 0 ? tr("Click faces in the view") : tr("%n selected", nullptr, count));
    } else {
        const auto& refs = *pickedBodies();
        const auto solids = kernel::solidsOf(m_commandInput);
        if (m_command == Command::Combine && m_combineHasTarget) {
            if (const auto t = kernel::solidAt(m_commandInput, m_combineParams.target, 1e-4)) {
                viewer::DisplayItem item;
                item.shape = solids[static_cast<std::size_t>(*t)];
                item.style.color = QColor(6, 150, 215);
                item.style.lineWidth = 2.5;
                item.style.onTop = false;
                picked.push_back(item);
            }
            m_panelLabels[0]->setText(tr("1 selected"));
        } else if (m_command == Command::Combine) {
            m_panelLabels[0]->setText(tr("Click the body to keep"));
        }
        try {
            for (int i : features::resolveBodies(m_commandInput, refs)) {
                viewer::DisplayItem item;
                item.shape = solids[static_cast<std::size_t>(i)];
                item.style.color = kPickHighlight;
                item.style.lineWidth = 2.0;
                item.style.onTop = false;
                picked.push_back(item);
                ++count;
            }
        } catch (const std::exception&) {
        }
        m_panelSelection->setText(count == 0 ? tr("Click bodies in the view") : tr("%n selected", nullptr, count));
    }
    m_viewport->setLayer("picked", picked);
}

void MainWindow::editFeature(std::size_t index) {
    if (busy()) {
        return;
    }
    const core::Feature& feature = m_document.timeline().at(index);
    if (dynamic_cast<const SketchFeature*>(&feature) != nullptr) {
        editSketch(feature.id());
    } else if (dynamic_cast<const ExtrudeFeature*>(&feature) != nullptr) {
        startExtrude(feature.id());
    } else if (dynamic_cast<const RevolveFeature*>(&feature) != nullptr) {
        startRevolve(feature.id());
    } else if (const auto* d = dynamic_cast<const DressUpFeature*>(&feature)) {
        startDressUp(d->params().kind, feature.id());
    } else if (const auto* plane = dynamic_cast<const ConstructionPlaneFeature*>(&feature)) {
        startPlane(plane->params().kind, feature.id());
    } else if (const auto* axis = dynamic_cast<const ConstructionAxisFeature*>(&feature)) {
        startAxis(axis->params().kind, feature.id());
    } else if (dynamic_cast<const HoleFeature*>(&feature) != nullptr) {
        startHole(feature.id());
    } else if (const auto* pt = dynamic_cast<const PatternFeature*>(&feature)) {
        startPattern(pt->params().kind, feature.id());
    } else if (dynamic_cast<const MoveFeature*>(&feature) != nullptr) {
        startMove(feature.id());
    } else if (dynamic_cast<const MirrorFeature*>(&feature) != nullptr) {
        startMirror(feature.id());
    } else if (dynamic_cast<const PressPullFeature*>(&feature) != nullptr) {
        startPressPull(feature.id());
    } else if (dynamic_cast<const ThickenFeature*>(&feature) != nullptr) {
        startThicken(feature.id());
    } else if (dynamic_cast<const LoftFeature*>(&feature) != nullptr) {
        startLoft(feature.id());
    } else if (dynamic_cast<const DraftFeature*>(&feature) != nullptr) {
        startDraft(feature.id());
    } else if (dynamic_cast<const ThreadFeature*>(&feature) != nullptr) {
        startThread(feature.id());
    } else if (dynamic_cast<const CombineFeature*>(&feature) != nullptr) {
        startCombine(feature.id());
    } else if (dynamic_cast<const SplitBodyFeature*>(&feature) != nullptr) {
        startSplit(feature.id());
    } else if (dynamic_cast<const ScaleFeature*>(&feature) != nullptr) {
        startScale(feature.id());
    } else if (dynamic_cast<const SweepFeature*>(&feature) != nullptr) {
        startSweep(feature.id());
    } else if (const auto* rb = dynamic_cast<const RibFeature*>(&feature)) {
        startRib(rb->params().kind, feature.id());
    } else if (dynamic_cast<const PipeFeature*>(&feature) != nullptr) {
        startPipe(feature.id());
    } else if (dynamic_cast<const CoilFeature*>(&feature) != nullptr) {
        startCoil(feature.id());
    } else if (const auto* pr = dynamic_cast<const PrimitiveFeature*>(&feature)) {
        startPrimitive(pr->params().kind, feature.id());
    } else {
        statusBar()->showMessage(tr("%1 features cannot be edited yet").arg(QString::fromStdString(feature.typeName())),
                                 4000);
    }
}

void MainWindow::deleteFeature(std::size_t index) {
    if (busy()) {
        return;
    }
    m_document.timeline().remove(index);
    recompute();
    recordHistory();
}

// ---------------------------------------------------------------------------
// Panels and viewport events

void MainWindow::onTimelineActivated(QListWidgetItem* item) {
    const QVariant index = item->data(kTimelineIndexRole);
    if (index.isValid()) {
        editFeature(index.value<std::size_t>());
    }
}

void MainWindow::onTimelineMenu(const QPoint& pos) {
    QListWidgetItem* item = m_timeline->itemAt(pos);
    if (item == nullptr || !item->data(kTimelineIndexRole).isValid() || busy()) {
        return;
    }
    const auto index = item->data(kTimelineIndexRole).value<std::size_t>();
    auto& timeline = m_document.timeline();
    core::Feature& feature = timeline.at(index);

    QMenu menu(this);
    QAction* edit = menu.addAction(tr("Edit"));
    QAction* rollHere = menu.addAction(tr("Roll back to here"));
    QAction* rollEnd = menu.addAction(tr("Roll to end"));
    rollEnd->setEnabled(timeline.marker() < timeline.size());
    QAction* suppress = menu.addAction(feature.isSuppressed() ? tr("Unsuppress") : tr("Suppress"));
    menu.addSeparator();
    QAction* remove = menu.addAction(tr("Delete"));

    QAction* chosen = menu.exec(m_timeline->viewport()->mapToGlobal(pos));
    if (chosen == edit) {
        editFeature(index);
    } else if (chosen == rollHere) {
        timeline.setMarker(index + 1);
        recompute();
        recordHistory();
    } else if (chosen == rollEnd) {
        timeline.setMarker(timeline.size());
        recompute();
        recordHistory();
    } else if (chosen == suppress) {
        feature.setSuppressed(!feature.isSuppressed());
        recompute();
        recordHistory();
    } else if (chosen == remove) {
        deleteFeature(index);
    }
}

void MainWindow::onBrowserActivated(QTreeWidgetItem* item) {
    const QString id = item->data(0, kFeatureIdRole).toString();
    if (id.isEmpty()) {
        return;
    }
    const core::Feature* feature = m_document.timeline().find(id.toStdString());
    if (feature != nullptr) {
        editFeature(static_cast<std::size_t>(m_document.timeline().indexOf(*feature)));
    }
}

void MainWindow::onBrowserChanged(QTreeWidgetItem* item) {
    const QString id = item->data(0, kFeatureIdRole).toString();
    core::Feature* feature = m_document.timeline().find(id.toStdString());
    if (auto* sketch = dynamic_cast<SketchFeature*>(feature)) {
        sketch->setVisible(item->checkState(0) == Qt::Checked);
        refreshSketchDisplay();
    } else if (auto* plane = dynamic_cast<ConstructionPlaneFeature*>(feature)) {
        plane->setVisible(item->checkState(0) == Qt::Checked);
        refreshSketchDisplay();
    } else if (auto* axis = dynamic_cast<ConstructionAxisFeature*>(feature)) {
        axis->setVisible(item->checkState(0) == Qt::Checked);
        refreshSketchDisplay();
    }
}

void MainWindow::onViewportClicked(const QPoint& pos, Qt::KeyboardModifiers /*modifiers*/) {
    if (m_sketchEditor != nullptr) {
        return;
    }
    const auto pick = m_viewport->pickAt(pos);
    if (m_pickingPlane) {
        if (!pick) {
            return;
        }
        if (pick->layer == "planes") {
            const kernel::Plane planes[] = {kernel::Plane::xy(), kernel::Plane::xz(), kernel::Plane::yz()};
            const char* names[] = {"XY", "XZ", "YZ"};
            endPlanePick();
            createSketch(planes[pick->tag], names[pick->tag]);
        } else if (pick->layer == "construction" && pick->tag >= 0 &&
                   pick->tag < static_cast<int>(m_constructionIds.size())) {
            const std::string planeId = m_constructionIds[static_cast<std::size_t>(pick->tag)];
            const auto* feature = dynamic_cast<const ConstructionPlaneFeature*>(m_document.timeline().find(planeId));
            if (feature != nullptr) {
                endPlanePick();
                createSketch(feature->plane(), feature->name(), planeId);
            }
        } else if (pick->layer == "body" && !pick->face.isNull()) {
            if (const auto plane = kernel::planeOfFace(pick->face)) {
                endPlanePick();
                createSketch(*plane, "Face");
            } else {
                statusBar()->showMessage(tr("That face is not flat; pick a planar face or an origin plane"));
            }
        }
        return;
    }
    if (m_command == Command::DressUp) {
        if (pick && pick->layer == "body" && pick->point) {
            dressUpClick(*pick->point);
        }
        return;
    }
    if (m_command == Command::Primitive) {
        if (pick) {
            primitiveClicked(*pick);
        }
        return;
    }
    if ((m_command == Command::Mirror || m_command == Command::Split || m_command == Command::Draft) && pick) {
        // An origin or construction plane sets the mirror plane; so does a flat face while
        // the panel is set to pick the plane.
        const bool pickingPlane = m_panelChoices[0]->currentIndex() == 1;
        std::optional<kernel::Plane> plane;
        std::string name;
        if (pick->layer == "planes" && pick->tag >= 0 && pick->tag < 3) {
            const kernel::Plane planes[] = {kernel::Plane::xy(), kernel::Plane::xz(), kernel::Plane::yz()};
            const char* names[] = {"XY", "XZ", "YZ"};
            plane = planes[pick->tag];
            name = names[pick->tag];
        } else if (pick->layer == "construction" && pick->tag >= 0 &&
                   pick->tag < static_cast<int>(m_constructionIds.size())) {
            if (const auto* f = dynamic_cast<const ConstructionPlaneFeature*>(
                    m_document.timeline().find(m_constructionIds[static_cast<std::size_t>(pick->tag)]))) {
                plane = f->plane();
                name = f->name();
            }
        } else if (pickingPlane && pick->layer == "body" && !pick->face.isNull()) {
            plane = kernel::planeOfFace(pick->face);
            name = "Face";
            if (!plane) {
                statusBar()->showMessage(tr("That face is not flat"), 4000);
                return;
            }
        }
        if (plane && m_command == Command::Draft) {
            m_draftParams.plane = *plane;
            m_draftParams.planeName = name;
            m_panelLabels[0]->setText(QString::fromStdString(name));
            m_panelChoices[0]->setCurrentIndex(0); // faces next
            updateCommandPreview();
            return;
        }
        if (plane && m_command == Command::Split) {
            m_splitParams.plane = *plane;
            m_splitParams.planeName = name;
            m_panelLabels[0]->setText(QString::fromStdString(name));
            updateCommandPreview();
            return;
        }
        if (plane) {
            m_mirrorParams.plane = *plane;
            m_mirrorParams.planeName = name;
            m_panelLabels[0]->setText(QString::fromStdString(name));
            updateCommandPreview();
            return;
        }
    }
    if (m_command == Command::Appearance && pick && pick->layer == "body" && pick->point) {
        const double reach = std::max(8.0 * m_viewport->pixelSize(), 1e-3);
        const auto index = kernel::solidAt(m_commandInput, *pick->point, reach);
        if (!index) {
            return;
        }
        const auto solids = kernel::solidsOf(m_commandInput);
        const kernel::Shape& solid = solids[static_cast<std::size_t>(*index)];
        // One appearance per body: replace what it wore.
        std::erase_if(m_appearanceWork, [&](const core::Document::Appearance& a) {
            return kernel::solidAt(m_commandInput, a.at, 1e-4) == index;
        });
        const int choice = m_panelChoices[0]->currentIndex();
        if (choice > 0) {
            m_appearanceWork.push_back({bodyRef(solid), kMaterials[choice - 1].name});
        }
        updateCommandPreview();
        return;
    }
    if (m_command == Command::Properties && pick && pick->layer == "body" && pick->point) {
        const double reach = std::max(8.0 * m_viewport->pixelSize(), 1e-3);
        if (const auto index = kernel::solidAt(m_commandInput, *pick->point, reach)) {
            m_propertiesBody = *index;
            updateCommandPreview();
        }
        return;
    }
    if (m_command == Command::Measure && pick && pick->layer == "body" && pick->point) {
        // An edge near the click, else the face under it; a third pick starts again.
        const double reach = std::max(8.0 * m_viewport->pixelSize(), 1e-3);
        kernel::Shape hit;
        if (const auto edge = kernel::findEdge(m_commandInput, *pick->point, reach)) {
            hit = *edge;
        } else if (!pick->face.isNull()) {
            hit = pick->face;
        }
        if (hit.isNull()) {
            return;
        }
        if (m_measurePicks.size() >= 2) {
            m_measurePicks.clear();
        }
        m_measurePicks.push_back(hit);
        updateCommandPreview();
        return;
    }
    if ((m_command == Command::Move || m_command == Command::Mirror || m_command == Command::PressPull ||
         m_command == Command::Combine || m_command == Command::Split || m_command == Command::Scale ||
         m_command == Command::Draft || m_command == Command::Thread || m_command == Command::Thicken ||
         (m_command == Command::Pattern && m_patternParams.objects == PatternFeature::Objects::Bodies)) &&
        pick && pick->layer == "body" && pick->point) {
        bodyCommandClick(*pick->point);
        return;
    }
    if (pickingBody()) {
        return;
    }
    if (m_command == Command::Section && pick) {
        if (pick->layer == "planes" && pick->tag >= 0 && pick->tag < 3) {
            const kernel::Plane planes[] = {kernel::Plane::xy(), kernel::Plane::xz(), kernel::Plane::yz()};
            const char* names[] = {"XY", "XZ", "YZ"};
            m_sectionParams.base = planes[pick->tag];
            m_sectionParams.baseName = names[pick->tag];
        } else if (pick->layer == "construction" && pick->tag >= 0 &&
                   pick->tag < static_cast<int>(m_constructionIds.size())) {
            const auto* f = dynamic_cast<const ConstructionPlaneFeature*>(
                m_document.timeline().find(m_constructionIds[static_cast<std::size_t>(pick->tag)]));
            if (f == nullptr) {
                return;
            }
            m_sectionParams.base = f->plane();
            m_sectionParams.baseName = f->name();
        } else if (pick->layer == "body" && !pick->face.isNull()) {
            const auto plane = kernel::planeOfFace(pick->face);
            if (!plane) {
                statusBar()->showMessage(tr("That face is not flat"), 4000);
                return;
            }
            m_sectionParams.base = *plane;
            m_sectionParams.baseName = "Face";
        } else {
            return;
        }
        updateCommandPreview();
        return;
    }
    if (m_command == Command::Plane) {
        if (pick) {
            planeClicked(*pick);
        }
        return;
    }
    if (m_command == Command::Axis) {
        if (pick) {
            axisClicked(*pick);
        }
        return;
    }
    if (m_command == Command::Hole && pick && pick->layer == "holePoints") {
        const auto* sketch = dynamic_cast<const SketchFeature*>(m_document.timeline().find(m_holeParams.sketchId));
        if (sketch == nullptr) {
            return;
        }
        auto& pts = m_holeParams.points;
        if (pts.empty()) {
            pts = HoleFeature::pointIndices(*sketch); // all were on: now list them, less this one
        }
        const auto it = std::find(pts.begin(), pts.end(), pick->tag);
        if (it != pts.end()) {
            if (pts.size() == 1) {
                statusBar()->showMessage(tr("A hole needs at least one point"), 4000);
                return;
            }
            pts.erase(it);
        } else {
            pts.push_back(pick->tag);
        }
        if (pts.size() == HoleFeature::pointIndices(*sketch).size()) {
            pts.clear(); // all of them again
        }
        updateCommandPreview();
        return;
    }
    if (m_command == Command::Hole || m_command == Command::Pattern) {
        return;
    }
    if (m_command == Command::Revolve && pick && pick->layer == "sketches" && pick->tag >= 0) {
        // A line of the profile's sketch: use it as the axis.
        const auto it = std::find(m_axisChoices.begin(), m_axisChoices.end(), pick->tag);
        if (it != m_axisChoices.end()) {
            m_panelAxis->setCurrentIndex(static_cast<int>(it - m_axisChoices.begin()));
        }
        return;
    }
    if (m_extrudePanel != nullptr && m_extrudePicksTarget && pick) {
        if (pick->layer == "body" && pick->point && !pick->face.isNull()) {
            if (!kernel::planeOfFace(pick->face)) {
                statusBar()->showMessage(tr("Extrude To Object needs a flat face"), 4000);
                return;
            }
            m_extrudeParams.toFace = kernel::pointOnFace(pick->face, *pick->point);
            m_extrudeParams.toPlaneId.clear();
            updateExtrudePreview();
            return;
        }
        if (pick->layer == "construction" && pick->tag >= 0 && pick->tag < static_cast<int>(m_constructionIds.size())) {
            m_extrudeParams.toPlaneId = m_constructionIds[static_cast<std::size_t>(pick->tag)];
            m_extrudeParams.toFace.reset();
            updateExtrudePreview();
            return;
        }
    }
    if (m_command == Command::Rib) {
        if (pick && pick->layer == "sketches" && pick->tag >= 0 && pick->tag < static_cast<int>(m_curveTable.size())) {
            const CurveEntry& c = m_curveTable[static_cast<std::size_t>(pick->tag)];
            if (c.sketchId != m_ribParams.sketchId) {
                m_ribParams.sketchId = c.sketchId;
                m_ribParams.curves.clear();
            }
            auto& curves = m_ribParams.curves;
            if (std::erase(curves, c.geometry) == 0) {
                curves.push_back(c.geometry);
            }
            updateCommandPreview();
        }
        return;
    }
    if ((m_command == Command::Pipe || m_command == Command::Coil) && pick && pick->layer == "sketches" &&
        pick->tag >= 0 && pick->tag < static_cast<int>(m_curveTable.size())) {
        const CurveEntry& c = m_curveTable[static_cast<std::size_t>(pick->tag)];
        if (m_command == Command::Pipe) {
            m_pipeParams.pathSketchId = c.sketchId;
            m_pipeParams.pathCurve = c.geometry;
        } else {
            m_coilParams.sketchId = c.sketchId;
            m_coilParams.circle = c.geometry;
        }
        updateCommandPreview();
        return;
    }
    if (m_command == Command::Pipe || m_command == Command::Coil) {
        return;
    }
    if ((m_command == Command::Loft || m_command == Command::Sweep) && pick) {
        if (pick->layer == "profiles" && pick->tag >= 0 && pick->tag < static_cast<int>(m_profileTable.size())) {
            const ProfileEntry& e = m_profileTable[static_cast<std::size_t>(pick->tag)];
            const auto* sk = dynamic_cast<const SketchFeature*>(m_document.timeline().find(e.sketchId));
            if (sk == nullptr) {
                return;
            }
            const int index = kernel::findProfile(sk->plane(), sk->profiles(), e.u, e.v);
            auto same = [&](const features::SketchProfileRef& r) {
                return r.sketchId == e.sketchId && refersTo(*sk, {r.u, r.v}, index);
            };
            if (m_command == Command::Loft) {
                auto& sections = m_loftParams.sections;
                const auto before = sections.size();
                std::erase_if(sections, same);
                if (sections.size() == before) {
                    sections.push_back({e.sketchId, e.u, e.v});
                }
            } else {
                m_sweepParams.profile = same(m_sweepParams.profile) ? features::SketchProfileRef{}
                                                                    : features::SketchProfileRef{e.sketchId, e.u, e.v};
            }
            updateCommandPreview();
            return;
        }
        if (m_command == Command::Sweep && pick->layer == "sketches" && pick->tag >= 0 &&
            pick->tag < static_cast<int>(m_curveTable.size())) {
            const CurveEntry& c = m_curveTable[static_cast<std::size_t>(pick->tag)];
            m_sweepParams.pathSketchId = c.sketchId;
            m_sweepParams.pathCurve = c.geometry;
            updateCommandPreview();
            return;
        }
        return;
    }
    if (!pick || pick->layer != "profiles" || pick->tag < 0 ||
        pick->tag >= static_cast<int>(m_profileTable.size())) {
        return;
    }
    const ProfileEntry& entry = m_profileTable[static_cast<std::size_t>(pick->tag)];
    const auto* sketch = dynamic_cast<const SketchFeature*>(m_document.timeline().find(entry.sketchId));
    if (sketch == nullptr) {
        return;
    }
    // One extrude takes profiles from one sketch.
    if (m_extrudeParams.sketchId != entry.sketchId) {
        m_extrudeParams.sketchId = entry.sketchId;
        m_extrudeParams.profiles.clear();
    }
    const int index = kernel::findProfile(sketch->plane(), sketch->profiles(), entry.u, entry.v);
    auto& refs = m_extrudeParams.profiles;
    const auto before = refs.size();
    std::erase_if(refs, [&](const ExtrudeFeature::ProfileRef& r) { return refersTo(*sketch, r, index); });
    if (refs.size() == before) {
        refs.push_back({entry.u, entry.v});
    }
    if (m_extrudePanel != nullptr) {
        m_extrudePanel->setProfileCount(static_cast<int>(refs.size()));
        updateExtrudePreview();
    } else if (m_command == Command::Revolve) {
        fillAxisChoices();
        updateCommandPreview();
    } else {
        statusBar()->showMessage(tr("%n profile(s) selected. Press E to extrude.", nullptr, static_cast<int>(refs.size())));
    }
    refreshSketchDisplay();
}

void MainWindow::updateExtrudePreview() {
    if (m_extrudePanel == nullptr) {
        return;
    }
    m_extrudePanel->applyTo(m_extrudeParams);
    m_extrudePanel->setProfileCount(static_cast<int>(m_extrudeParams.profiles.size()));
    {
        // To Object: faces and construction planes become clickable targets.
        const bool toObject = m_extrudeParams.extentType == ExtrudeFeature::ExtentType::ToObject;
        if (toObject != m_extrudePicksTarget) {
            m_extrudePicksTarget = toObject;
            m_viewport->setBody(m_document.body(), toObject);
            refreshSketchDisplay();
        }
        QString target;
        if (!m_extrudeParams.toPlaneId.empty()) {
            if (const core::Feature* f = m_document.timeline().find(m_extrudeParams.toPlaneId)) {
                target = QString::fromStdString(f->name());
            }
        } else if (m_extrudeParams.toFace) {
            target = tr("Face");
        }
        m_extrudePanel->setTarget(target);
    }
    const auto* sketch = dynamic_cast<const SketchFeature*>(m_document.timeline().find(m_extrudeParams.sketchId));
    if (sketch == nullptr || m_extrudeParams.profiles.empty()) {
        m_viewport->clearLayer("preview");
        m_extrudePanel->setMessage({});
        return;
    }
    try {
        viewer::DisplayItem item;
        const TimelineContext context(m_document.timeline());
        item.shape = ExtrudeFeature::buildTool(*sketch, m_extrudeParams, m_document.body(), &context);
        item.style.shaded = true;
        item.style.transparency = 0.45;
        item.style.color = m_extrudeParams.operation == features::BodyOperation::Cut ? QColor(220, 60, 60)
                                                                                     : QColor(60, 140, 230);
        m_viewport->setLayer("preview", {item});
        m_extrudePanel->setMessage({});
    } catch (const std::exception& e) {
        m_viewport->clearLayer("preview");
        m_extrudePanel->setMessage(QString::fromUtf8(e.what()));
    }
}

void MainWindow::editParameters() {
    if (busy()) {
        return;
    }
    ParametersDialog dialog(this, m_document.parameters().list());
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    m_document.parameters().setList(dialog.parameters());
    recompute();
    recordHistory();
}

void MainWindow::updateBodyLooks(const kernel::Shape& body, const std::vector<core::Document::Appearance>& looks) {
    std::vector<viewer::OcctViewport::BodyLook> out;
    const auto solids = kernel::solidsOf(body);
    const double tolerance = 1e-4 + 1e-6 * kernel::boundingSize(body);
    for (const auto& look : looks) {
        const Material* m = findMaterial(look.material);
        const auto index = kernel::solidAt(body, look.at, tolerance);
        if (m == nullptr || !index) {
            continue;
        }
        // A later appearance on the same body wins.
        const kernel::Shape& solid = solids[static_cast<std::size_t>(*index)];
        std::erase_if(out, [&](const auto& l) { return kernel::sameShape(l.solid, solid); });
        out.push_back({solid, m->color, m->metal});
    }
    m_viewport->setBodyLooks(std::move(out));
}

void MainWindow::startAppearance() {
    if (busy()) {
        return;
    }
    if (noBody(m_document.body())) {
        statusBar()->showMessage(tr("There is no body to dress yet"), 6000);
        return;
    }
    m_commandFeatureId.clear();
    m_markerBeforeEdit = m_document.timeline().marker();
    m_commandInput = m_document.body();
    m_appearanceWork = m_document.appearances();
    m_command = Command::Appearance;
    m_extrudeParams = {};
    m_panel = new FeaturePanel(this, tr("Appearance"));
    QStringList names{tr("Default (remove)")};
    for (const Material& m : kMaterials) {
        names << QString::fromLatin1(m.name);
    }
    m_panelChoices = {m_panel->addChoice(tr("Material"), names, 1)};
    // Small colour swatches beside the names.
    for (int i = 1; i < m_panelChoices[0]->count(); ++i) {
        QPixmap swatch(14, 14);
        swatch.fill(kMaterials[i - 1].color);
        m_panelChoices[0]->setItemIcon(i, QIcon(swatch));
    }
    m_panelSelection = m_panel->addSelection(tr("Bodies"));
    openCommandPanel();
    statusBar()->showMessage(tr("Appearance: choose a material, then click the bodies to wear it"));
}

// ---------------------------------------------------------------------------
// Design history: each finished operation stores the design as it was before.

void MainWindow::resetHistory() {
    m_undoStack.clear();
    m_redoStack.clear();
    m_currentState = io::designToJson(m_document);
    updateUndoActions();
}

void MainWindow::recordHistory() {
    std::string now;
    try {
        now = io::designToJson(m_document);
    } catch (const std::exception&) {
        return; // a design that cannot be saved cannot be stepped back to either
    }
    if (now == m_currentState) {
        return;
    }
    m_undoStack.push_back(std::move(m_currentState));
    if (m_undoStack.size() > 100) {
        m_undoStack.erase(m_undoStack.begin());
    }
    m_redoStack.clear();
    m_currentState = std::move(now);
    updateUndoActions();
}

void MainWindow::restoreState(const std::string& state) {
    core::Document restored;
    io::designFromJson(state, restored);
    m_document = std::move(restored);
    m_extrudeParams = {};
    recompute();
}

void MainWindow::undoDesign() {
    if (busy() || m_undoStack.empty()) {
        return;
    }
    m_redoStack.push_back(m_currentState);
    m_currentState = m_undoStack.back();
    m_undoStack.pop_back();
    restoreState(m_currentState);
    updateUndoActions();
    statusBar()->showMessage(tr("Undone"), 2000);
}

void MainWindow::redoDesign() {
    if (busy() || m_redoStack.empty()) {
        return;
    }
    m_undoStack.push_back(m_currentState);
    m_currentState = m_redoStack.back();
    m_redoStack.pop_back();
    restoreState(m_currentState);
    updateUndoActions();
    statusBar()->showMessage(tr("Redone"), 2000);
}

void MainWindow::updateUndoActions() {
    if (m_undoAction == nullptr || m_sketchEditor != nullptr) {
        return;
    }
    m_undoAction->setEnabled(!m_undoStack.empty());
    m_redoAction->setEnabled(!m_redoStack.empty());
}

void MainWindow::recompute() {
    m_document.recompute();
    if (!m_loading && !m_dirty) {
        m_dirty = true;
        updateTitle();
    }
    updateBodyLooks(m_document.body(), m_document.appearances());
    m_viewport->setBody(m_document.body());
    refreshPanels();
    refreshSketchDisplay();
    if (m_sketchEditor == nullptr) {
        const auto& timeline = m_document.timeline();
        for (std::size_t i = 0; i < timeline.size(); ++i) {
            if (timeline.at(i).state() == core::FeatureState::Error) {
                statusBar()->showMessage(tr("%1: %2")
                                             .arg(QString::fromStdString(timeline.at(i).name()),
                                                  QString::fromStdString(timeline.at(i).errorMessage())));
                return;
            }
        }
        if (!m_document.body().isNull()) {
            statusBar()->showMessage(tr("Volume: %1 mm³").arg(kernel::volume(m_document.body()), 0, 'f', 3));
        }
    }
}

void MainWindow::refreshSketchDisplay() {
    std::vector<viewer::DisplayItem> curves;
    std::vector<viewer::DisplayItem> profiles;
    m_profileTable.clear();
    m_curveTable.clear();
    const auto& timeline = m_document.timeline();
    for (std::size_t i = 0; i < timeline.marker() && i < timeline.size(); ++i) {
        const auto* sketch = dynamic_cast<const SketchFeature*>(&timeline.at(i));
        if (sketch == nullptr || sketch->isSuppressed() || !sketch->isVisible() || sketch->id() == m_sketchFeatureId) {
            continue;
        }
        const bool axisSource = m_command == Command::Revolve && sketch->id() == m_extrudeParams.sketchId;
        const auto& geoms = sketch->sketch().geometries();
        for (std::size_t gi = 0; gi < geoms.size(); ++gi) {
            const sketch::Geometry& g = geoms[gi];
            if (g.type == sketch::GeomType::Point) {
                continue;
            }
            viewer::DisplayItem item;
            if (axisSource && g.type == sketch::GeomType::Line) {
                item.style.pickable = true;
                item.style.tag = static_cast<int>(gi);
            }
            const bool coilCircle = m_command == Command::Coil &&
                                    (g.type == sketch::GeomType::Circle || g.type == sketch::GeomType::Arc);
            const bool ribCurve = m_command == Command::Rib &&
                                  (g.type == sketch::GeomType::Line || g.type == sketch::GeomType::Arc);
            if (m_command == Command::Sweep || m_command == Command::Pipe || coilCircle || ribCurve) {
                // Any curve can be (part of) the path; a coil winds round a circle.
                item.style.pickable = true;
                item.style.tag = static_cast<int>(m_curveTable.size());
                m_curveTable.push_back({sketch->id(), static_cast<int>(gi)});
            }
            item.shape = kernel::makeEdge(sketch->plane(), SketchFeature::toPlanarCurve(g));
            item.style.color = g.construction ? kConstructionCurve : g.external ? QColor(150, 60, 150) : kSketchCurve;
            item.style.dashed = g.construction;
            item.style.lineWidth = 1.5;
            const bool pickedCurve =
                (m_command == Command::Pipe && sketch->id() == m_pipeParams.pathSketchId &&
                 static_cast<int>(gi) == m_pipeParams.pathCurve) ||
                (m_command == Command::Coil && sketch->id() == m_coilParams.sketchId &&
                 static_cast<int>(gi) == m_coilParams.circle) ||
                (m_command == Command::Rib && sketch->id() == m_ribParams.sketchId &&
                 std::find(m_ribParams.curves.begin(), m_ribParams.curves.end(), static_cast<int>(gi)) !=
                     m_ribParams.curves.end());
            if (pickedCurve) {
                item.style.color = QColor(255, 115, 0);
                item.style.lineWidth = 3.0;
            }
            if (axisSource && m_revolveParams.axis == RevolveFeature::Axis::SketchLine &&
                m_revolveParams.axisLine == static_cast<int>(gi)) {
                item.style.color = QColor(255, 115, 0);
                item.style.lineWidth = 3.0;
            }
            curves.push_back(item);
        }
        if (m_sketchEditor != nullptr || pickingBody()) {
            continue;
        }
        const bool fromThisSketch = m_extrudeParams.sketchId == sketch->id();
        for (std::size_t k = 0; k < sketch->profiles().size(); ++k) {
            const kernel::Profile& p = sketch->profiles()[k];
            bool selected = false;
            if (fromThisSketch) {
                for (const auto& ref : m_extrudeParams.profiles) {
                    selected = selected || refersTo(*sketch, ref, static_cast<int>(k));
                }
            }
            auto chosen = [&](const features::SketchProfileRef& r) {
                return r.sketchId == sketch->id() && refersTo(*sketch, {r.u, r.v}, static_cast<int>(k));
            };
            if (m_command == Command::Loft) {
                selected = std::any_of(m_loftParams.sections.begin(), m_loftParams.sections.end(), chosen);
            } else if (m_command == Command::Sweep) {
                selected = chosen(m_sweepParams.profile);
            }
            viewer::DisplayItem item;
            item.shape = p.face;
            item.style.shaded = true;
            item.style.transparency = selected ? 0.3 : 0.65;
            item.style.color = selected ? kProfileSelected : kProfileIdle;
            // Not while choosing a plane: profiles are drawn on top and would win the pick.
            item.style.pickable = !m_pickingPlane && m_command != Command::Plane && m_command != Command::Axis &&
                                  m_command != Command::Section &&
                                  m_command != Command::Pipe && m_command != Command::Coil &&
                                  m_command != Command::Rib;
            item.style.tag = static_cast<int>(m_profileTable.size());
            profiles.push_back(item);
            m_profileTable.push_back({sketch->id(), p.u, p.v});
        }
    }
    m_viewport->setLayer("sketches", curves);
    m_viewport->setLayer("profiles", profiles);

    // Construction planes: translucent orange, like Fusion's; clickable while choosing a plane.
    std::vector<viewer::DisplayItem> planes;
    m_constructionIds.clear();
    const bool choosing = m_pickingPlane || m_command == Command::Plane || m_command == Command::Section ||
                          ((m_command == Command::Mirror || m_command == Command::Split || m_command == Command::Draft) &&
                           m_planesPickable) ||
                          (m_extrudePanel != nullptr && m_extrudePicksTarget);
    const double size = std::max(20.0, kernel::boundingSize(m_document.body()) * 0.45);
    for (std::size_t i = 0; i < timeline.marker() && i < timeline.size(); ++i) {
        const auto* plane = dynamic_cast<const ConstructionPlaneFeature*>(&timeline.at(i));
        if (plane == nullptr || plane->isSuppressed() || !plane->isVisible() || plane->id() == m_commandFeatureId) {
            continue;
        }
        viewer::DisplayItem item;
        item.shape = kernel::makePlaneSquare(plane->plane(), size);
        item.style.shaded = true;
        item.style.transparency = 0.72;
        item.style.color = QColor(245, 170, 50);
        item.style.onTop = false;
        item.style.pickable = choosing;
        item.style.tag = static_cast<int>(m_constructionIds.size());
        planes.push_back(item);
        viewer::DisplayItem outline;
        outline.shape = item.shape;
        outline.style.color = QColor(205, 120, 30);
        outline.style.lineWidth = 1.2;
        outline.style.onTop = false;
        planes.push_back(outline);
        m_constructionIds.push_back(plane->id());
    }
    m_viewport->setLayer("construction", planes);

    // Construction axes: long thin lines, like Fusion's.
    std::vector<viewer::DisplayItem> axes;
    for (std::size_t i = 0; i < timeline.marker() && i < timeline.size(); ++i) {
        const auto* axis = dynamic_cast<const ConstructionAxisFeature*>(&timeline.at(i));
        if (axis == nullptr || axis->isSuppressed() || !axis->isVisible() || axis->id() == m_commandFeatureId ||
            !axis->axis()) {
            continue;
        }
        axes.push_back(axisLineItem(*axis->axis(), QColor(205, 120, 30), 1.6));
    }
    m_viewport->setLayer("constructionAxes", axes);
}

viewer::DisplayItem MainWindow::axisLineItem(const kernel::Line3& axis, const QColor& color, double width) const {
    const double size = std::max(20.0, kernel::boundingSize(m_document.body()) * 0.45);
    const kernel::Point3 o = axis.origin;
    const kernel::Vec3 d = axis.direction;
    viewer::DisplayItem item;
    item.shape = kernel::makeSegment({o.x - d.x * size, o.y - d.y * size, o.z - d.z * size},
                                     {o.x + d.x * size, o.y + d.y * size, o.z + d.z * size});
    item.style.color = color;
    item.style.lineWidth = width;
    item.style.onTop = false;
    return item;
}

namespace {

QIcon axisIcon(ConstructionAxisFeature::Kind kind) {
    switch (kind) {
    case ConstructionAxisFeature::Kind::Cylinder:
        break;
    case ConstructionAxisFeature::Kind::TwoPoints:
        return icon("twoPointAxis");
    case ConstructionAxisFeature::Kind::Edge:
        return icon("edgeAxis");
    }
    return icon("cylinderAxis");
}

QIcon planeIcon(ConstructionPlaneFeature::Kind kind) {
    switch (kind) {
    case ConstructionPlaneFeature::Kind::Offset:
        break;
    case ConstructionPlaneFeature::Kind::Angle:
        return icon("anglePlane");
    case ConstructionPlaneFeature::Kind::Midplane:
        return icon("midplane");
    case ConstructionPlaneFeature::Kind::ThreePoints:
        return icon("threePointPlane");
    case ConstructionPlaneFeature::Kind::Tangent:
        return icon("tangentPlane");
    }
    return icon("plane");
}

} // namespace

void MainWindow::refreshPanels() {
    const auto& timeline = m_document.timeline();

    m_timeline->clear();
    auto featureIcon = [](const core::Feature& feature) {
        const std::string type = feature.typeName();
        if (type == "Sketch") {
            return icon("sketch");
        }
        if (type == "Extrude") {
            return icon("extrude");
        }
        if (const auto* pr = dynamic_cast<const PrimitiveFeature*>(&feature)) {
            return icon(QString::fromLatin1(PrimitiveFeature::kindName(pr->params().kind)).toLower());
        }
        for (const char* name : {"Revolve", "Fillet", "Chamfer", "Shell", "Hole"}) {
            if (type == name) {
                return icon(QString::fromLatin1(name).toLower());
            }
        }
        if (const auto* plane = dynamic_cast<const ConstructionPlaneFeature*>(&feature)) {
            return planeIcon(plane->params().kind);
        }
        if (const auto* axis = dynamic_cast<const ConstructionAxisFeature*>(&feature)) {
            return axisIcon(axis->params().kind);
        }
        if (type == "Rectangular Pattern") {
            return icon("rectPattern");
        }
        if (type == "Circular Pattern") {
            return icon("circPattern");
        }
        if (type == "Move" || type == "Copy") {
            return icon("move");
        }
        if (type == "Mirror") {
            return icon("mirrorBody");
        }
        if (type == "Press Pull") {
            return icon("pressPull");
        }
        if (type == "Thicken") {
            return icon("thicken");
        }
        if (type == "Loft") {
            return icon("loft");
        }
        if (type == "Combine") {
            return icon("combine");
        }
        if (type == "Draft") {
            return icon("draft");
        }
        if (type == "Split Body") {
            return icon("splitBody");
        }
        if (type == "Scale") {
            return icon("scale");
        }
        if (type == "Sweep") {
            return icon("sweep");
        }
        if (type == "Rib") {
            return icon("rib");
        }
        if (type == "Web") {
            return icon("web");
        }
        if (type == "Pipe") {
            return icon("pipe");
        }
        if (type == "Coil") {
            return icon("coil");
        }
        if (type == "Thread") {
            return icon("thread");
        }
        return icon("import");
    };
    auto addMarker = [this] {
        // The rollback marker: a slim bar between features.
        QPixmap bar(22, 22);
        bar.fill(Qt::transparent);
        QPainter p(&bar);
        p.fillRect(QRect(9, 1, 4, 20), QColor(6, 150, 215));
        p.end();
        auto* item = new QListWidgetItem(QIcon(bar), QString(), m_timeline);
        item->setFlags(Qt::ItemIsEnabled);
        item->setToolTip(tr("Rollback marker: features to the right are not computed"));
    };
    for (std::size_t i = 0; i < timeline.size(); ++i) {
        if (i == timeline.marker()) {
            addMarker();
        }
        const core::Feature& feature = timeline.at(i);
        QString tip = QString::fromStdString(feature.name()) + " (" + QString::fromStdString(feature.typeName()) + ")";
        QIcon featureIco = featureIcon(feature);
        const bool active = i < timeline.marker() && !feature.isSuppressed();
        QPixmap pix = featureIco.pixmap(QSize(22, 22), active ? QIcon::Normal : QIcon::Disabled);
        if (feature.state() == core::FeatureState::Error) {
            QPainter p(&pix);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(Qt::white, 1));
            p.setBrush(QColor(214, 64, 52));
            p.drawEllipse(QRectF(pix.width() / pix.devicePixelRatio() - 9, 0, 9, 9));
            tip += "\n" + QString::fromStdString(feature.errorMessage());
        }
        if (feature.isSuppressed()) {
            tip += tr("\nSuppressed");
        }
        auto* item = new QListWidgetItem(QIcon(pix), QString(), m_timeline);
        item->setData(kTimelineIndexRole, QVariant::fromValue(i));
        item->setToolTip(tip + tr("\nDouble-click to edit; right-click for more"));
        if (feature.id() == m_sketchFeatureId || feature.id() == m_extrudeFeatureId ||
            feature.id() == m_commandFeatureId) {
            item->setSelected(true);
        }
    }
    if (timeline.marker() >= timeline.size() && timeline.size() > 0) {
        addMarker();
    }

    const QSignalBlocker block(m_browser);
    m_browser->clear();
    auto* root = new QTreeWidgetItem(m_browser, {m_path.isEmpty() ? tr("(Unsaved)") : QFileInfo(m_path).completeBaseName()});
    root->setIcon(0, icon("body"));
    new QTreeWidgetItem(root, {tr("Origin")});
    root->child(0)->setIcon(0, icon("origin"));
    QTreeWidgetItem* construction = nullptr;
    for (std::size_t i = 0; i < timeline.size(); ++i) {
        if (const auto* axis = dynamic_cast<const ConstructionAxisFeature*>(&timeline.at(i))) {
            if (construction == nullptr) {
                construction = new QTreeWidgetItem(root, {tr("Construction")});
                construction->setIcon(0, icon("folder"));
            }
            auto* item = new QTreeWidgetItem(construction, {QString::fromStdString(axis->name())});
            item->setIcon(0, axisIcon(axis->params().kind));
            item->setData(0, kFeatureIdRole, QString::fromStdString(axis->id()));
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(0, axis->isVisible() ? Qt::Checked : Qt::Unchecked);
            item->setToolTip(0, tr("%1. Double-click to edit.").arg(tr(ConstructionAxisFeature::kindName(axis->params().kind))));
            continue;
        }
        const auto* plane = dynamic_cast<const ConstructionPlaneFeature*>(&timeline.at(i));
        if (plane == nullptr) {
            continue;
        }
        if (construction == nullptr) {
            construction = new QTreeWidgetItem(root, {tr("Construction")});
            construction->setIcon(0, icon("folder"));
        }
        auto* item = new QTreeWidgetItem(construction, {QString::fromStdString(plane->name())});
        item->setIcon(0, planeIcon(plane->params().kind));
        item->setData(0, kFeatureIdRole, QString::fromStdString(plane->id()));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, plane->isVisible() ? Qt::Checked : Qt::Unchecked);
        item->setToolTip(0, tr("Offset %1 mm from %2. Double-click to edit.")
                                .arg(plane->params().offset)
                                .arg(QString::fromStdString(plane->params().baseName)));
    }
    auto* sketches = new QTreeWidgetItem(root, {tr("Sketches")});
    sketches->setIcon(0, icon("folder"));
    for (std::size_t i = 0; i < timeline.size(); ++i) {
        const auto* s = dynamic_cast<const SketchFeature*>(&timeline.at(i));
        if (s == nullptr) {
            continue;
        }
        auto* item = new QTreeWidgetItem(sketches, {QString::fromStdString(s->name())});
        item->setIcon(0, icon("sketch"));
        item->setData(0, kFeatureIdRole, QString::fromStdString(s->id()));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, s->isVisible() ? Qt::Checked : Qt::Unchecked);
        item->setToolTip(0, tr("On the %1 plane. Double-click to edit.").arg(QString::fromStdString(s->planeName())));
    }
    auto* bodies = new QTreeWidgetItem(root, {tr("Bodies")});
    bodies->setIcon(0, icon("folder"));
    const int count = m_document.body().isNull() ? 0 : kernel::solidCount(m_document.body());
    for (int i = 1; i <= count; ++i) {
        (new QTreeWidgetItem(bodies, {tr("Body%1").arg(i)}))->setIcon(0, icon("body"));
    }
    m_browser->expandAll();
}

} // namespace fission::ui
