#pragma once

#include "fission/core/Document.h"
#include "fission/features/ExtrudeFeature.h"
#include "fission/kernel/Planar.h"
#include "fission/sketch/Sketch.h"

#include <QMainWindow>

#include <optional>
#include <string>
#include <vector>

class QAction;
class QListWidget;
class QListWidgetItem;
class QToolBar;
class QTreeWidget;
class QTreeWidgetItem;

namespace fission::viewer {
class OcctViewport;
}

namespace fission::ui {

class ExtrudePanel;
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
    void addBox();
    void importFile();
    void createSketch(const kernel::Plane& plane, const std::string& planeName);
    // Create Sketch without a plane: the user clicks an origin plane or a flat face.
    void pickSketchPlane();
    void endPlanePick();
    void editSketch(const std::string& featureId);
    void finishSketch();
    void startExtrude(const std::string& editFeatureId = {});
    void finishExtrude(bool accepted);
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

    // Pickable profiles currently shown, indexed by their display tag.
    struct ProfileEntry {
        std::string sketchId;
        double u = 0.0;
        double v = 0.0;
    };
    std::vector<ProfileEntry> m_profileTable;
};

} // namespace fission::ui
