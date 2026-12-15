add_library(fission_ui
    src/MainWindow.cpp
    src/BoxDialog.cpp
    src/SketchEditor.cpp
    src/ExtrudePanel.cpp
    src/FeaturePanel.cpp
    src/MarkingMenu.cpp
    src/Theme.cpp
    src/ParametersDialog.cpp
    include/fission/ui/MainWindow.h
    include/fission/ui/BoxDialog.h
    include/fission/ui/SketchEditor.h
    include/fission/ui/ExtrudePanel.h
    include/fission/ui/FeaturePanel.h
    include/fission/ui/MarkingMenu.h
    include/fission/ui/Theme.h
    include/fission/ui/ParametersDialog.h
)
add_library(Fission::ui ALIAS fission_ui)
target_include_directories(fission_ui PUBLIC include)
target_link_libraries(fission_ui PUBLIC Fission::core Fission::features Fission::io Fission::viewer Qt6::Widgets)
fission_set_warnings(fission_ui)
