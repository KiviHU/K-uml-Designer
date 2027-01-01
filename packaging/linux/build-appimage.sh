#!/usr/bin/env bash
# Builds two files in build/dist:
#   k-uml-designer-<version>-x86_64.AppImage     the program, runs without installing
#   k-uml-designer-<version>-linux-setup.AppImage  the same files, starts the
#                                                  installation wizard (--setup)
#
# Meant for Ubuntu 22.04 (see .github/workflows/package.yml): the results run on
# systems with that glibc or a newer one.
#
# Inside: the program, with SDL2 and libstdc++ linked into it, its
# assets and the licences. Deliberately not inside: glibc, OpenGL and the
# graphics driver, which have to match the computer, and the X11, Wayland and
# D-Bus client libraries that every Linux desktop has.
#
# Downloads appimagetool and the AppImage runtime, both pinned and checked.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$root"
build="$root/build/package-linux"
work="$root/build/appimage"
dist="$root/build/dist"

fetch() { # url sha256 file
    [ -f "$3" ] || curl --fail --location --silent --show-error -o "$3" "$1"
    echo "$2  $3" | sha256sum --check --quiet || { rm -f "$3"; exit 1; }
}

mkdir -p "$work" "$dist"
fetch https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
      ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0 "$work/appimagetool"
fetch https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
      2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d "$work/runtime"
chmod +x "$work/appimagetool"

cmake --preset package-linux
cmake --build --preset package-linux -- -k 0 # show all errors, not only the first
rm -rf "$work/AppDir"
cmake --install "$build" --prefix "$work/AppDir/usr" --strip

app="$work/AppDir/usr/bin/k-uml-designer"
echo "Shared libraries taken from the computer:"
readelf -d "$app" | grep NEEDED
if readelf -d "$app" | grep -E 'NEEDED.*(libSDL2|libstdc\+\+)'; then
    echo "error: this library has to be linked into the program" >&2
    exit 1
fi

share="$work/AppDir/usr/share"
cp "$root/packaging/licenses/AppImage-runtime.txt" "$share/doc/k-uml-designer/licenses/"
ln -s usr/bin/k-uml-designer "$work/AppDir/AppRun"
cp "$share/applications/k-uml-designer.desktop" "$work/AppDir/"
cp "$share/icons/hicolor/256x256/apps/k-uml-designer.png" "$work/AppDir/"
ln -s k-uml-designer.png "$work/AppDir/.DirIcon"

version="$(cat "$build/version.txt")"
pack() { # file
    # Extract instead of mounting: containers have no FUSE.
    ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 "$work/appimagetool" --no-appstream \
        --runtime-file "$work/runtime" "$work/AppDir" "$1"
}
pack "$dist/k-uml-designer-$version-x86_64.AppImage"

rm "$work/AppDir/AppRun"
install -m 755 "$root/packaging/linux/setup-apprun.sh" "$work/AppDir/AppRun"
pack "$dist/k-uml-designer-$version-linux-setup.AppImage"
