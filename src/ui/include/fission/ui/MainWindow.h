#pragma once

#include "fission/core/Document.h"
#include "fission/features/ConstructionAxisFeature.h"
#include "fission/features/ConstructionPlaneFeature.h"
#include "fission/features/DressUpFeature.h"
#include "fission/features/HoleFeature.h"
#include "fission/features/PatternFeature.h"
#include "fission/features/PrimitiveFeature.h"
#include "fission/features/BodyFeatures.h"
#include "fission/features/SweepLoftFeatures.h"
#include "fission/features/ExtrudeFeature.h"
#include "fission/features/RevolveFeature.h"
#include "fission/kernel/Shape.h"
#include "fission/kernel/Planar.h"
#include "fission/sketch/Sketch.h"

#include <QMainWindow>

#include <optional>
#include <string>
#include <vector>

class QAction;
class QColor;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;
class QListWidget;
class QListWidgetItem;
class QToolBar;
class QTreeWidget;
class QTreeWidgetItem;

namespace fission::viewer {
class OcctViewport;
struct Pick;
struct DisplayItem;
}

namespace fission::ui {

class ExtrudePanel;
class FeaturePanel;
class SketchEditor;

// Fusion-style layout: browser on the left, viewport in the centre,
// timeline along the bottom.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    [[nodiscard]] const core::Document& document() const { return m_document; }
    // Opens a design; returns false (after telling the user) if it could not be read.
    bool openFile(const QString& path);
    [[nodiscard]] viewer::OcctViewport* viewport() const { return m_viewport; }

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void newDesign();
    void openDesign();
    bool save();
    bool saveAs();
    bool saveTo(const QString& path);
    // Offers to save unsaved changes; false if the user cancelled.
    bool maybeSave();
    void updateTitle();

    void createActions();
    void createSketchToolbar();
    void createBrowser();
    void createTimeline();

    // Modelling commands.
    void importFile();
    void createSketch(const kernel::Plane& plane, const std::string& planeName, const std::string& planeFeatureId = {});
    // Origin planes to click, and the model's faces pickable (sketch placement, Offset Plane).
    void showPlaneChoices(bool pickable = true);
    // Create Sketch without a plane: the user clicks an origin plane or a flat face.
    void pickSketchPlane();
    void endPlanePick();
    void editSketch(const std::string& featureId);
    void finishSketch();
    void startExtrude(const std::string& editFeatureId = {});
    void finishExtrude(bool accepted);
    // Revolve, Fillet, Chamfer and Shell: one command at a time, with a FeaturePanel.
    void startRevolve(const std::string& editFeatureId = {});
    void startDressUp(features::DressUpFeature::Kind kind, const std::string& editFeatureId = {});
    void finishCommand(bool accepted);
    void updateCommandPreview();
    void dressUpClick(const kernel::Point3& at);
    void fillAxisChoices();
    void readCommandPanel();
    void startPlane(features::ConstructionPlaneFeature::Kind kind, const std::string& editFeatureId = {});
    void showOriginAxes(bool shown);
    void startProperties();
    void startAxis(features::ConstructionAxisFeature::Kind kind, const std::string& editFeatureId = {});
    void axisClicked(const viewer::Pick& pick);
    // Construction axes before the marker that have computed, for Revolve and Pattern.
    [[nodiscard]] std::vector<const features::ConstructionAxisFeature*> availableAxes() const;
    [[nodiscard]] viewer::DisplayItem axisLineItem(const kernel::Line3& axis, const QColor& color, double width) const;
    std::optional<std::pair<kernel::Plane, std::string>> pickedPlane(const viewer::Pick& pick);
    void planeClicked(const viewer::Pick& pick);
    [[nodiscard]] QString planeSelectionText() const;
    void startHole(const std::string& editFeatureId = {});
    void startPattern(features::PatternFeature::Kind kind, const std::string& editFeatureId = {});
    // Shows the command's panel and locks the other model commands until it closes.
    void openCommandPanel();
    // Design-level undo: snapshots of the design (as saved) after each finished operation.
    void editParameters();
    void resetHistory();
    void recordHistory();
    void restoreState(const std::string& state);
    void undoDesign();
    void redoDesign();
    void updateUndoActions();
    void startMove(const std::string& editFeatureId = {});
    void startMirror(const std::string& editFeatureId = {});
    void startPressPull(const std::string& editFeatureId = {});
    void startThicken(const std::string& editFeatureId = {});
    void startLoft(const std::string& editFeatureId = {});
    void startCombine(const std::string& editFeatureId = {});
    void startMeasure();
    void startSection();
    void startAppearance();
    // Tells the viewport which solids of `body` wear which appearance.
    void updateBodyLooks(const kernel::Shape& body, const std::vector<core::Document::Appearance>& looks);
    void startDraft(const std::string& editFeatureId = {});
    void startThread(const std::string& editFeatureId = {});
    void updateThreadSize();
    void startSplit(const std::string& editFeatureId = {});
    void startScale(const std::string& editFeatureId = {});
    // The bodies the running body command has picked (Move, Mirror, Split, Scale).
    std::vector<kernel::Point3>* pickedBodies();
    void startSweep(const std::string& editFeatureId = {});
    void startPipe(const std::string& editFeatureId = {});
    void startRib(features::RibFeature::Kind kind, const std::string& editFeatureId = {});
    void startCoil(const std::string& editFeatureId = {});
    void startPrimitive(features::PrimitiveFeature::Kind kind, const std::string& editFeatureId = {});
    void primitiveClicked(const viewer::Pick& pick);
    // Whether the running command picks bodies, edges or faces of the body (not profiles).
    [[nodiscard]] bool pickingBody() const;
    // Body commands: toggles the solid (or face, for Press Pull) under a click.
    void bodyCommandClick(const kernel::Point3& at);
    void showBodySelection();
    void editFeature(std::size_t index);
    void deleteFeature(std::size_t index);

