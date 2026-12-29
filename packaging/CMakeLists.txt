# Install rules. SDL2, Dear ImGui and the other libraries are linked into the
# program, so only their licences are installed.
install(TARGETS k-uml-designer RUNTIME DESTINATION "${KUML_INSTALL_BINDIR}")
install(DIRECTORY "${CMAKE_SOURCE_DIR}/assets/" DESTINATION "${KUML_INSTALL_DATADIR}/assets")

# --- Licences ----------------------------------------------------------------
function(kuml_licence file name)
  if(NOT EXISTS "${file}")
    message(FATAL_ERROR "Licence text not found: ${file}")
  endif()
  install(FILES "${file}" DESTINATION "${KUML_INSTALL_LICENSEDIR}" RENAME "${name}")
endfunction()

kuml_licence("${CMAKE_SOURCE_DIR}/LICENSE" K-uml-Designer.txt)
kuml_licence("${CMAKE_CURRENT_SOURCE_DIR}/licenses/THIRD-PARTY.txt" THIRD-PARTY.txt)
kuml_licence("${imgui_SOURCE_DIR}/LICENSE.txt" DearImGui.txt)
kuml_licence("${pugixml_SOURCE_DIR}/LICENSE.md" pugixml.txt)
kuml_licence("${json_SOURCE_DIR}/LICENSE.MIT" nlohmann-json.txt)
kuml_licence("${nfd_SOURCE_DIR}/LICENSE" nativefiledialog-extended.txt)
kuml_licence("${CMAKE_SOURCE_DIR}/assets/fonts/OFL.txt" NotoSans-OFL.txt)
# A system SDL2 is not distributed with the program.
if(sdl2_SOURCE_DIR)
  kuml_licence("${sdl2_SOURCE_DIR}/LICENSE.txt" SDL2.txt)
  # Its YUV conversion has a licence of its own that binaries must carry.
  kuml_licence("${sdl2_SOURCE_DIR}/src/video/yuv2rgb/LICENSE" SDL2-yuv2rgb.txt)
endif()

# --- Desktop integration (Linux) ---------------------------------------------
if(UNIX AND NOT APPLE)
  install(FILES linux/k-uml-designer.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
  install(FILES linux/k-uml-designer.xml DESTINATION "${CMAKE_INSTALL_DATADIR}/mime/packages")
  set(icons "${CMAKE_SOURCE_DIR}/assets/icons")
  set(hicolor "${CMAKE_INSTALL_DATADIR}/icons/hicolor")
  install(FILES "${icons}/k-uml-designer.svg" DESTINATION "${hicolor}/scalable/apps")
  foreach(size 16 32 48 64 128 256)
    install(FILES "${icons}/k-uml-designer-${size}.png" DESTINATION "${hicolor}/${size}x${size}/apps"
            RENAME k-uml-designer.png)
    install(FILES "${icons}/k-uml-designer-${size}.png" DESTINATION "${hicolor}/${size}x${size}/mimetypes"
            RENAME application-x-kuml.png)
  endforeach()
endif()

# Read by the packaging scripts.
file(WRITE "${CMAKE_BINARY_DIR}/version.txt" "${PROJECT_VERSION}\n")
