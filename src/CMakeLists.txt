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

# Skeleton phase: with no implementation files yet, expose fem3d as an
# interface library. Once a .cpp is added, this becomes a real static library.
if(FEM3D_SOURCES)
    add_library(fem3d STATIC ${FEM3D_SOURCES})
    set_target_properties(fem3d PROPERTIES POSITION_INDEPENDENT_CODE ON)  # linkable into the Python module
    set(FEM3D_SCOPE PUBLIC)
else()
    add_library(fem3d INTERFACE)
    set(FEM3D_SCOPE INTERFACE)
endif()

target_include_directories(fem3d ${FEM3D_SCOPE}
    "${CMAKE_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(fem3d ${FEM3D_SCOPE} Eigen3::Eigen)

# Python module (import pyfem3d), built when pybind11 is vendored and bindings.cpp exists.
if(TARGET pybind11::module AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/bindings.cpp")
    pybind11_add_module(pyfem3d bindings.cpp)
    target_link_libraries(pyfem3d PRIVATE fem3d)
endif()
