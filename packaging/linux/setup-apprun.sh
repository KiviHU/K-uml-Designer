#!/bin/sh
# What the installer AppImage starts. Arguments are passed on, for example
# --quiet --folder <folder> to install without a window.
here="$(dirname "$(readlink -f "$0")")"
exec "$here/usr/bin/k-uml-designer" --setup "$@"
