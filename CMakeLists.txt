cmake_minimum_required(VERSION 3.25) # FetchContent SYSTEM
# The only place of the version number; packages are named after it.
project(KUmlDesigner VERSION 0.1.0 LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

option(KUML_BUILD_TESTS "Build the unit tests" ON)
option(KUML_WERROR "Treat warnings in project code as errors" ON)
option(KUML_SANITIZE "Enable address and undefined behaviour sanitizers (GCC/Clang)" OFF)
option(KUML_SDL2_STATIC "Linux: build SDL2 from source and link it in (for packages)" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# $<0:> keeps multi-config generators from adding a Debug or Release folder.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin$<0:>")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake")

if(KUML_SANITIZE AND NOT MSVC)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

include(Dependencies)
include(KumlModule)
include(InstallDirs)

add_subdirectory(src)
add_subdirectory(packaging) # install rules
add_subdirectory(tools/canvas_demo) # does nothing unless KUML_BUILD_CANVAS_DEMO is on

if(KUML_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
