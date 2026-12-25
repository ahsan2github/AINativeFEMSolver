# The application core: plain C++17, no Qt. It can be built and tested on its own:
#   cmake -S AppCore -B build && cmake --build build && ctest --test-dir build
cmake_minimum_required(VERSION 3.21)
project(FEM3DAppCore VERSION 1.0 LANGUAGES CXX)

# nlohmann/json is vendored with the solver. This is the only thing the core shares with that folder.
set(FEM3D_JSON_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../ThermalSolver/thirdparty" CACHE PATH "Folder that contains nlohmann/json.hpp")

add_library(fem3d_appcore STATIC
    src/agent.cpp
    src/chat_client.cpp
    src/commands.cpp
    src/form.cpp
    src/llama_server.cpp
    src/mcp_client.cpp
    src/solver_service.cpp
)
add_library(FEM3D::AppCore ALIAS fem3d_appcore)
target_compile_features(fem3d_appcore PUBLIC cxx_std_17)
target_include_directories(fem3d_appcore PUBLIC include)
target_include_directories(fem3d_appcore SYSTEM PUBLIC "${FEM3D_JSON_INCLUDE}")
# The core must not become a Qt library by accident when a Qt project adds it.
set_target_properties(fem3d_appcore PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(fem3d_appcore PRIVATE /W4 /utf-8)
else()
    target_compile_options(fem3d_appcore PRIVATE -Wall -Wextra)
endif()

option(FEM3D_APPCORE_TESTS "Build the tests of the application core" ON)
if(FEM3D_APPCORE_TESTS)
    enable_testing()
    add_executable(appcore_tests tests/test_appcore.cpp)
    target_link_libraries(appcore_tests PRIVATE fem3d_appcore)
    set_target_properties(appcore_tests PROPERTIES AUTOMOC OFF)
    target_compile_definitions(appcore_tests PRIVATE
        FEM3D_API_JSON="${CMAKE_CURRENT_SOURCE_DIR}/../ThermalSolver/schemas/api.json")
    add_test(NAME appcore COMMAND appcore_tests)
endif()

# Architecture check: fails if a dependency points the wrong way.
enable_testing()
add_test(NAME layering COMMAND "${CMAKE_COMMAND}" -DROOT=${CMAKE_CURRENT_SOURCE_DIR}/.. -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_layering.cmake")
