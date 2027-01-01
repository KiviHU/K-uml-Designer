file(GLOB_RECURSE sources CONFIGURE_DEPENDS "*.cpp" "*.h")
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  list(FILTER sources EXCLUDE REGEX "/setup/")
endif()
add_executable(k-uml-designer ${sources})
target_link_libraries(k-uml-designer PRIVATE kuml_options kuml_ui kuml_imgui_backend nfd::nfd)

# No console window on Windows; SDL2main provides WinMain.
set_target_properties(k-uml-designer PROPERTIES WIN32_EXECUTABLE ON)

target_compile_definitions(k-uml-designer PRIVATE "KUML_ASSETS_FROM_BIN=\"${KUML_ASSETS_FROM_BIN}\"")
if(WIN32) # the icon and version that Explorer shows
  set(rc "${CMAKE_CURRENT_BINARY_DIR}/k-uml-designer.rc")
  configure_file("${CMAKE_SOURCE_DIR}/packaging/windows/k-uml-designer.rc.in" "${rc}" @ONLY)
  target_sources(k-uml-designer PRIVATE "${rc}")
endif()

# Assets live next to the executable, so it runs from any working directory.
file(GLOB_RECURSE assets CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/assets/*")
set(stamp "${CMAKE_CURRENT_BINARY_DIR}/assets.stamp")
add_custom_command(OUTPUT "${stamp}"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/assets" "${CMAKE_BINARY_DIR}/bin/assets"
  COMMAND ${CMAKE_COMMAND} -E touch "${stamp}"
  DEPENDS ${assets}
  COMMENT "Copying assets")
add_custom_target(kuml_assets DEPENDS "${stamp}")
add_dependencies(k-uml-designer kuml_assets)
