cmake_minimum_required(VERSION 3.20)
project(FEM3DThermalSolver VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# Dependencies (vendored under thirdparty/)
# ---------------------------------------------------------------------------

# googletest has to be compiled, so add its source tree directly.
# (On MSVC, make gtest use the same runtime library as the rest of the project.)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/googletest" EXCLUDE_FROM_ALL)

# Eigen is header-only: expose it as an imported interface target instead of
# processing its full CMake project.
add_library(Eigen3::Eigen INTERFACE IMPORTED)
set_target_properties(Eigen3::Eigen PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/eigen"
)

# pybind11 is optional: the Python module is built only when pybind11 is vendored
# and a Python installation with development files is found.
find_package(Python COMPONENTS Interpreter Development.Module)
if(Python_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/pybind11/CMakeLists.txt")
    add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/pybind11")
endif()

include(cmake/mkl.cmake)   # optional: Intel MKL for the PARDISO solver

# ---------------------------------------------------------------------------
# Library (+ Python module once src/bindings.cpp exists)
# ---------------------------------------------------------------------------
add_subdirectory(src)

# ---------------------------------------------------------------------------
# Main executable (created automatically once src/main.cpp exists)
# ---------------------------------------------------------------------------
file(GLOB FEM3D_MAIN_SOURCE CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cc"
)
if(FEM3D_MAIN_SOURCE)
    add_executable(fem3d_exe ${FEM3D_MAIN_SOURCE})
    source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/src" PREFIX "Source Files" FILES ${FEM3D_MAIN_SOURCE})
    target_link_libraries(fem3d_exe PRIVATE fem3d)
    fem3d_copy_runtime(fem3d_exe)
endif()

# ---------------------------------------------------------------------------
# Tests (created automatically once tests/*.cpp exists)
# ---------------------------------------------------------------------------
enable_testing()
include(GoogleTest)

file(GLOB_RECURSE FEM3D_TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cc"
)
file(GLOB_RECURSE FEM3D_TEST_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.hpp"
)
if(FEM3D_TEST_SOURCES)
    add_executable(fem3d_tests ${FEM3D_TEST_SOURCES} ${FEM3D_TEST_HEADERS})
    source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/tests" PREFIX "Header Files" FILES ${FEM3D_TEST_HEADERS})
    source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}/tests" PREFIX "Source Files" FILES ${FEM3D_TEST_SOURCES})
    target_link_libraries(fem3d_tests PRIVATE
        fem3d
        GTest::gtest_main
    )
    fem3d_copy_runtime(fem3d_tests)
    gtest_discover_tests(fem3d_tests)
endif()
