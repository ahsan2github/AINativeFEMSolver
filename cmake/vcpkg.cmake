# The C++ libraries come from vcpkg.json in the project root. Include this file before project(): CMake then installs what
# is missing. All builds share one folder of installed libraries, FEM3D-build/vcpkg_installed.
# On other systems nothing happens here, and find_package() looks for libraries that are already installed.
if(NOT CMAKE_HOST_WIN32)
    return()
endif()

get_filename_component(FEM3D_PROJECT_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(VCPKG_MANIFEST_DIR "${FEM3D_PROJECT_ROOT}" CACHE PATH "Folder of vcpkg.json")
set(VCPKG_INSTALLED_DIR "${FEM3D_PROJECT_ROOT}/FEM3D-build/vcpkg_installed" CACHE PATH "Installed libraries")
set(VCPKG_OVERLAY_TRIPLETS "${CMAKE_CURRENT_LIST_DIR}/triplets" CACHE STRING "Folder of the project's triplet")
set(VCPKG_TARGET_TRIPLET x64-windows-fem3d CACHE STRING "How the libraries are built")
set(VCPKG_HOST_TRIPLET x64-windows-fem3d CACHE STRING "The same for build tools")
# vcpkg would look for the DLLs of a Debug program in debug/bin, which a Release-only triplet does not have.
# The parts copy the DLLs they need themselves.
set(VCPKG_APPLOCAL_DEPS OFF CACHE BOOL "Let vcpkg copy DLLs next to programs")
set(FEM3D_PACKAGES "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")     # bin, include, lib, share

if(NOT CMAKE_TOOLCHAIN_FILE)
    # Always the vcpkg of Visual Studio 2022: another copy has other scripts and would build everything again.
    file(GLOB vcpkg "$ENV{ProgramFiles}/Microsoft Visual Studio/2022/*/VC/vcpkg/scripts/buildsystems/vcpkg.cmake")
    if(NOT vcpkg)
        message(FATAL_ERROR "vcpkg not found. Add \"vcpkg package manager\" in the Visual Studio 2022 Installer, "
                            "or set CMAKE_TOOLCHAIN_FILE to the vcpkg.cmake of another copy.")
    endif()
    list(GET vcpkg 0 vcpkg)
    set(CMAKE_TOOLCHAIN_FILE "${vcpkg}" CACHE FILEPATH "vcpkg")
endif()
