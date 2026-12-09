cmake_minimum_required(VERSION 3.16.3)

get_filename_component(HACTAR_FIRMWARE_DIR "${CMAKE_CURRENT_SOURCE_DIR}" DIRECTORY)

list(PREPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(CPM)

add_compile_options(-Wno-error=format -Wno-error=pessimizing-move)
set(CMAKE_CXX_STANDARD 20)

option(USE_LEGACY_LIBQUICR "Build against the legacy libquicr API" OFF)

set(USE_MBEDTLS ON)

set (CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

include_directories(${CMAKE_CURRENT_SOURCE_DIR}/include)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(net)
