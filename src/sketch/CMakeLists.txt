# 2D sketches and their constraint solver. No Qt, no OCCT.
add_library(fission_sketch
    src/Sketch.cpp
    src/Solver.cpp
    src/Edit.cpp
    src/Shapes.cpp
)
add_library(Fission::sketch ALIAS fission_sketch)
target_include_directories(fission_sketch PUBLIC include)
fission_set_warnings(fission_sketch)
