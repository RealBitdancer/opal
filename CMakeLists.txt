# Copyright (c) 2026 Bitdancer (github.com/RealBitdancer).
# SPDX-License-Identifier: MIT

cmake_minimum_required(VERSION 3.23)

cmake_policy(SET CMP0091 NEW)
if(NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

# Keep in lockstep with OPAL_VERSION_* in include/opal/opal.h
project(opal VERSION 4.0.0 LANGUAGES C)

get_property(opalMultiConfig GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(PROJECT_IS_TOP_LEVEL)
    set_property(GLOBAL PROPERTY USE_FOLDERS ON)
    if(opalMultiConfig)
        set(CMAKE_CONFIGURATION_TYPES "Debug;Release" CACHE STRING "Limited configurations" FORCE)
    endif()
endif()

function(opal_strict_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 $<$<BOOL:${OPAL_WARNINGS_AS_ERRORS}>:/WX>)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic $<$<BOOL:${OPAL_WARNINGS_AS_ERRORS}>:-Werror>)
    endif()
endfunction()

option(OPAL_BUILD_EXAMPLES "Build opal examples" ${PROJECT_IS_TOP_LEVEL})
option(OPAL_INSTALL "Generate opal install rules" ${PROJECT_IS_TOP_LEVEL})
option(OPAL_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
if(PROJECT_IS_TOP_LEVEL)
    message(STATUS "OPAL_BUILD_EXAMPLES is set to: ${OPAL_BUILD_EXAMPLES}")
endif()

add_subdirectory(src)
if(OPAL_BUILD_EXAMPLES)
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Emscripten")
        include(CheckIPOSupported)
        check_ipo_supported(RESULT opalIpoOk)
        if(opalIpoOk)
            set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
        endif()
    endif()

    # Ninja has no jobserver, so GCC -flto=auto warns unless Release uses one LTO partition.
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        add_link_options($<$<CONFIG:Release>:-flto-partition=none>)
    endif()

    set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT opal_player)
    add_subdirectory(examples)
endif()
