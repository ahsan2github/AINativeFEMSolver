# The zip that runs on a computer without Qt, Python or Visual Studio:
#   cpack --config FEM3D-build/CPackConfig.cmake -C Release -B FEM3D-build/package
# Layout: bin (workbench, Qt, OCCT), python (private Python with the solver module and Gmsh), ThermalSolver and Meshing (the
# Python files). The workbench finds the other folders next to bin, see findProjectRoot() in AppCore.
if(NOT TARGET pyfem3d OR NOT Python_EXECUTABLE)
    message(WARNING "No zip can be made: the Python module of the solver is not built.")
    return()
endif()

# The C++ runtime of Visual Studio, next to the programs. The C runtime below it is a part of Windows 10 and 11.
set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP ON)
include(InstallRequiredSystemLibraries)
set(runtime ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS})
if(NOT runtime)
    message(WARNING "No zip can be made: the redistributable C++ runtime of Visual Studio was not found.")
    return()
endif()

# Workbench. windeployqt copies the DLLs, plugins and QML modules of Qt.
install(TARGETS fem3d_workbench RUNTIME DESTINATION bin)
file(GLOB occt_needs "${FEM3D_PACKAGES}/bin/*.dll")
list(FILTER occt_needs EXCLUDE REGEX "/(TK|gtest|gmock)[^/]*$")
install(FILES $<TARGET_RUNTIME_DLLS:fem3d_workbench> ${occt_needs} ${runtime} DESTINATION bin)
install(CODE "
    execute_process(COMMAND \"${FEM3D_QT}/bin/windeployqt.exe\" --release --no-translations --no-compiler-runtime
        --qmldir \"${CMAKE_SOURCE_DIR}/QtGui/qml\" \"\${CMAKE_INSTALL_PREFIX}/bin/fem3d_workbench.exe\"
        OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)")

# Solver and mesher
install(DIRECTORY ThermalSolver/python ThermalSolver/schemas ThermalSolver/materials DESTINATION ThermalSolver
        FILES_MATCHING PATTERN "*.py" PATTERN "*.json" PATTERN "__pycache__" EXCLUDE
        PATTERN "run_cases.py" EXCLUDE)      # a command-line program for developers
install(DIRECTORY Meshing/python DESTINATION Meshing FILES_MATCHING PATTERN "*.py" PATTERN "__pycache__" EXCLUDE)
install(CODE "
    execute_process(COMMAND \"${Python_EXECUTABLE}\" \"${CMAKE_SOURCE_DIR}/packaging/make_python.py\"
        \"\${CMAKE_INSTALL_PREFIX}\" COMMAND_ERROR_IS_FATAL ANY)")
install(TARGETS pyfem3d LIBRARY DESTINATION python/Lib/site-packages)
install(FILES ${runtime} DESTINATION python)
if(TARGET fem3d_mkl)                        # MKL itself is inside the solver module
    install(FILES "${MKL_openmp_dll}" DESTINATION python/Lib/site-packages)
endif()

# Licences. make_python.py adds those of Python, Gmsh and the Python packages.
install(FILES packaging/README.txt DESTINATION .)
install(FILES LICENSE DESTINATION licenses RENAME FEM3D.txt)
file(GLOB qt_licences "${FEM3D_QT}/../../Licenses/LICENSE*")
if(NOT qt_licences)
    message(WARNING "The zip will have no licence texts of Qt: none in ${FEM3D_QT}/../../Licenses. Do not give it to others.")
endif()
install(FILES ${qt_licences} DESTINATION licenses/Qt)
foreach(library brotli bzip2 eigen3 freetype libpng nlohmann-json opencascade zlib)
    install(FILES "${FEM3D_PACKAGES}/share/${library}/copyright" DESTINATION licenses RENAME "${library}.txt")
endforeach()
install(FILES ThermalSolver/thirdparty/pybind11/LICENSE DESTINATION licenses RENAME pybind11.txt)
if(TARGET fem3d_mkl)
    file(GLOB mkl_licences "${MKL_INCLUDE}/../share/doc/mkl/licensing/*")
    if(NOT mkl_licences)
        message(WARNING "The zip will have no licence texts of Intel MKL. Do not give it to others.")
    endif()
    install(FILES ${mkl_licences} DESTINATION licenses/IntelMKL)
    install(CODE "message(WARNING \"This zip contains Intel MKL (closed source) and Gmsh (GPL): only for your own use. \"
        \"For a zip without MKL, configure with -DFEM3D_USE_MKL=OFF and build again.\")")
endif()

set(CPACK_GENERATOR ZIP)
set(CPACK_PACKAGE_NAME FEM3D)
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "FEM3D-${PROJECT_VERSION}-win64")       # also the folder in the zip
set(CPACK_SOURCE_GENERATOR "")
include(CPack)
