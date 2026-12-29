# All third-party code is pinned to an exact release and checked by hash.
#
# Set KUML_DEPS_DIR (CMake variable or environment variable) to a folder that
# contains already unpacked sources (imgui/, pugixml/, json/, doctest/, nfd/,
# sdl2/) to build without downloading. Parallel worktrees share it read-only.
include(FetchContent)

if(NOT KUML_DEPS_DIR AND DEFINED ENV{KUML_DEPS_DIR})
  set(KUML_DEPS_DIR "$ENV{KUML_DEPS_DIR}")
endif()

function(kuml_declare name url hash)
  if(KUML_DEPS_DIR AND EXISTS "${KUML_DEPS_DIR}/${name}")
    string(TOUPPER "${name}" upper)
    set(FETCHCONTENT_SOURCE_DIR_${upper} "${KUML_DEPS_DIR}/${name}" CACHE PATH "" FORCE)
  endif()
  FetchContent_Declare(${name} URL "${url}" URL_HASH SHA256=${hash}
                       DOWNLOAD_EXTRACT_TIMESTAMP OFF SYSTEM ${ARGN})
endfunction()

# --- SDL2: the system package on Linux, a static build elsewhere -------------
# Linux packages use the static build too (KUML_SDL2_STATIC). SDL then loads the
# X11 and Wayland libraries of the computer it runs on.
if(UNIX AND NOT APPLE AND NOT KUML_SDL2_STATIC)
  find_package(SDL2 REQUIRED)
  add_library(kuml_sdl2 INTERFACE)
  target_link_libraries(kuml_sdl2 INTERFACE SDL2::SDL2)
else()
  set(SDL_SHARED OFF CACHE BOOL "" FORCE)
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_TEST OFF CACHE BOOL "" FORCE)
  set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
  set(SDL2_DISABLE_UNINSTALL ON CACHE BOOL "" FORCE)
  if(UNIX)
    set(SDL_AUDIO OFF CACHE BOOL "" FORCE) # silent program, fewer requirements
  endif()
  kuml_declare(sdl2
    https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz
    5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165)
  FetchContent_MakeAvailable(sdl2)
  add_library(kuml_sdl2 INTERFACE)
  target_link_libraries(kuml_sdl2 INTERFACE SDL2::SDL2main SDL2::SDL2-static)
endif()

find_package(OpenGL REQUIRED)

# --- pugixml, nlohmann/json, doctest -----------------------------------------
set(PUGIXML_INSTALL OFF CACHE BOOL "" FORCE)
kuml_declare(pugixml
  https://github.com/zeux/pugixml/archive/refs/tags/v1.16.tar.gz
  357bcab8877dc9943f355d3a72daba1b053238ba955f50fa81586afb65090219)
kuml_declare(json
  https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa)
FetchContent_MakeAvailable(pugixml json)

if(KUML_BUILD_TESTS)
  set(DOCTEST_WITH_TESTS OFF CACHE BOOL "" FORCE)
  set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
  kuml_declare(doctest
    https://github.com/doctest/doctest/archive/refs/tags/v2.5.3.tar.gz
    174ebc4e769928959614789c5b4e9c3d0a0f81a62bb608756b127bfebfb21331)
  FetchContent_MakeAvailable(doctest)
endif()

# --- Native file dialogs -----------------------------------------------------
set(NFD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(NFD_INSTALL OFF CACHE BOOL "" FORCE)
set(NFD_PORTAL ON CACHE BOOL "" FORCE) # Linux: desktop portal instead of GTK
set(NFD_WAYLAND OFF CACHE BOOL "" FORCE) # needs a submodule that the archive lacks
kuml_declare(nfd
  https://github.com/btzy/nativefiledialog-extended/archive/refs/tags/v1.4.1.tar.gz
  4a01eafa921169f009f3e83bea8e287d9e5d0b94ca9064cf7f0a546652d7c884)
FetchContent_MakeAvailable(nfd)

# --- Dear ImGui (docking branch); it has no CMake build of its own -----------
kuml_declare(imgui
  https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1-docking.tar.gz
  055a0b9023905e7ad9c0852706a7b19ca4cc8a34e56f4b25732edb9d8efda961)
FetchContent_MakeAvailable(imgui)

add_library(kuml_imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_demo.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp)
target_include_directories(kuml_imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/misc/cpp)
target_compile_definitions(kuml_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)

# The platform backend is separate so that only the application sees SDL.
add_library(kuml_imgui_backend STATIC
  ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl2.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(kuml_imgui_backend SYSTEM PUBLIC ${imgui_SOURCE_DIR}/backends)
target_link_libraries(kuml_imgui_backend PUBLIC kuml_imgui kuml_sdl2 OpenGL::GL ${CMAKE_DL_LIBS})
