# Collect all implementation files (main.cpp is the executable entry point and
# bindings.cpp is the Python module; both are excluded from the library).
file(GLOB_RECURSE FEM3D_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cc"
)
list(REMOVE_ITEM FEM3D_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/bindings.cpp"
)

# Collect all headers so they are listed (and grouped) in Visual Studio projects.
file(GLOB_RECURSE FEM3D_HEADERS CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/include/*.h"
    "${PROJECT_SOURCE_DIR}/include/*.hpp"
    "${PROJECT_SOURCE_DIR}/include/*.hh"
)

# Skeleton phase: with no implementation files yet, expose fem3d as an
# interface library. Once a .cpp is added, this becomes a real static library.
if(FEM3D_SOURCES)
    add_library(fem3d STATIC ${FEM3D_SOURCES} ${FEM3D_HEADERS})
    set_target_properties(fem3d PROPERTIES POSITION_INDEPENDENT_CODE ON)  # linkable into the Python module
    set(FEM3D_SCOPE PUBLIC)
else()
    add_library(fem3d INTERFACE)
    target_sources(fem3d INTERFACE ${FEM3D_HEADERS})
    set(FEM3D_SCOPE INTERFACE)
endif()

# Organize headers and sources into separate Visual Studio filter folders so
# both are visible in the generated solution.
source_group(TREE "${PROJECT_SOURCE_DIR}/include" PREFIX "Header Files" FILES ${FEM3D_HEADERS})
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" PREFIX "Source Files" FILES ${FEM3D_SOURCES})

target_include_directories(fem3d ${FEM3D_SCOPE}
    "${PROJECT_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(fem3d ${FEM3D_SCOPE} Eigen3::Eigen)

# nlohmann/json (header-only, vendored) reads the material library; only material_library.cpp uses it.
if(FEM3D_SOURCES)
    target_include_directories(fem3d PRIVATE "${PROJECT_SOURCE_DIR}/thirdparty")
endif()

if(TARGET fem3d_mkl AND FEM3D_SOURCES)
    target_link_libraries(fem3d PRIVATE fem3d_mkl)
endif()

# Python module (import pyfem3d), built when pybind11 is vendored and bindings.cpp exists.
if(TARGET pybind11::module AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/bindings.cpp")
    pybind11_add_module(pyfem3d bindings.cpp)
    target_link_libraries(pyfem3d PRIVATE fem3d)
    fem3d_copy_runtime(pyfem3d)
endif()
