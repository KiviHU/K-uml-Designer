# Modulok közti szerződések

Ez a dokumentum az agenteknek szól. A részleteket a fejlécek megjegyzései írják le; itt az áttekintés és a közös szabályok vannak. Közös fejléc csak a koordinátoron keresztül változhat (PLAN.md 8.3).

## Hol mi van

| Fejléc | Tartalom | Állapot | Feladat |
|---|---|---|---|
| `core/model/element.h` | UML-elemek adattípusai | kész | F0 |
| `core/view/diagram.h`, `selection.h` | diagram, csomópont, vonal, címke, kijelölés | kész | F0 |
| `core/project.h` | a teljes projekt | kész | F0 |
| `core/command/transaction.h` | módosítás, undo, redo | kész | F0 |
| `core/sample.h` | mintaprojekt mind az öt diagrammal | kész | F0 |
| `core/query/query.h` | elérhető függvények, használatok, UML-szöveg | kész | A |
| `core/query/hierarchy.h` | öröklés pillanatképe, sok osztályt bejáró szabályokhoz | kész | A |
| `core/model/fields.h` | az elemek mezőinek és hivatkozásainak bejárása | kész | A |
| `core/command/model_edits.h` | összetett módosítások: törlés, lifeline osztálya, asszociáció, új diagram | kész | A |
| `i18n/translator.h` | nyelvek | kész | F0 |
| `io/kuml/kuml_file.h` | `.kuml` | kész | A |
| `io/files.h` | fájl olvasása és biztonságos írása | kész | – |
| `io/xmi/xmi_file.h` | XMI mind az öt diagramtípusra, saját annotációban az elrendezéssel | kész | O |
| `layout/layout.h` | méretezés, szöveg helye, elrendezés | kész | E |
| `layout/text_measurer.h`, `node_content.h` | szövegmérés, csomópont tartalma | kész | F0 |
| `validate/rule.h` | szabály, regisztráció, `validate()` | kész | E |
| `canvas/canvas.h`, `painter.h` | rajzterület, rajzolófelület | kész | B |
| `canvas/node_bounds.h` | csomópontok átméretezése a vonalaikkal együtt | kész | – |
| `canvas/diagram_type.h` | a diagramtípusok közös felülete | kész | G–K valósítja meg |
| `ui/app_context.h` | a panelek közös állapota | kész | – |
| `ui/document.h` | megnyitás, mentés, projektváltás | kész | – |
| `ui/panels/commands.h`, `edit_actions.h` | a menü parancsai és amit tesznek | kész | – |
| `ui/panels/panel.h` | panelek; a Properties még helykitöltő | részben | L |
| `ui/settings/settings.h`, `ui/theme/theme.h` | beállítások, téma | kész | C |
| `ui/dialogs/properties_dialog.h` | felugró szerkesztő | üres | L |

A „csak deklaráció” jelentése: használható a típusa, de meghívva **linkelési hibát** ad, amíg a feladat el nem készül. Ez szándékos, hogy senki ne építsen csendben üres eredményre.

## Módosítás

Projektet csak `Transaction` változtathat:

```cpp
Transaction tx(project);
Element& cls = tx.create(ElementKind::Class, project.root(), "Order");
cls.as<ClassifierData>().isAbstract = true;
tx.commit(stack, "edit.create");
```

- `commit()` nélkül a destruktor mindent visszavon.
- A `tx.edit(id)` elemén az `id`, `kind`, `owner` és `children` nem írható; ezekre a `create`, `move` és `eraseSubtree` való.
- Húzás közben képkockánként egy tranzakció, azonos `mergeKey`-jel. Az egér felengedésekor `stack.breakMerge()`.
- Az `eraseSubtree` csak az elemet és gyerekeit törli. Rendes törléshez az `eraseElements()` való, amely a hivatkozásokat és a nézeteket is rendezi.
- Ami szöveget változtathat, az a `commit()` előtt hívja meg az `updateDiagrams(tx, context.diagramTypes, ImGuiTextMeasurer())` függvényt. Így az automatikus méretű csomópontok ugyanabban az undo-lépésben igazodnak, és az érintett diagramok újrarendeződnek (`normalize()`). A törlés, a Properties és a gyorsjavítás is ezt használja.
- Változás észleléséhez a `stack.revision()` értékét kell figyelni.

## Modell

- Az elemek `ElementId`-vel hivatkoznak egymásra. Az üres id azt jelenti: nincs beállítva.
- A hivatkozott elem hiányozhat, ezért olvasáskor `find()` kell, nem `get()`. A hiányt a REF-01 szabály jelzi.
- A modell lehet hibás (körkörös öröklés, bekötetlen vég). Minden bejárásnak ezt ki kell bírnia.
- A visszatérési érték egy `Return` irányú `Parameter`.
- Az asszociáció `memberEnds[i].type` mezője az az osztály, amelyet az i. vég érint.
- Lifeline osztálya: `lifeline → represents (Property) → type`.
- Az üzenetek időrendjét az `Interaction` és az `InteractionOperand` gyerekeinek sorrendje adja, nem a képernyőn elfoglalt hely.

## Nézet

- Minden koordináta abszolút világkoordináta, a beágyazott csomópontoké is.
- Az `EdgeView::bends` csak a közbülső sarkokat tartalmazza; a végpontokat a vászon számolja az elem szélére.
- Az `EdgeView::labels` csak azokat a címkéket tartalmazza, amelyeket a felhasználó elmozdított.

## Diagramtípus (G–K)

