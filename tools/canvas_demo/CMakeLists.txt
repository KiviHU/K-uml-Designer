# A small program for trying out the canvas without the application:
#   cmake --preset debug -DKUML_BUILD_CANVAS_DEMO=ON
option(KUML_BUILD_CANVAS_DEMO "Build the canvas demo" OFF)
if(NOT KUML_BUILD_CANVAS_DEMO)
  return()
endif()
add_executable(canvas_demo main.cpp demo_diagram_type.h)
target_link_libraries(canvas_demo PRIVATE kuml_options kuml_canvas kuml_imgui_backend)
target_compile_definitions(canvas_demo PRIVATE KUML_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets")
