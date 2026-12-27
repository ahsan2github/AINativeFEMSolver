# Everything in one Visual Studio solution, FEM3D-build/FEM3D.sln:
#   cmake -S . -B FEM3D-build -G "Visual Studio 17 2022" -A x64 -DPython_EXECUTABLE=<python.exe>
# Each part still builds on its own from its own folder. QtGui/build_gui.bat does that for the GUI, with Ninja.
cmake_minimum_required(VERSION 3.21)
project(FEM3D VERSION 1.0 LANGUAGES CXX)

if(NOT MSVC)
    message(FATAL_ERROR "The common solution is for MSVC. Configure ThermalSolver or AppCore on their own instead.")
endif()

set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(GLOBAL PROPERTY PREDEFINED_TARGETS_FOLDER "CMake")
set_property(GLOBAL PROPERTY AUTOGEN_TARGETS_FOLDER "QtGui/generated")
set_property(GLOBAL PROPERTY QT_TARGETS_FOLDER "QtGui/generated")
enable_testing()

# Shows targets in a folder of the solution. Targets that do not exist, such as switched off tests, are skipped.
function(fem3d_folder folder)
    foreach(target ${ARGN})
        if(TARGET ${target})
            set_target_properties(${target} PROPERTIES FOLDER "${folder}")
        endif()
    endforeach()
endfunction()

# Python is not compiled. These projects only show the files in Visual Studio.
function(fem3d_python_project target folder)
    file(GLOB_RECURSE files CONFIGURE_DEPENDS ${ARGN})
    add_custom_target(${target} SOURCES ${files})
    source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/${folder}" FILES ${files})
    fem3d_folder(${folder} ${target})
endfunction()

# ---------------------------------------------------------------------------
# Solver
# ---------------------------------------------------------------------------
add_subdirectory(ThermalSolver)
fem3d_folder(ThermalSolver fem3d pyfem3d fem3d_exe fem3d_tests)
fem3d_folder(thirdparty gtest gtest_main gmock gmock_main)
if(TARGET pyfem3d)      # where fem3d_tools.py looks for it
    set_target_properties(pyfem3d PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/src")
endif()
fem3d_python_project(solver_python ThermalSolver
    "${CMAKE_CURRENT_SOURCE_DIR}/ThermalSolver/python/*.py" "${CMAKE_CURRENT_SOURCE_DIR}/ThermalSolver/tests/python/*.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/ThermalSolver/schemas/*.json" "${CMAKE_CURRENT_SOURCE_DIR}/ThermalSolver/materials/*.json")
fem3d_python_project(meshing_python Meshing "${CMAKE_CURRENT_SOURCE_DIR}/Meshing/*.py")

# ---------------------------------------------------------------------------
# GUI, with AppCore and PartViewer. Skipped if Qt or OCCT is not installed.
# ---------------------------------------------------------------------------
option(FEM3D_GUI "Add the workbench (needs Qt and OCCT)" ON)
set(FEM3D_QT "C:/Qt/6.12.1/msvc2022_64" CACHE PATH "Qt kit for MSVC")
set(occt "${CMAKE_CURRENT_SOURCE_DIR}/FEM3D-build/vcpkg_installed/x64-windows-release")
if(FEM3D_GUI AND NOT EXISTS "${FEM3D_QT}/bin/Qt6Core.dll")
    message(WARNING "The GUI is left out: no Qt in ${FEM3D_QT}. Set FEM3D_QT.")
elseif(FEM3D_GUI AND NOT EXISTS "${occt}/share/opencascade")
    message(WARNING "The GUI is left out: OCCT is missing. Run PartViewer/install_occt.bat.")
elseif(FEM3D_GUI)
    list(APPEND CMAKE_PREFIX_PATH "${FEM3D_QT}")
    # OCCT exists only as Release. Debug builds of the GUI parts therefore use the Release runtime and the Release Qt:
    # no optimisation and full debug information, but no mix of two C++ runtimes in one process.
    set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
    set(CMAKE_MAP_IMPORTED_CONFIG_DEBUG Release RelWithDebInfo "")
    add_compile_definitions($<$<CONFIG:Debug>:QT_NO_DEBUG>)
    add_subdirectory(QtGui)

    fem3d_folder(AppCore fem3d_appcore appcore_tests)
    fem3d_folder(PartViewer fem3d_partviewer partviewer_tests)
    fem3d_folder(QtGui fem3d_workbench fem3d_ui fem3d_uiplugin tst_workbench deploy)
    # F5 builds only the started program, not the deploy project that copies the DLLs.
    foreach(target fem3d_workbench tst_workbench partviewer_tests)
        if(TARGET ${target})
            set_target_properties(${target} PROPERTIES VS_DEBUGGER_ENVIRONMENT "PATH=${FEM3D_QT}/bin;${occt}/bin;%PATH%")
        endif()
    endforeach()
    set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT fem3d_workbench)
else()
    set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT fem3d_tests)
endif()
