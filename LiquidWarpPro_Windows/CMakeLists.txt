cmake_minimum_required(VERSION 3.20)
project(LiquidWarpPro_Windows VERSION 1.1.1 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
    message(FATAL_ERROR "LiquidWarpPro_Windows must be compiled on Windows x64.")
endif()

option(OFX_INCLUDE_DIR "OpenFX SDK include path" "")
if(NOT OFX_INCLUDE_DIR)
    message(FATAL_ERROR "Please pass -DOFX_INCLUDE_DIR=path/to/openfx/include")
endif()

set(BUNDLE_ROOT "${CMAKE_BINARY_DIR}/dist/LiquidWarpPro.ofx.bundle")
set(BUNDLE_BIN "${BUNDLE_ROOT}/Contents/Win64")

add_library(LiquidWarpPro MODULE
    src/core/CpuBackend.cpp
    src/d3d11/D3D11Backend.cpp
    src/ofx/EntryWin.cpp
)

target_include_directories(LiquidWarpPro PRIVATE include "${OFX_INCLUDE_DIR}")
target_compile_definitions(LiquidWarpPro PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
if(MSVC)
    target_compile_options(LiquidWarpPro PRIVATE /O2 /fp:fast)
endif()

target_link_libraries(LiquidWarpPro PRIVATE d3d11 d3dcompiler)

set_target_properties(LiquidWarpPro PROPERTIES
    PREFIX ""
    SUFFIX ".ofx"
    OUTPUT_NAME "LiquidWarpPro"
    LIBRARY_OUTPUT_DIRECTORY "${BUNDLE_BIN}"
    RUNTIME_OUTPUT_DIRECTORY "${BUNDLE_BIN}"
)
foreach(CFG RELEASE DEBUG RELWITHDEBINFO MINSIZEREL)
    set_target_properties(LiquidWarpPro PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY_${CFG} "${BUNDLE_BIN}"
        RUNTIME_OUTPUT_DIRECTORY_${CFG} "${BUNDLE_BIN}"
    )
endforeach()

add_custom_command(TARGET LiquidWarpPro POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${BUNDLE_ROOT}/Contents/Resources"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/src/d3d11/LiquidWarp.hlsl" "${BUNDLE_ROOT}/Contents/Resources/LiquidWarp.hlsl"
)
