cmake_minimum_required(VERSION 3.26)
cmake_policy(SET CMP0091 NEW)
cmake_policy(SET CMP0141 NEW)
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "Embedded")
# Static MSVC CRT (/MT) eliminates MSVCP140.dll / VCRUNTIME140.dll ABI mismatches on
# Linux/Proton (Wine builtin msvcp140) and Windows PCs without VC++ 2026 Redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(STQC VERSION 3.1.2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Locate shared extern libraries (prefer local extern/, fallback to sibling SWMM/sfse/extern/)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/extern/CommonLibSF/include")
    set(STQC_EXTERN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/extern")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../SWMM/sfse/extern/CommonLibSF/include")
    get_filename_component(STQC_EXTERN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../SWMM/sfse/extern" ABSOLUTE)
else()
    message(FATAL_ERROR "CommonLibSF / spdlog not found in extern/ or ../../SWMM/sfse/extern/")
endif()

message(STATUS "STQC using extern directory: ${STQC_EXTERN_DIR}")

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

add_subdirectory("${STQC_EXTERN_DIR}/spdlog" "${CMAKE_CURRENT_BINARY_DIR}/extern_spdlog" EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------------------
# 2. commonlib-shared
# ---------------------------------------------------------------------------
set(COMMONLIB_SHARED_DIR "${STQC_EXTERN_DIR}/CommonLibSF/lib/commonlib-shared")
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
set(COMMONLIBSF_DIR "${STQC_EXTERN_DIR}/CommonLibSF")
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
    src/PapyrusBridge.cpp
    src/Plugin.cpp
    src/TextureController.cpp
)

add_library(STQC SHARED ${STQC_SOURCES})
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
add_custom_command(TARGET STQC POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${STQC_STAGE_DIR}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:STQC>" "${STQC_STAGE_DIR}/STQC.dll"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/STQC.ini" "${STQC_STAGE_DIR}/STQC.ini"
    COMMENT "Staging STQC.dll and STQC.ini to ${STQC_STAGE_DIR}"
)
