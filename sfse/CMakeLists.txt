# STQC (Starfield Texture Quality Control)  Copyright (C) 2026  Alexhcx
#     This program comes with ABSOLUTELY NO WARRANTY; for details type `show w'.
#     This is free software, and you are welcome to redistribute it
#     under certain conditions.

cmake_minimum_required(VERSION 3.26)
cmake_policy(SET CMP0091 NEW)
cmake_policy(SET CMP0141 NEW)
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "Embedded")
# Static MSVC CRT (/MT) eliminates MSVCP140.dll / VCRUNTIME140.dll ABI mismatches on
# Linux/Proton (Wine builtin msvcp140) and Windows PCs without VC++ 2026 Redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/Version.h")
file(STRINGS "src/Version.h" version_line REGEX "DISPLAY *=")
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" STQC_VERSION "${version_line}")
project(STQC VERSION ${STQC_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Local/offline source override, otherwise fetch the exact revisions used for this runtime.
set(STQC_EXTERN_DIR "$ENV{STQC_EXTERN_DIR}" CACHE PATH "Directory containing CommonLibSF and spdlog")
if(NOT STQC_EXTERN_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/extern/CommonLibSF/include")
    set(STQC_EXTERN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/extern")
endif()
if(STQC_EXTERN_DIR)
    set(COMMONLIBSF_DIR "${STQC_EXTERN_DIR}/CommonLibSF")
    set(SPDLOG_DIR "${STQC_EXTERN_DIR}/spdlog")
else()
    include(FetchContent)
    # Populate only: the static targets below set STQC's CRT, PCH and link options.
    FetchContent_Declare(stqc_commonlib
        GIT_REPOSITORY https://github.com/libxse/commonlibsf.git
        GIT_TAG 883bfa94b54f8be5b5d80e1884482ec789a45230
        GIT_SUBMODULES lib/commonlib-shared
        SOURCE_SUBDIR populate-only)
    FetchContent_Declare(stqc_spdlog
        GIT_REPOSITORY https://github.com/gabime/spdlog.git
        GIT_TAG 6fa36017cfd5731d617e1a934f0e5ea9c4445b13
        SOURCE_SUBDIR populate-only)
    FetchContent_MakeAvailable(stqc_commonlib stqc_spdlog)
    set(COMMONLIBSF_DIR "${stqc_commonlib_SOURCE_DIR}")
    set(SPDLOG_DIR "${stqc_spdlog_SOURCE_DIR}")
endif()
set(COMMONLIB_SHARED_DIR "${COMMONLIBSF_DIR}/lib/commonlib-shared")
if(NOT EXISTS "${COMMONLIB_SHARED_DIR}/src/REX/PCH.h" OR NOT EXISTS "${SPDLOG_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "Check STQC_EXTERN_DIR and initialize the CommonLibSF submodule lib/commonlib-shared.")
endif()

# ---------------------------------------------------------------------------
# 1. spdlog (vendored static build with std::format + wchar support)
# ---------------------------------------------------------------------------
set(SPDLOG_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
set(SPDLOG_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SPDLOG_USE_STD_FORMAT ON CACHE BOOL "" FORCE)
set(SPDLOG_WCHAR_SUPPORT ON CACHE BOOL "" FORCE)
set(SPDLOG_WCHAR_FILENAMES OFF CACHE BOOL "" FORCE)
set(SPDLOG_INSTALL OFF CACHE BOOL "" FORCE)

add_subdirectory("${SPDLOG_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/extern_spdlog" EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------------------
# 2. commonlib-shared
# ---------------------------------------------------------------------------
file(GLOB_RECURSE COMMONLIB_SHARED_SOURCES CONFIGURE_DEPENDS
    "${COMMONLIB_SHARED_DIR}/src/*.cpp"
)

add_library(commonlib-shared STATIC ${COMMONLIB_SHARED_SOURCES})
target_include_directories(commonlib-shared PUBLIC
    "${COMMONLIB_SHARED_DIR}/include"
)
target_link_libraries(commonlib-shared PUBLIC
    spdlog::spdlog
    advapi32
    bcrypt
    d3d11
    d3dcompiler
    dbghelp
    dxgi
    ole32
    shell32
    user32
    version
    ws2_32
)
target_precompile_headers(commonlib-shared PRIVATE
    "${COMMONLIB_SHARED_DIR}/src/REX/PCH.h"
)
target_compile_definitions(commonlib-shared PUBLIC
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    SPDLOG_USE_STD_FORMAT
    SPDLOG_WCHAR_TO_UTF8_SUPPORT
)
target_compile_options(commonlib-shared PUBLIC
    /utf-8
    /EHsc
    /permissive-
    /bigobj
    /cgthreads8
    /diagnostics:caret
    /external:W0
    /fp:contract
    /fp:except-
    /guard:cf-
    /Zc:enumTypes
    /Zc:preprocessor
    /Zc:templateScope
    /wd4200
    /wd4201
    /wd4324
    /we4715
)

# ---------------------------------------------------------------------------
# 3. CommonLibSF (static library)
# ---------------------------------------------------------------------------
file(GLOB_RECURSE COMMONLIBSF_SOURCES CONFIGURE_DEPENDS
    "${COMMONLIBSF_DIR}/src/*.cpp"
)

add_library(commonlibsf STATIC ${COMMONLIBSF_SOURCES})
target_include_directories(commonlibsf PUBLIC
    "${COMMONLIBSF_DIR}/include"
)
target_link_libraries(commonlibsf PUBLIC
    commonlib-shared
)
target_precompile_headers(commonlibsf PRIVATE
    "${COMMONLIBSF_DIR}/include/SFSE/Impl/PCH.h"
)

# ---------------------------------------------------------------------------
# 4. STQC SFSE Plugin DLL
# ---------------------------------------------------------------------------
set(STQC_SOURCES
    src/Config.cpp
    src/EngineHooks.cpp
    src/HeapTuner.cpp
    src/PapyrusBridge.cpp
    src/Plugin.cpp
    src/TextureController.cpp
)

add_library(STQC SHARED ${STQC_SOURCES})
set_source_files_properties(
    src/HeapTuner.cpp
    PROPERTIES SKIP_PRECOMPILE_HEADERS ON
)
target_include_directories(STQC PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(STQC PRIVATE
    commonlibsf
)
target_precompile_headers(STQC PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/PCH.h"
)
target_compile_options(STQC PRIVATE
    /W4
    /wd4100
)
# Strip unreferenced CommonLibSF/REX wrappers (D3DCOMPILER_47.dll, d3d11.dll, etc.)
# so STQC.dll has minimal Windows/Proton DLL dependencies.
target_link_options(STQC PRIVATE
    /OPT:REF
    /OPT:ICF
)

set_target_properties(STQC PROPERTIES
    PREFIX ""
    OUTPUT_NAME "STQC"
    SUFFIX ".dll"
)

# Stage STQC.dll and default STQC.ini into mods/STQC/build/SFSE/Plugins
set(STQC_STAGE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../build/SFSE/Plugins")
add_custom_target(stage_stqc ALL
    DEPENDS STQC
    COMMAND ${CMAKE_COMMAND} -E make_directory "${STQC_STAGE_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:STQC>" "${STQC_STAGE_DIR}/STQC.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/STQC.ini" "${STQC_STAGE_DIR}/STQC.ini"
    COMMENT "Staging STQC.dll and STQC.ini to ${STQC_STAGE_DIR}"
)

# Opt-in: runs against a disposable INI beside the test executable, without Starfield.
add_executable(stqc_config_test EXCLUDE_FROM_ALL tests/ConfigRoundTrip.cpp src/Config.cpp)
target_include_directories(stqc_config_test PRIVATE src)
target_precompile_headers(stqc_config_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/PCH.h")
target_link_libraries(stqc_config_test PRIVATE commonlibsf)
add_custom_target(check_config
    COMMAND $<TARGET_FILE:stqc_config_test>
    DEPENDS stqc_config_test
    VERBATIM)
