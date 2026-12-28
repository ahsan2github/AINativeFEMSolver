# How vcpkg builds the libraries in vcpkg.json: DLLs, Release only (a Debug OCCT would double build time and size), and
# with the compiler of Visual Studio 2022. Without the last line vcpkg takes the newest Visual Studio on the computer.
set(VCPKG_TARGET_ARCHITECTURE x64)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE dynamic)
set(VCPKG_BUILD_TYPE release)
set(VCPKG_PLATFORM_TOOLSET v143)
