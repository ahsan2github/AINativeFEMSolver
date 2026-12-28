cmake_minimum_required(VERSION 3.20)
include("${CMAKE_CURRENT_LIST_DIR}/../cmake/vcpkg.cmake")
project(FEM3DThermalSolver VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ---------------------------------------------------------------------------
# Dependencies: from vcpkg.json in the project root, except pybind11 (thirdparty/)
# ---------------------------------------------------------------------------

find_package(Eigen3 CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(GTest CONFIG REQUIRED)

# GoogleTest is a Release library, so Debug builds need the Release C++ runtime too. It has no debug iterators;
# the hardened standard library checks indices in Debug instead.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
    add_compile_definitions($<$<CONFIG:Debug>:_MSVC_STL_HARDENING=1>)
endif()

# pybind11 is vendored, because the vcpkg package brings its own Python. It is optional: the Python module is built only when pybind11 is vendored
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
    if(WIN32)       # gtest.dll; also before gtest_discover_tests, which runs the program
        add_custom_command(TARGET fem3d_tests POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different $<TARGET_RUNTIME_DLLS:fem3d_tests> $<TARGET_FILE_DIR:fem3d_tests>
            COMMAND_EXPAND_LISTS)
    endif()
    gtest_discover_tests(fem3d_tests)
endif()