    void onTimelineActivated(QListWidgetItem* item);
    void onTimelineMenu(const QPoint& pos);
    void onBrowserActivated(QTreeWidgetItem* item);
    void onBrowserChanged(QTreeWidgetItem* item);
    void onViewportClicked(const QPoint& pos, Qt::KeyboardModifiers modifiers);
    // Fusion's right-click marking menu, for whatever is going on.
    void showMarkingMenu(QPoint globalPos);
    [[nodiscard]] QAction* sketchAction(const QString& text) const;

    void recompute();
    void refreshPanels();
    void refreshSketchDisplay();
    void updateExtrudePreview();
    [[nodiscard]] std::string uniqueName(const std::string& type) const;
    [[nodiscard]] bool busy() const;

    core::Document m_document;
    QString m_path;      // empty until saved
    bool m_dirty = false;
    bool m_loading = false;
    viewer::OcctViewport* m_viewport = nullptr;
    QTreeWidget* m_browser = nullptr;
    QListWidget* m_timeline = nullptr;
    QToolBar* m_designToolbar = nullptr;
    QToolBar* m_sketchToolbar = nullptr;
    std::vector<QAction*> m_modelActions;  // disabled while sketching
    std::vector<QAction*> m_sketchActions; // enabled only while sketching
    // For the marking menu: Repeat, and the view commands.
    QPoint m_menuPos; // where the last right click in the viewport was (global)
    QAction* m_lastModelCommand = nullptr;
    QAction* m_lastSketchCommand = nullptr;
    QAction* m_sketchPlaneAction = nullptr;
    QAction* m_extrudeAction = nullptr;
    QAction* m_boxAction = nullptr;
    QAction* m_fitAction = nullptr;
    QAction* m_homeAction = nullptr;
    QAction* m_revolveAction = nullptr;
    QAction* m_filletAction = nullptr;
    QAction* m_chamferAction = nullptr;
    QAction* m_shellAction = nullptr;
    QAction* m_holeAction = nullptr;
    QAction* m_planeAction = nullptr;
    QAction* m_moveAction = nullptr;
    QAction* m_undoAction = nullptr;
    std::vector<QAction*> m_navActions; // Orbit, Pan, Zoom, Look At
    QAction* m_redoAction = nullptr;
    std::vector<std::string> m_undoStack;
    std::vector<std::string> m_redoStack;
    std::string m_currentState;
    QAction* m_mirrorAction = nullptr;
    QAction* m_pressPullAction = nullptr;

    // Choosing a sketch plane.
    bool m_pickingPlane = false;

    // Sketch being edited.
    SketchEditor* m_sketchEditor = nullptr;
    std::string m_sketchFeatureId;
    std::size_t m_markerBeforeEdit = 0;

