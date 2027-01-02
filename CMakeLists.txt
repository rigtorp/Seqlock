# SPDX-License-Identifier: MIT
# Copyright Erik Rigtorp <erik@rigtorp.se>

cmake_minimum_required(VERSION 3.21...3.30)

project(
    Seqlock
    VERSION 1.0.0
    HOMEPAGE_URL "https://github.com/rigtorp/Seqlock"
    LANGUAGES CXX
)

include(GNUInstallDirs)

# -----------------------------------------------------------------------------
# Library Target
# -----------------------------------------------------------------------------
add_library(${PROJECT_NAME} INTERFACE)
add_library(${PROJECT_NAME}::${PROJECT_NAME} ALIAS ${PROJECT_NAME})

target_compile_features(${PROJECT_NAME} INTERFACE cxx_std_11)

target_include_directories(
    ${PROJECT_NAME}
    INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

# -----------------------------------------------------------------------------
# Tests & Examples (Top-Level Only)
# -----------------------------------------------------------------------------
if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
endif()

if(PROJECT_IS_TOP_LEVEL AND BUILD_TESTING)
    option(
        ${PROJECT_NAME}_WARNINGS_AS_ERRORS
        "Treat compiler warnings as errors"
        OFF
    )

    add_library(${PROJECT_NAME}_warnings INTERFACE)
    if(MSVC)
        target_compile_options(
            ${PROJECT_NAME}_warnings
            INTERFACE /permissive- /W4 /wd4324
        )
        if(${PROJECT_NAME}_WARNINGS_AS_ERRORS)
            target_compile_options(${PROJECT_NAME}_warnings INTERFACE /WX)
        endif()
    else()
        target_compile_options(
            ${PROJECT_NAME}_warnings
            INTERFACE -Wall -Wextra -Wpedantic
        )
        if(${PROJECT_NAME}_WARNINGS_AS_ERRORS)
            target_compile_options(${PROJECT_NAME}_warnings INTERFACE -Werror)
        endif()
    endif()

    find_package(Threads REQUIRED)

    add_executable(SeqlockExample src/SeqlockExample.cpp)
    target_link_libraries(
        SeqlockExample
        PRIVATE ${PROJECT_NAME} ${PROJECT_NAME}_warnings Threads::Threads
    )

    add_executable(SeqlockTest src/SeqlockTest.cpp)
    target_link_libraries(
        SeqlockTest
        PRIVATE ${PROJECT_NAME} ${PROJECT_NAME}_warnings Threads::Threads
    )

    add_test(NAME SeqlockTest COMMAND SeqlockTest)
endif()

# -----------------------------------------------------------------------------
# Installation & Package Export
# -----------------------------------------------------------------------------
if(PROJECT_IS_TOP_LEVEL)
    include(CMakePackageConfigHelpers)

    export(
        TARGETS ${PROJECT_NAME}
        NAMESPACE ${PROJECT_NAME}::
        FILE "${PROJECT_NAME}Config.cmake"
    )

    write_basic_package_version_file(
        "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake"
        COMPATIBILITY SameMajorVersion
        ARCH_INDEPENDENT
    )

    install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

    install(TARGETS ${PROJECT_NAME} EXPORT ${PROJECT_NAME}Config)

    install(
        EXPORT ${PROJECT_NAME}Config
        NAMESPACE ${PROJECT_NAME}::
        DESTINATION "${CMAKE_INSTALL_DATADIR}/cmake/${PROJECT_NAME}"
    )

    install(
        FILES "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/cmake/${PROJECT_NAME}"
    )
endif()
