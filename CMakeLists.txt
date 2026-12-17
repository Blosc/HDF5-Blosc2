cmake_minimum_required(VERSION 3.24...3.31)
project(blosc2_hdf5 LANGUAGES C)
include(GNUInstallDirs)

# options
# BUILD_TESTS is only defined and used when this is the top-level project; in
# a subproject that name belongs to the parent project.
if(PROJECT_IS_TOP_LEVEL)
    option(BUILD_TESTS
        "Build test programs form the blosc2 filter" ON)
endif()

option(BUILD_PLUGIN
    "Build dynamically loadable plugin for HDF5 version > 1.8.11" ON)
option(BLOSC2_HDF5_INSTALL
    "Install the blosc2 filter library, header and plugin" ${PROJECT_IS_TOP_LEVEL})

if(BUILD_PLUGIN)
    set(PLUGIN_INSTALL_PATH "/usr/local/hdf5/lib/plugin" CACHE PATH
      "Where to install the dynamic HDF5-plugin")
endif()

# dependencies: HDF5
# FindHDF5 first looks for HDF5's own hdf5-config.cmake, which can be pointed
# to with HDF5_DIR or HDF5_ROOT, and defines HDF5::HDF5 in all cases.
if(NOT TARGET HDF5::HDF5)
    find_package(HDF5 REQUIRED COMPONENTS C)
endif()

# dependencies: C-Blosc2
# Use a target the parent project already defines, or else an installed
# C-Blosc2 (Blosc2Config.cmake), or else download it.
function(blosc2_hdf5_select_blosc2_target out_var)
    foreach(_target Blosc2::blosc2 Blosc2::blosc2_shared Blosc2::blosc2_static)
        if(TARGET ${_target})
            set(${out_var} ${_target} PARENT_SCOPE)
            return()
        endif()
    endforeach()
    set(${out_var} "" PARENT_SCOPE)
endfunction()

function(blosc2_hdf5_get_blosc2)
    include(FetchContent)
    # These only apply when C-Blosc2 is downloaded. They are normal variables,
    # local to this function, so that they do not overwrite cache entries of
    # the same name in a parent project. C-Blosc2 is built as a static
    # library, so that the installed plugin does not depend on a C-Blosc2
    # shared library that is not installed. BUILD_PLUGINS stays ON: files
    # written with C-Blosc2's plugin filters and codecs must stay readable.
    set(BUILD_SHARED OFF)
    set(BUILD_STATIC ON)
    set(BUILD_PLUGINS ON)
    set(BUILD_TESTS OFF)
    set(BUILD_FUZZERS OFF)
    set(BUILD_BENCHMARKS OFF)
    set(BUILD_EXAMPLES OFF)
    FetchContent_Declare(Blosc2
        GIT_REPOSITORY https://github.com/Blosc/c-blosc2.git
        GIT_TAG v3.9.2
        GIT_SHALLOW TRUE
        FIND_PACKAGE_ARGS CONFIG
    )
    FetchContent_MakeAvailable(Blosc2)
endfunction()

blosc2_hdf5_select_blosc2_target(BLOSC2_HDF5_BLOSC2_TARGET)
if(NOT BLOSC2_HDF5_BLOSC2_TARGET)
    blosc2_hdf5_get_blosc2()
    blosc2_hdf5_select_blosc2_target(BLOSC2_HDF5_BLOSC2_TARGET)
endif()
if(NOT BLOSC2_HDF5_BLOSC2_TARGET)
    message(FATAL_ERROR "C-Blosc2 did not provide a Blosc2::blosc2, "
        "Blosc2::blosc2_shared or Blosc2::blosc2_static target.")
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
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(blosc2_filter_shared
    PUBLIC ${BLOSC2_HDF5_BLOSC2_TARGET}
    PRIVATE HDF5::HDF5)

if(BUILD_PLUGIN)
    add_library(blosc2_plugin_shared SHARED ${PLUGIN_SOURCES})
    add_library(blosc2_hdf5::plugin ALIAS blosc2_plugin_shared)
    set_target_properties(
      blosc2_plugin_shared PROPERTIES OUTPUT_NAME H5Zblosc2)
    target_include_directories(blosc2_plugin_shared PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(blosc2_plugin_shared PRIVATE ${BLOSC2_HDF5_BLOSC2_TARGET} HDF5::HDF5)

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
if(PROJECT_IS_TOP_LEVEL AND BUILD_TESTS)
    enable_testing()
    set(CMAKE_THREAD_PREFER_PTHREAD TRUE)
    find_package(Threads REQUIRED)
    add_executable(example executables/example.c)
    target_link_libraries(example PRIVATE blosc2_filter_shared HDF5::HDF5 Threads::Threads)
    add_test(NAME test_hdf5_filter COMMAND example)
endif()