    // Extrude being created or edited.
    ExtrudePanel* m_extrudePanel = nullptr;
    std::string m_extrudeFeatureId; // empty when creating
    features::ExtrudeFeature::Params m_extrudeParams;
    bool m_extrudePicksTarget = false; // To Object: clicks pick the face or plane

    // Revolve / Fillet / Chamfer / Shell being created or edited. Revolve picks profiles
    // through m_extrudeParams.sketchId / .profiles, like Extrude.
    enum class Command {
        None,
        Revolve,
        DressUp,
        Plane,
        Axis,
        Hole,
        Pattern,
        Move,
        Mirror,
        PressPull,
        Loft,
        Sweep,
        Combine,
        Split,
        Scale,
        Measure,
        Properties,
        Draft,
        Section,
        Appearance,
        Pipe,
        Coil,
        Thread,
        Primitive,
        Thicken,
        Rib,
    };
    Command m_command = Command::None;
    FeaturePanel* m_panel = nullptr;
    std::string m_commandFeatureId; // empty when creating
    kernel::Shape m_commandInput;   // the body the dress-up feature modifies
    features::DressUpFeature::Params m_dressParams;
    features::RevolveFeature::Params m_revolveParams;
    QLabel* m_panelSelection = nullptr;
    QDoubleSpinBox* m_panelSize = nullptr;
    QComboBox* m_panelAxis = nullptr;
    QComboBox* m_panelOperation = nullptr;
    QComboBox* m_panelObjects = nullptr; // Pattern: features or bodies
    features::ConstructionPlaneFeature::Params m_planeParams;
    features::ConstructionAxisFeature::Params m_axisParams;
    int m_propertiesBody = -1; // Properties: the solid shown
    std::vector<std::string> m_axisChoiceIds; // Revolve / Pattern axis entries: a construction axis id, or empty
    features::HoleFeature::Params m_holeParams;
    features::PatternFeature::Params m_patternParams;
    features::MoveFeature::Params m_moveParams;
    features::MirrorFeature::Params m_mirrorParams;
    features::PressPullFeature::Params m_pressParams;
    features::ThickenFeature::Params m_thickenParams;
    features::LoftFeature::Params m_loftParams;
    features::CombineFeature::Params m_combineParams;
    bool m_combineHasTarget = false;
    bool m_planesPickable = false; // the origin planes shown can be clicked
    std::vector<kernel::Shape> m_measurePicks; // Measure: up to two edges or faces
    features::ConstructionPlaneFeature::Params m_sectionParams; // Section Analysis: plane + offset
    std::optional<kernel::Plane> m_section;                     // the section shown, if any
    QAction* m_sectionAction = nullptr;
    std::vector<core::Document::Appearance> m_appearanceWork; // Appearance: being edited
    features::SplitBodyFeature::Params m_splitParams;
    features::ScaleFeature::Params m_scaleParams;
    features::DraftFeature::Params m_draftParams;
    features::ThreadFeature::Params m_threadParams;
    bool m_threadHasFace = false;
    features::SweepFeature::Params m_sweepParams;
    features::PipeFeature::Params m_pipeParams;
    features::RibFeature::Params m_ribParams;
    features::CoilFeature::Params m_coilParams;
    features::PrimitiveFeature::Params m_primitiveParams;
    // Sweep: pickable sketch curves shown, indexed by display tag.
    struct CurveEntry {
        std::string sketchId;
        int geometry = -1;
    };
    std::vector<CurveEntry> m_curveTable;
    // Further inputs of the open panel, in the order the command adds them.
    std::vector<QComboBox*> m_panelChoices;
    std::vector<QDoubleSpinBox*> m_panelLengths;
    std::vector<QSpinBox*> m_panelCounts;
    std::vector<QLabel*> m_panelLabels;
    std::vector<std::string> m_choiceIds; // feature ids behind the first choice (hole sketch, pattern source)
    std::vector<std::string> m_constructionIds; // construction planes shown, by display tag
    std::string m_axisSketchId;     // whose lines m_panelAxis lists
    std::vector<int> m_axisChoices; // per axis entry: a sketch line index, -1/-2/-3 for X/Y/Z, or -10 for m_axisChoiceIds

    // Pickable profiles currently shown, indexed by their display tag.
    struct ProfileEntry {
        std::string sketchId;
        double u = 0.0;
        double v = 0.0;
    };
    std::vector<ProfileEntry> m_profileTable;
};

} // namespace fission::ui
