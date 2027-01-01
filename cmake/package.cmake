# The zip that runs on a computer without Qt, Python or Visual Studio:
#   cpack --config FEM3D-build/CPackConfig.cmake -C Release -B FEM3D-build/package
# Layout: bin (workbench, Qt, OCCT), python (private Python with the solver module and Netgen), ThermalSolver and Meshing (the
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

# Workbench. windeployqt copies the DLLs, plugins and QML modules of Qt. Not its debugging plugins: one of them needs Qt Quick 3D,
# which is under the GPL. Not its software OpenGL either: nothing would load it.
install(TARGETS femi3d_workbench RUNTIME DESTINATION bin)
file(GLOB occt_needs "${FEM3D_PACKAGES}/bin/*.dll")
list(FILTER occt_needs EXCLUDE REGEX "/(TK|gtest|gmock)[^/]*$")
install(FILES $<TARGET_RUNTIME_DLLS:femi3d_workbench> ${occt_needs} ${runtime} DESTINATION bin)
install(CODE "
    execute_process(COMMAND \"${FEM3D_QT}/bin/windeployqt.exe\" --release --no-translations --no-compiler-runtime
        --no-opengl-sw --skip-plugin-types qmltooling
        --qmldir \"${CMAKE_SOURCE_DIR}/QtGui/qml\" \"\${CMAKE_INSTALL_PREFIX}/bin/femi3d_workbench.exe\"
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

# Licences. make_python.py adds those of Python, Netgen and the Python packages.
install(FILES packaging/README.txt DESTINATION .)
install(FILES LICENSE DESTINATION licenses RENAME FEMi3D.txt)
install(FILES packaging/licenses/nanobind.txt DESTINATION licenses)        # Netgen's package has its DLL, but not its licence
install(DIRECTORY packaging/licenses/Qt DESTINATION licenses)               # from the sources of Qt: aqtinstall brings no texts
foreach(part qtbase qtdeclarative qtsvg)            # lists the third-party code inside of Qt, with its licences
    file(GLOB qt_parts "${FEM3D_QT}/sbom/${part}-*.spdx")
    list(FILTER qt_parts EXCLUDE REGEX "source")
    install(FILES ${qt_parts} DESTINATION licenses/Qt)
endforeach()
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
    # libiomp5md.dll has another licence than MKL
    set(openmp_licences "${MKL_openmp_dll}/../../share/doc/compiler/licensing")
    if(NOT EXISTS "${openmp_licences}/c/LICENSE.rtf")
        message(WARNING "The zip will have no licence text of Intel's OpenMP runtime. Do not give it to others.")
    endif()
    install(FILES "${openmp_licences}/c/LICENSE.rtf" "${openmp_licences}/openmp/third-party-programs.txt"
            DESTINATION licenses/IntelOpenMP OPTIONAL)
endif()

# Last, when all files are there
install(CODE "
    execute_process(COMMAND \"${Python_EXECUTABLE}\" \"${CMAKE_SOURCE_DIR}/packaging/hide_home.py\"
        \"\${CMAKE_INSTALL_PREFIX}\" COMMAND_ERROR_IS_FATAL ANY)")

set(CPACK_GENERATOR ZIP)
set(CPACK_PACKAGE_NAME FEMi3D)
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "FEMi3D-${PROJECT_VERSION}-win64")       # also the folder in the zip
set(CPACK_SOURCE_GENERATOR "")
include(CPack)
