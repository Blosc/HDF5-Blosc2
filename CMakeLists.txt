cmake_minimum_required(VERSION 3.16...3.31)
project(blosc2_hdf5 LANGUAGES C)
include(GNUInstallDirs)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(BLOSC2_HDF5_IS_TOP_LEVEL ON)
else()
    set(BLOSC2_HDF5_IS_TOP_LEVEL OFF)
endif()

# options
# BUILD_TESTS and BUILD_PLUGIN are the previous names of these options. They
# are still honored as defaults when this is the top-level project; in a
# subproject they would belong to the parent project.
if(BLOSC2_HDF5_IS_TOP_LEVEL AND DEFINED BUILD_TESTS)
    set(_blosc2_hdf5_tests_default ${BUILD_TESTS})
else()
    set(_blosc2_hdf5_tests_default ${BLOSC2_HDF5_IS_TOP_LEVEL})
endif()
if(BLOSC2_HDF5_IS_TOP_LEVEL AND DEFINED BUILD_PLUGIN)
    set(_blosc2_hdf5_plugin_default ${BUILD_PLUGIN})
else()
    set(_blosc2_hdf5_plugin_default ON)
endif()

option(BLOSC2_HDF5_BUILD_TESTS
    "Build test programs for the blosc2 filter" ${_blosc2_hdf5_tests_default})
option(BLOSC2_HDF5_BUILD_PLUGIN
    "Build dynamically loadable plugin for HDF5 version > 1.8.11" ${_blosc2_hdf5_plugin_default})
option(BLOSC2_HDF5_FETCH_BLOSC2
    "Download and build C-Blosc2 when it is not already available" ON)
set(BLOSC2_HDF5_BLOSC2_GIT_TAG "main" CACHE STRING
    "C-Blosc2 git tag or branch to download when BLOSC2_HDF5_FETCH_BLOSC2 is ON")
option(BLOSC2_HDF5_INSTALL
    "Install the blosc2 filter library, header and plugin" ${BLOSC2_HDF5_IS_TOP_LEVEL})

if(BLOSC2_HDF5_BUILD_PLUGIN)
    set(PLUGIN_INSTALL_PATH "/usr/local/hdf5/lib/plugin" CACHE PATH
      "Where to install the dynamic HDF5-plugin")
endif()

# dependencies: HDF5
if(NOT HDF5_FOUND)
    if(MSVC)
        # FindHDF5.cmake does not find Windows installations. Try to
        # use an environment variable instead until the official "find"
        # file can be updated for Windows.
        #
        # Note that you have to set this environment variable by hand.
        file(TO_CMAKE_PATH "$ENV{HDF5_DIR}" HDF5_HINT)
        set(HDF5_DIR ${HDF5_HINT} CACHE STRING "Path to HDF5 CMake config directory.")
        find_package(HDF5 REQUIRED HINTS ${HDF5_DIR})
    else()
        find_package(HDF5 REQUIRED COMPONENTS C)
    endif()
endif()

# dependencies: C-Blosc2
# Use, in order: a target the parent project already defines, an installed
# C-Blosc2 found through its Blosc2Config.cmake, or a downloaded copy.
function(blosc2_hdf5_select_blosc2_target out_var)
    foreach(_target Blosc2::blosc2 Blosc2::blosc2_shared Blosc2::blosc2_static)
        if(TARGET ${_target})
            set(${out_var} ${_target} PARENT_SCOPE)
            return()
        endif()
    endforeach()
    set(${out_var} "" PARENT_SCOPE)
endfunction()

