# The 3D view of a part: OCCT behind a small interface, no Qt. Needs MSVC, like the solver. On its own:
#   cmake -S PartViewer -B <folder> -G "Visual Studio 17 2022" -A x64, build with --config Release, ctest -C Release
cmake_minimum_required(VERSION 3.21)
project(FEM3DPartViewer VERSION 1.0 LANGUAGES CXX)

# OCCT comes from vcpkg.json; install_occt.bat puts it here. Release only: do not build this module as Debug.
set(FEM3D_VCPKG "${CMAKE_CURRENT_SOURCE_DIR}/../FEM3D-build/vcpkg_installed/x64-windows-release" CACHE PATH "Installed vcpkg packages")
list(APPEND CMAKE_PREFIX_PATH "${FEM3D_VCPKG}")
find_package(OpenCASCADE 8.0.1 EXACT CONFIG REQUIRED)     # as in vcpkg.json

add_library(fem3d_partviewer STATIC src/part_viewer.cpp src/surface_mesh.cpp)
add_library(FEM3D::PartViewer ALIAS fem3d_partviewer)
target_compile_features(fem3d_partviewer PUBLIC cxx_std_17)
target_include_directories(fem3d_partviewer PUBLIC include)
target_include_directories(fem3d_partviewer SYSTEM PRIVATE "${OpenCASCADE_INCLUDE_DIR}")
target_link_libraries(fem3d_partviewer PRIVATE TKOpenGl TKV3d TKService TKBRep TKTopAlgo TKG3d TKMath TKernel opengl32 gdi32 user32)
target_compile_options(fem3d_partviewer PRIVATE /W4 /utf-8 /wd4996)
set_target_properties(fem3d_partviewer PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

option(FEM3D_PARTVIEWER_TESTS "Build the tests of the part viewer" ON)
if(FEM3D_PARTVIEWER_TESTS)
    enable_testing()
    add_executable(partviewer_tests tests/test_part_viewer.cpp)
    target_include_directories(partviewer_tests SYSTEM PRIVATE "${OpenCASCADE_INCLUDE_DIR}")
    target_link_libraries(partviewer_tests PRIVATE fem3d_partviewer TKBO TKPrim TKBRep TKG3d TKMath TKernel opengl32 gdi32 user32)
    target_compile_options(partviewer_tests PRIVATE /utf-8 /wd4996)
    set_target_properties(partviewer_tests PROPERTIES AUTOMOC OFF)
    add_test(NAME partviewer COMMAND partviewer_tests)
    set_tests_properties(partviewer PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${FEM3D_VCPKG}/bin")
endif()

# partviewer.dll and everything it needs, in one folder, for a GUI built with another compiler (see bridge/partviewer_c.h).
option(FEM3D_PARTVIEWER_BRIDGE "Build partviewer.dll" ON)
if(FEM3D_PARTVIEWER_BRIDGE)
    add_library(partviewer SHARED bridge/partviewer_c.cpp)
    target_compile_definitions(partviewer PRIVATE PARTVIEWER_BUILD)
    target_link_libraries(partviewer PRIVATE fem3d_partviewer)
    set_target_properties(partviewer PROPERTIES AUTOMOC OFF RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bridge/$<0:>"
                          ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bridge/$<0:>")
    file(GLOB fonts "${FEM3D_VCPKG}/bin/*.dll")            # used by OCCT's own DLLs
    list(FILTER fonts EXCLUDE REGEX "/TK[^/]*$")
    add_custom_command(TARGET partviewer POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:partviewer> ${fonts} "${CMAKE_CURRENT_BINARY_DIR}/bridge"
        COMMAND_EXPAND_LISTS)
endif()