A `DiagramType` kötelező függvényein felül:

- **Rajzolás:** a `diagrams/common/node_drawing.h` minden alakzatot kirajzol a `describe()` eredményéből, a szöveggel együtt. Csak a `Fixed` jelek maradnak a típusra. Tesztben a `tests/diagrams/recording_painter.h` rögzíti a rajzolást.
- **Méret:** a `describe()` `minSize` mezője egyben az új elem kezdő mérete, mert a vászon létrehozás után a tartalomhoz igazítja. Konténer magától csak nő, ezért a `createNode()` adhat neki nagyobb kezdő méretet.
- **Vonal létrehozása:** a `canConnect()` és a `createEdge()` `EdgeRequest`-et kap, benne a két csomóponttal és az egér két helyével.
- **Laza vég:** a `Tool::looseEnds` eszközzel a vonal üres helyen is kezdődhet vagy végződhet (talált és elveszett üzenet). Ilyen vonal csak akkor látszik, ha a `fixedRoute()` megadja az útját.
- **Vonal átkötése:** a `canReconnect()` és a `reconnect()` alapváltozata minden kapcsolatot kezel; csak eltérő viselkedéshez kell felülírni.
- **Áthelyezés másik konténerbe:** `reparent()`. Alapból nem történik semmi.
- **Áthúzás a modellfából:** `dropElement()`. Üres id azt jelenti: itt nem jeleníthető meg.
- **Helyi menü:** `menuActions()`, egyetlen kijelölt elemhez.
- **Sorrend és idő:** a `normalize()` minden vászonbeli módosítás commitja előtt lefut, a többinél az `updateDiagrams()` hívja. Másodszorra már nem változtathat semmit.
- Saját elem nélküli vonal (például megjegyzés horgonya) `EdgeView::element` mezője üres. A Delete ilyenkor csak a vonal nézetét törli.

Egy diagramhoz kötött hibánál a szabály a `Diagnostic::diagram` és `views` mezőt is kitölti; kattintásra a program oda ugrik.

## Properties (L)

- A `context.openProperties` jelzi a dupla kattintást; a `drawPropertiesDialog()` üríti ki.
- Ha nincs kijelölt elem, a panel az aktív diagram nevét szerkessze, mert átnevezni máshol nem lehet.
- Hibaüzenet: `context.error` (lefordított mondat) és `context.errorDetail`.

## Feliratok

- Kódba írt felirat nincs, csak `tr("modul.kulcs")`.
- Minden feladat **saját fájlba** ír, mindhárom nyelven: `assets/lang/{en,de,hu}/<modul>.json`. A kulcs eleje a fájl neve.

| Feladat | Fájl |
|---|---|
| A, B, E | `query.json`, `canvas.json`, `layout.json` |
| C | `app.json`, `panel.json`, `settings.json` |
| D, O | `xmi.json` |
| E | `rule_common.json` |
| G–K | `diagram_<típus>.json`, `rule_<típus>.json` |
| L | `properties.json` |

- A `<típus>` értéke: `class`, `usecase`, `state`, `activity`, `sequence`.
- A változó részek nevesített helyőrzők: `tr("rule_class.CLS-01.message", {{"class", name}})`.
- ImGui ablak neve mindig `windowName("azonosító")`, vagy `Felirat###azonosito`.
- Nyíl (`→`) nincs a beépített betűtípusban, ezért feliratba nem kerülhet.
- A közös kulcsokat (`edit.json`, `element.json`, `diagram.json`) az F0 hozta létre; bővítésük a koordinátoré.

## Új fájl, új típus, új szabály

- Új `.cpp` felvételéhez nem kell CMake-et módosítani, a modul mappájában automatikusan bekerül.
- Két `kuml` típusnak ne legyen azonos a neve, belső fejlécben sem: a linker nem jelzi, de futáskor összeomlást okoz. Csak egy `.cpp`-ben használt típus névtelen névtérbe kerül.
- Szabad függvény neve ne egyezzen `std`-beli függvényével (`format`, `find`…): a windowsos fordító összetévesztheti.
- Diagramtípus: `src/diagrams/<típus>/register.cpp`. Szabályok: `src/validate/rules/<típus>/register.cpp`. A közös listák már hívják ezeket.
- Teszt: `tests/<modul>/*.cpp`, doctesttel.

## Fordítás és ellenőrzés

```bash
cmake --preset debug && cmake --build --preset debug && ctest --preset debug
```

- Beadás előtt ugyanez az `asan` presettel is.
- Ha egy diagramtípus a szokásos mezőkön kívül is tárol nézetazonosítót (mint a szekvencia a rekordjában), írja felül a `DiagramType::viewsRenamed()` függvényt, különben az importált diagramja hibás lesz.
- Telepítő Linuxon: `k-uml-designer --setup` és `--uninstall`, ablak nélkül `--quiet`. A windowsos a `packaging/windows/installer.iss`.
- Projekt megnyitása: `k-uml-designer fajl.kuml`; XMI importálása ugyanígy: `k-uml-designer fajl.xmi`.
- Képernyőkép: `k-uml-designer --sample --lang hu --screenshot kep.bmp`. Ilyenkor a program nem olvassa és nem írja a felhasználó mentett elrendezését.
- Párhuzamos munkánál a `KUML_DEPS_DIR` környezeti változó mutasson egy közös mappára, benne az `imgui`, `pugixml`, `json`, `doctest` és `nfd` kicsomagolt forrásával. Ezt senki nem módosíthatja.
