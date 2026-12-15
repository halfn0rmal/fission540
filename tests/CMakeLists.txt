find_package(Catch2 3 QUIET)
if(NOT Catch2_FOUND)
    include(FetchContent)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.5.4)
    FetchContent_MakeAvailable(Catch2)
endif()

add_executable(fission_tests
    kernel/test_primitives.cpp
    kernel/test_planar.cpp
    core/test_timeline.cpp
    core/test_json.cpp
    core/test_parameters.cpp
    sketch/test_solver.cpp
    sketch/test_edit.cpp
    sketch/test_shapes.cpp
    features/test_sketch_extrude.cpp
    features/test_modify.cpp
    features/test_body_features.cpp
    features/test_sweep_loft.cpp
    io/test_sab.cpp
    io/test_f3d_design.cpp
    io/test_f3d_samples.cpp
    io/test_design_file.cpp
)
target_link_libraries(fission_tests PRIVATE Fission::features Fission::sketch Fission::io Catch2::Catch2WithMain)
fission_set_warnings(fission_tests)
target_compile_definitions(fission_tests PRIVATE FISSION_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")

include(Catch)
# Catch2 exits with 4 when every selected test is skipped (e.g. no local .f3d samples).
catch_discover_tests(fission_tests PROPERTIES SKIP_RETURN_CODE 4)

# Drives the real UI on a display; run by hand, not by ctest.
if(FISSION_BUILD_APP)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(fission_gui_smoke gui/sketch_smoke.cpp)
    target_link_libraries(fission_gui_smoke PRIVATE Fission::ui Qt6::Test)
    fission_set_warnings(fission_gui_smoke)
endif()
