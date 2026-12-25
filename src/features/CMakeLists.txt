add_library(fission_features
    src/BodyOperation.cpp
    src/PrimitiveFeature.cpp
    src/ImportedBodyFeature.cpp
    src/SketchFeature.cpp
    src/ExtrudeFeature.cpp
    src/RevolveFeature.cpp
    src/DressUpFeature.cpp
    src/ConstructionPlaneFeature.cpp
    src/ConstructionAxisFeature.cpp
    src/HoleFeature.cpp
    src/PatternFeature.cpp
    src/BodyFeatures.cpp
    src/SweepLoftFeatures.cpp
)
add_library(Fission::features ALIAS fission_features)
target_include_directories(fission_features PUBLIC include)
target_link_libraries(fission_features PUBLIC Fission::core Fission::sketch)
fission_set_warnings(fission_features)
