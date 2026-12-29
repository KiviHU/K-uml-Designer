# Where the files go with `cmake --install`, and where the program then finds
# its assets relative to its own folder.
include(GNUInstallDirs)

if(WIN32) # one folder, as in the zip
  set(KUML_INSTALL_BINDIR ".")
  set(KUML_INSTALL_DATADIR ".")
  set(KUML_INSTALL_LICENSEDIR "licenses")
else()
  set(KUML_INSTALL_BINDIR "${CMAKE_INSTALL_BINDIR}")
  set(KUML_INSTALL_DATADIR "${CMAKE_INSTALL_DATADIR}/k-uml-designer")
  set(KUML_INSTALL_LICENSEDIR "${CMAKE_INSTALL_DATADIR}/doc/k-uml-designer/licenses")
endif()

file(RELATIVE_PATH KUML_ASSETS_FROM_BIN
  "/prefix/${KUML_INSTALL_BINDIR}" "/prefix/${KUML_INSTALL_DATADIR}/assets")