function(blosc2_hdf5_fetch_blosc2)
    include(FetchContent)
    # Normal variables, local to this function, so that C-Blosc2's options
    # do not overwrite cache entries of the same name in a parent project.
    # Build C-Blosc2 as a static library, so that the installed plugin does
    # not depend on a C-Blosc2 shared library that is not installed.
    set(BUILD_SHARED OFF)
    set(BUILD_STATIC ON)
    set(BUILD_TESTS OFF)
    set(BUILD_FUZZERS OFF)
    set(BUILD_BENCHMARKS OFF)
    set(BUILD_EXAMPLES OFF)
    set(BUILD_PLUGINS OFF)
    FetchContent_Declare(blosc2
        GIT_REPOSITORY https://github.com/Blosc/c-blosc2.git
        GIT_TAG ${BLOSC2_HDF5_BLOSC2_GIT_TAG}
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(blosc2)
endfunction()

blosc2_hdf5_select_blosc2_target(BLOSC2_HDF5_BLOSC2_TARGET)
if(NOT BLOSC2_HDF5_BLOSC2_TARGET)
    find_package(Blosc2 CONFIG QUIET)
    blosc2_hdf5_select_blosc2_target(BLOSC2_HDF5_BLOSC2_TARGET)
endif()
if(NOT BLOSC2_HDF5_BLOSC2_TARGET AND BLOSC2_HDF5_FETCH_BLOSC2)
    message(STATUS "C-Blosc2 not found, using FetchContent (${BLOSC2_HDF5_BLOSC2_GIT_TAG})")
    blosc2_hdf5_fetch_blosc2()
    blosc2_hdf5_select_blosc2_target(BLOSC2_HDF5_BLOSC2_TARGET)
endif()
if(NOT BLOSC2_HDF5_BLOSC2_TARGET)
    message(FATAL_ERROR "C-Blosc2 was not found. Set Blosc2_DIR to the directory "
        "containing Blosc2Config.cmake, or set BLOSC2_HDF5_FETCH_BLOSC2=ON.")
endif()
message(STATUS "Using C-Blosc2 target ${BLOSC2_HDF5_BLOSC2_TARGET}")

# sources
set(SOURCES src/blosc2_filter.c)
set(PLUGIN_SOURCES src/blosc2_filter.c src/blosc2_plugin.c)

add_library(blosc2_filter_shared SHARED ${SOURCES})
add_library(blosc2_hdf5::filter ALIAS blosc2_filter_shared)
set_target_properties(
  blosc2_filter_shared PROPERTIES OUTPUT_NAME blosc2_filter)
# blosc2_filter.h includes blosc2.h, so C-Blosc2 is a public dependency.
target_include_directories(blosc2_filter_shared
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${HDF5_INCLUDE_DIRS})
target_link_libraries(blosc2_filter_shared
    PUBLIC ${BLOSC2_HDF5_BLOSC2_TARGET}
    PRIVATE ${HDF5_LIBRARIES})

if(BLOSC2_HDF5_BUILD_PLUGIN)
    add_library(blosc2_plugin_shared SHARED ${PLUGIN_SOURCES})
    add_library(blosc2_hdf5::plugin ALIAS blosc2_plugin_shared)
    set_target_properties(
      blosc2_plugin_shared PROPERTIES OUTPUT_NAME H5Zblosc2)
    target_include_directories(blosc2_plugin_shared PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src ${HDF5_INCLUDE_DIRS})
    target_link_libraries(blosc2_plugin_shared PRIVATE ${BLOSC2_HDF5_BLOSC2_TARGET} ${HDF5_LIBRARIES})

    if(BLOSC2_HDF5_INSTALL)
        install(TARGETS blosc2_plugin_shared DESTINATION ${PLUGIN_INSTALL_PATH} COMPONENT HDF5_FILTER_DEV)
    endif()
endif()

# install
if(BLOSC2_HDF5_INSTALL)
    install(FILES src/blosc2_filter.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} COMPONENT HDF5_FILTER_DEV)
    install(TARGETS blosc2_filter_shared
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT HDF5_FILTER_DEV
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT HDF5_FILTER_DEV
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT HDF5_FILTER_DEV)
endif()

# test
if(BLOSC2_HDF5_BUILD_TESTS)
    enable_testing()
    set(CMAKE_THREAD_PREFER_PTHREAD TRUE)
    find_package(Threads REQUIRED)
    add_executable(example executables/example.c)
    target_include_directories(example PRIVATE ${HDF5_INCLUDE_DIRS})
    target_link_libraries(example PRIVATE blosc2_filter_shared ${HDF5_LIBRARIES} Threads::Threads)
    add_test(NAME test_hdf5_filter COMMAND example)
endif()
