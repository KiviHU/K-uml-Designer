# Warnings for project code only; third-party headers are SYSTEM includes.
add_library(kuml_options INTERFACE)
target_include_directories(kuml_options INTERFACE "${CMAKE_SOURCE_DIR}/src")
if(MSVC)
  target_compile_options(kuml_options INTERFACE /W4 /utf-8 /permissive- $<$<BOOL:${KUML_WERROR}>:/WX>)
  target_compile_definitions(kuml_options INTERFACE NOMINMAX _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(kuml_options INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion
                         -Wno-sign-conversion -Wno-missing-field-initializers
                         $<$<BOOL:${KUML_WERROR}>:-Werror>)
endif()

# kuml_module(<name> [libraries...])
# Builds every .cpp below the current folder, so adding a file never requires
# editing a shared CMake list. The libraries define what the module may use.
function(kuml_module name)
  file(GLOB_RECURSE sources CONFIGURE_DEPENDS "*.cpp" "*.h")
  add_library(kuml_${name} STATIC ${sources})
  target_link_libraries(kuml_${name} PUBLIC kuml_options ${ARGN})
endfunction()
