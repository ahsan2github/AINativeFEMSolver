# The Qt application. Everything that is not Qt lives in ../AppCore and ../ThermalSolver.
cmake_minimum_required(VERSION 3.21)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/vcpkg.cmake")
project(FEM3DWorkbench VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Quick QuickControls2 Network OpenGL)
qt_standard_project_setup(REQUIRES 6.8)

enable_testing()
add_subdirectory(../AppCore "${CMAKE_CURRENT_BINARY_DIR}/AppCore")
# The 3D view. OCCT is built with MSVC. A GUI built with MSVC links it directly; for Qt's MinGW it is a DLL with a C
# interface, which build_gui.bat builds first.
if(MSVC)
    set(FEM3D_PARTVIEWER_BRIDGE OFF CACHE BOOL "")
    add_subdirectory(../PartViewer "${CMAKE_CURRENT_BINARY_DIR}/PartViewer")
else()
    set(bridge "${CMAKE_CURRENT_SOURCE_DIR}/../FEM3D-build/partviewer/bridge")
    if(NOT EXISTS "${bridge}/partviewer.lib")
        message(FATAL_ERROR "partviewer.dll is missing: run build_gui.bat, which builds it")
    endif()
    add_library(fem3d_partviewer STATIC ../PartViewer/bridge/part_viewer_client.cpp)
    add_library(FEM3D::PartViewer ALIAS fem3d_partviewer)
    target_include_directories(fem3d_partviewer PUBLIC ../PartViewer/include)
    target_link_libraries(fem3d_partviewer PUBLIC "${bridge}/partviewer.lib")
    add_custom_target(partviewer_dlls ALL COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${bridge}" "${CMAKE_CURRENT_BINARY_DIR}")
endif()
add_subdirectory(qml)

qt_add_executable(femi3d_workbench
    src/main.cpp
    icons/femi3d.rc
    src/platform/debuglog.h
    src/platform/debuglog.cpp
    src/platform/qtplatform.h
    src/platform/qtplatform.cpp
)
set_target_properties(femi3d_workbench PROPERTIES WIN32_EXECUTABLE TRUE MACOSX_BUNDLE TRUE)
target_include_directories(femi3d_workbench PRIVATE src)
target_link_libraries(femi3d_workbench PRIVATE
    FEM3D::AppCore fem3d_ui fem3d_uiplugin Qt6::Quick Qt6::QuickControls2 Qt6::Network)

option(FEM3D_GUI_TESTS "Build the end-to-end test of the window" ON)
if(FEM3D_GUI_TESTS)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(tst_workbench tests/tst_workbench.cpp src/platform/debuglog.h src/platform/debuglog.cpp src/platform/qtplatform.h src/platform/qtplatform.cpp)
    target_include_directories(tst_workbench PRIVATE src)
    target_link_libraries(tst_workbench PRIVATE
        FEM3D::AppCore fem3d_ui fem3d_uiplugin Qt6::Quick Qt6::QuickControls2 Qt6::Network Qt6::Test)
    add_test(NAME workbench COMMAND tst_workbench)
    set_tests_properties(workbench PROPERTIES TIMEOUT 1000)
endif()

# Put the DLLs, plugins and QML modules next to the programs, so that they start with a double click.
if(MSVC)
    set(programs $<TARGET_FILE:femi3d_workbench>)
    if(FEM3D_GUI_TESTS)
        list(APPEND programs $<TARGET_FILE:tst_workbench>)
    endif()
    file(GLOB occt_needs "${FEM3D_PACKAGES}/bin/*.dll")        # used by OCCT's own DLLs
    list(FILTER occt_needs EXCLUDE REGEX "/TK[^/]*$")
    set(stamp "${CMAKE_CURRENT_BINARY_DIR}/deployed_$<CONFIG>.stamp")
    set(folder $<TARGET_FILE_DIR:femi3d_workbench>)          # Visual Studio has one folder per configuration
    add_custom_command(OUTPUT "${stamp}"
        COMMAND Qt6::windeployqt --release --no-translations --no-compiler-runtime
                --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/qml" --dir "${folder}" ${programs}
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:femi3d_workbench> ${occt_needs} "${folder}"
        COMMAND "${CMAKE_COMMAND}" -E touch "${stamp}"
        DEPENDS ${programs}
        COMMAND_EXPAND_LISTS VERBATIM)
    add_custom_target(deploy ALL DEPENDS "${stamp}")
endif()
