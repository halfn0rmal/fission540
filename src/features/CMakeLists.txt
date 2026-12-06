add_library(fission_features
    src/BodyOperation.cpp
    src/BoxFeature.cpp
    src/ImportedBodyFeature.cpp
    src/SketchFeature.cpp
    src/ExtrudeFeature.cpp
)
add_library(Fission::features ALIAS fission_features)
target_include_directories(fission_features PUBLIC include)
target_link_libraries(fission_features PUBLIC Fission::core Fission::sketch)
fission_set_warnings(fission_features)
