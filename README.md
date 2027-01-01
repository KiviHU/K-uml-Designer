# K-uml-Designer

UML 2.5.1 modellező program Linuxra és Windowsra · A UML 2.5.1 modelling tool for Linux and Windows

![K-uml Designer](packaging/screenshot.png)

[Magyar](#magyar) · [English](#english)

---

## Magyar

### Mit tud

- Osztály-, használatieset-, állapot-, aktivitás- és szekvenciadiagram, közös modellen
- Modellfa, tulajdonságpanel, áttekintő térkép, navigálás a diagramok között
- Ellenőrzés az UML szabályai szerint (`F7`), lazítható szabályokkal
- Automatikus elrendezés, visszavonás, saját `.kuml` projektfájl
- XMI import és export (kísérleti, lásd lent)
- Magyar, angol és német felület, sötét és világos téma

### Telepítés

**Windows (64 bites).** Indítsd el a `k-uml-designer-<verzió>-windows-setup.exe` telepítőt, és kövesd a varázslót. Alapból a `C:\Program Files (x86)\K-uml-Designer` mappába települ, de másikat is tallózhatsz. Eltávolítani a Windows alkalmazáslistájából lehet. A telepítő nincs digitálisan aláírva, ezért a Windows SmartScreen figyelmeztethet („A Windows megvédte a számítógépet”): **További információ** → **Futtatás mindenképpen**. Csak a saját forrásból származó fájllal tedd ezt.

**Linux (x86_64).** Tedd futtathatóvá, és indítsd el a telepítőt:

```bash
chmod +x k-uml-designer-*-linux-setup.AppImage && ./k-uml-designer-*-linux-setup.AppImage
```

Alapból a saját mappádba, a `~/K-uml-Designer` mappába települ, rendszergazdai jog nélkül; másik mappát is tallózhatsz. Eltávolítani a programindító ikonjának jobb gombos menüjéből, vagy a `~/K-uml-Designer/bin/k-uml-designer --uninstall` paranccsal lehet. Ablak nélkül: `--quiet`, és ha kell, `--folder <mappa>`.

Ubuntu 22.04 vagy újabb, illetve legalább ilyen friss (glibc 2.35) rendszer kell, OpenGL 3.3-as videomeghajtóval. Ha a rendszeren nincs FUSE, indítsd `--appimage-extract-and-run` kapcsolóval.

**Telepítés nélkül.** Linuxon a `k-uml-designer-<verzió>-x86_64.AppImage`, Windowson a kicsomagolt `k-uml-designer-<verzió>-windows-x64.zip` programja közvetlenül indítható.

### Automatikus mentés

A nem mentett változásokat a program 2 percenként külön fájlba menti: a `bolt.kuml` mellé a `bolt.autosave.kuml` fájlba, a még soha nem mentett projektet a saját beállításmappájába. A projektfájlt ez nem módosítja. Mentéskor és szabályos kilépéskor az automatikus mentés törlődik; ha a program váratlanul állt le, a következő megnyitáskor felajánlja a visszaállítást.

### Diagramok átvétele másik fájlból

A **Fájl → Importálás ebbe a projektbe…** menüponttal `.kuml` és XMI fájlból is átvehetsz diagramokat a megnyitott projektbe. Az elemeikkel együtt új csomagba kerülnek, és egy lépésben visszavonható.

### Billentyűk és egér

| Művelet | Billentyű |
|---|---|
| Új / megnyitás / mentés / mentés másként | `Ctrl+N` / `Ctrl+O` / `Ctrl+S` / `Ctrl+Shift+S` |
| Visszavonás / újra | `Ctrl+Z` / `Ctrl+Y` vagy `Ctrl+Shift+Z` |
| Törlés a modellből / levétel a diagramról | `Delete` / `Shift+Delete` |
| Elrendezés | `Ctrl+L` |
| Méretezés a tartalomhoz | `Ctrl+Shift+F` |
| Teljes diagram megjelenítése | `Ctrl+0` |
| Vissza / előre | `Alt+Bal` / `Alt+Jobb` |
| Ellenőrzés | `F7` |
| Megszakítás | `Esc` |
| Nagyítás | görgő |
| Görgetés | középső vagy jobb gombbal húzás, `Szóköz`+húzás, `Shift`+görgő |

### XMI-csere a Modelióval (kísérleti)

Az XMI-csere a [Modelio](https://www.modelio.org) programhoz igazodik, de **futó Modelióval még nincs kipróbálva**. Az XMI nem tartalmazza a teljes projektet, ezért mindig mentsd `.kuml` fájlba is. A feltevések: [docs/xmi-modelio.md](docs/xmi-modelio.md).

### Fordítás forrásból

CMake 3.25, Ninja (Linuxon) és C++20 fordító kell. A többi könyvtárat a CMake tölti le.

Linux (Ubuntu):

```bash
sudo apt install ninja-build libsdl2-dev libgl-dev libx11-dev libdbus-1-dev
```

```bash
cmake --preset release && cmake --build --preset release && ctest --preset release
```

```bash
./build/release/bin/k-uml-designer --sample
```

Telepítés a saját mappádba (programindító, ikon és `.kuml` fájltípus is):

```bash
cmake --install build/release --prefix ~/.local && update-mime-database ~/.local/share/mime
```

Windows (Visual Studio):

```bash
cmake -B build -A x64 && cmake --build build --config Release
```

---

## English

### Features

- Class, use case, state machine, activity and sequence diagrams on one shared model
- Model tree, properties panel, overview map, navigation between diagrams
- Validation against the UML rules (`F7`), with rules that can be relaxed
- Automatic layout, undo and redo, its own `.kuml` project file
- XMI import and export (experimental, see below)
- English, German and Hungarian interface, dark and light theme

### Installing

**Windows (64 bit).** Start the installer `k-uml-designer-<version>-windows-setup.exe` and follow the wizard. It installs into `C:\Program Files (x86)\K-uml-Designer` unless you choose another folder. Uninstall it from the list of apps in Windows. The installer is not signed, so Windows SmartScreen may warn (“Windows protected your PC”): **More info** → **Run anyway**. Do this only with a file from a source you trust.

**Linux (x86_64).** Make the installer executable and start it:

```bash
chmod +x k-uml-designer-*-linux-setup.AppImage && ./k-uml-designer-*-linux-setup.AppImage
```

It installs into `~/K-uml-Designer`, without administrator rights, unless you choose another folder. Uninstall it from the right-click menu of its launcher icon, or with `~/K-uml-Designer/bin/k-uml-designer --uninstall`. Without a window: `--quiet`, and `--folder <folder>` if needed.

It needs Ubuntu 22.04 or newer, or another system with glibc 2.35 or newer, and a graphics driver with OpenGL 3.3. Without FUSE, start it with `--appimage-extract-and-run`.

**Without installing.** On Linux, start `k-uml-designer-<version>-x86_64.AppImage`; on Windows, unpack `k-uml-designer-<version>-windows-x64.zip` and start the program in it.

### Automatic saving

Every 2 minutes, unsaved changes go to a file of their own: for `shop.kuml` it is `shop.autosave.kuml` next to it; a project that was never saved goes to the settings folder of the program. The project file itself is not touched. Saving and quitting normally delete the automatic save. After an unexpected end, the program offers to restore it when the project is opened again.

### Taking diagrams from another file

**File → Import into this project…** brings diagrams of a `.kuml` or XMI file into the open project. They arrive with their elements in a new package, as one step that can be undone.

### Keys and mouse

| Action | Keys |
|---|---|
| New / open / save / save as | `Ctrl+N` / `Ctrl+O` / `Ctrl+S` / `Ctrl+Shift+S` |
| Undo / redo | `Ctrl+Z` / `Ctrl+Y` or `Ctrl+Shift+Z` |
| Delete from the model / remove from the diagram | `Delete` / `Shift+Delete` |
| Arrange | `Ctrl+L` |
| Fit size to content | `Ctrl+Shift+F` |
| Show the whole diagram | `Ctrl+0` |
| Back / forward | `Alt+Left` / `Alt+Right` |
| Validate | `F7` |
| Cancel | `Esc` |
| Zoom | wheel |
| Scroll | drag with the middle or right button, `Space`+drag, `Shift`+wheel |

### XMI exchange with Modelio (experimental)

The XMI exchange follows [Modelio](https://www.modelio.org), but it has **not yet been tested with a running Modelio**. XMI does not hold the whole project, so save it as `.kuml` as well.

### Building from source

CMake 3.25, Ninja (on Linux) and a C++20 compiler are required; CMake downloads the other libraries. The commands are the ones in the Hungarian section above.

### Packages

The `Package` workflow (`.github/workflows/package.yml`) builds the installers for Linux and Windows, the AppImage and the Windows zip, and tries the installers out. It runs for tags `v*` and by hand, and keeps them as artifacts of the run; nothing is released automatically. The version number is in `CMakeLists.txt`.

## Documents · Dokumentáció

- [PLAN.md](PLAN.md): goals, architecture and tasks (Hungarian)
- [docs/contracts.md](docs/contracts.md): how the modules work together (Hungarian)

## Licences · Licencek

The code is under the [MIT licence](LICENSE). The Noto Sans fonts in `assets/fonts` are under the SIL Open Font License. The packages contain the licences of all included libraries and fonts. · A kód MIT licencű, a Noto Sans betűtípusok SIL Open Font License alattiak; a csomagok minden beépített könyvtár és betűtípus licencét tartalmazzák.
