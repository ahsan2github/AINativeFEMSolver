# Intel MKL for the PARDISO solver. Optional: without it FEMi3D builds with the Eigen solvers only.
#   pip install mkl-static          (also installs the headers and the OpenMP runtime)
# or an Intel oneAPI installation (MKLROOT, or its standard folder on Windows), or -DFEM3D_MKL_ROOT=<folder with include/ and lib/>.
# MKL is linked statically, so only the small OpenMP runtime is needed next to the programs on Windows.
#
# Defines the target fem3d_mkl if MKL was found, and fem3d_copy_runtime(<target>).
option(FEM3D_USE_MKL "Build the PARDISO solver if Intel MKL is found" ON)
set(FEM3D_MKL_ROOT "" CACHE PATH "MKL folder with include/ and lib/ (empty: search)")

if(FEM3D_USE_MKL)
    set(FEM3D_MKL_HINTS "${FEM3D_MKL_ROOT}" "$ENV{MKLROOT}")
    if(Python_Interpreter_FOUND)
        execute_process(COMMAND "${Python_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/find_mkl.py"
            OUTPUT_VARIABLE FEM3D_MKL_PIP OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        list(APPEND FEM3D_MKL_HINTS "${FEM3D_MKL_PIP}")
    endif()
    # oneAPI keeps the OpenMP runtime with the compiler. It sets MKLROOT only in its own command prompt.
    if(DEFINED ENV{MKLROOT})
        list(APPEND FEM3D_MKL_HINTS "$ENV{MKLROOT}/../../compiler/latest")
    endif()
    if(WIN32)
        set(program_files "ProgramFiles(x86)")
        set(oneapi "$ENV{${program_files}}/Intel/oneAPI")
        list(APPEND FEM3D_MKL_HINTS "${oneapi}/mkl/latest" "${oneapi}/compiler/latest")
    endif()
    list(REMOVE_ITEM FEM3D_MKL_HINTS "")

    set(CMAKE_FIND_LIBRARY_SUFFIXES_SAVED ${CMAKE_FIND_LIBRARY_SUFFIXES})
    set(CMAKE_FIND_LIBRARY_SUFFIXES "${CMAKE_STATIC_LIBRARY_SUFFIX}")
    find_path(MKL_INCLUDE mkl_pardiso.h HINTS ${FEM3D_MKL_HINTS} PATH_SUFFIXES include NO_DEFAULT_PATH)
    foreach(lib intel_lp64 intel_thread core)
        find_library(MKL_${lib} NAMES mkl_${lib} HINTS ${FEM3D_MKL_HINTS} PATH_SUFFIXES lib lib/intel64 NO_DEFAULT_PATH)
    endforeach()
    set(CMAKE_FIND_LIBRARY_SUFFIXES ${CMAKE_FIND_LIBRARY_SUFFIXES_SAVED})
    find_library(MKL_openmp NAMES libiomp5md iomp5 HINTS ${FEM3D_MKL_HINTS} PATH_SUFFIXES lib NO_DEFAULT_PATH)
    set(MKL_PARTS MKL_INCLUDE MKL_intel_lp64 MKL_intel_thread MKL_core MKL_openmp)
    if(WIN32)
        find_file(MKL_openmp_dll libiomp5md.dll HINTS ${FEM3D_MKL_HINTS} PATH_SUFFIXES bin NO_DEFAULT_PATH)
        list(APPEND MKL_PARTS MKL_openmp_dll)
    endif()

    set(FEM3D_MKL_MISSING "")
    foreach(part ${MKL_PARTS})
        if(NOT ${part})
            list(APPEND FEM3D_MKL_MISSING ${part})
        endif()
    endforeach()
    if(FEM3D_MKL_MISSING)
        message(STATUS "PARDISO: not built (missing: ${FEM3D_MKL_MISSING}). Install MKL with: pip install mkl-static")
    else()
        message(STATUS "PARDISO: MKL in ${MKL_INCLUDE}")
        add_library(fem3d_mkl INTERFACE)
        target_include_directories(fem3d_mkl SYSTEM INTERFACE "${MKL_INCLUDE}")
        target_compile_definitions(fem3d_mkl INTERFACE FEM3D_HAS_MKL)
        if(MSVC)
            target_link_libraries(fem3d_mkl INTERFACE "${MKL_intel_lp64}" "${MKL_intel_thread}" "${MKL_core}" "${MKL_openmp}")
        else()   # the three static libraries refer to each other
            target_link_libraries(fem3d_mkl INTERFACE -Wl,--start-group "${MKL_intel_lp64}" "${MKL_intel_thread}"
                "${MKL_core}" -Wl,--end-group "${MKL_openmp}" pthread m dl)
        endif()
    endif()
endif()

# Puts the OpenMP runtime next to a program or module. Call it before gtest_discover_tests, which runs the program.
function(fem3d_copy_runtime target)
    if(WIN32 AND TARGET fem3d_mkl)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${MKL_openmp_dll}" "$<TARGET_FILE_DIR:${target}>")
    endif()
endfunction()
