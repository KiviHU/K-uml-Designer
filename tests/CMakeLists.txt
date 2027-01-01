# One executable per module, containing every .cpp in tests/<module>/.
function(kuml_test module)
  file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${module}/*.cpp")
  if(NOT sources)
    return()
  endif()
  add_executable(test_${module} main.cpp ${sources})
  target_link_libraries(test_${module} PRIVATE kuml_options kuml_${module} doctest::doctest ${ARGN})
  target_compile_definitions(test_${module} PRIVATE
    KUML_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    KUML_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets")
  add_test(NAME ${module} COMMAND test_${module})
endfunction()

kuml_test(core)
kuml_test(i18n kuml_core)
kuml_test(io)
kuml_test(layout)
kuml_test(validate)
kuml_test(canvas)
kuml_test(diagrams)
kuml_test(ui)

# The acceptance tests run the whole application, without its window.
if(TARGET test_ui)
  set(app "${CMAKE_SOURCE_DIR}/src/app")
  target_sources(test_ui PRIVATE ${app}/application.cpp ${app}/dock_layout.cpp ${app}/file_dialog.cpp)
  target_link_libraries(test_ui PRIVATE nfd::nfd)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(test_ui PRIVATE ${app}/setup/installation.cpp ${app}/setup/wizard.cpp setup/test_setup.cpp)
  endif()
endif()
