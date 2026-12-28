# K-uml-Designer

A UML 2.5.1 modelling tool for Linux and Windows, built with SDL2 and Dear ImGui.
It is in early development: the window, panels and languages work, diagrams do not yet.

- [PLAN.md](PLAN.md): goals, architecture and tasks (Hungarian)
- [docs/contracts.md](docs/contracts.md): how the modules work together (Hungarian)

## Build

Requires CMake 3.25, Ninja and a C++20 compiler. Other libraries are downloaded.

**Linux** also needs the development packages of SDL2, OpenGL, X11 and D-Bus. On Ubuntu:

```bash
sudo apt install ninja-build libsdl2-dev libgl-dev libx11-dev libdbus-1-dev
```

```bash
cmake --preset debug && cmake --build --preset debug && ctest --preset debug
```

```bash
./build/debug/bin/k-uml-designer --sample
```

**Windows** (Visual Studio 2022):

```bash
cmake -B build -A x64 && cmake --build build --config Release
```

## Licences

The code is under the MIT licence. The Noto Sans fonts in `assets/fonts` are under the SIL Open Font License.
