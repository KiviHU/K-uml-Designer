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
| `core/query/query.h` | elérhető függvények, használatok, UML-szöveg | csak deklaráció | A |
| `i18n/translator.h` | nyelvek | kész | F0 |
| `io/kuml/kuml_file.h` | `.kuml` | csak deklaráció | A |
| `io/xmi/xmi_file.h` | XMI | csak deklaráció | D, O |
| `layout/layout.h` | méretezés, elrendezés | csak deklaráció | E |
| `layout/text_measurer.h`, `node_content.h` | szövegmérés, csomópont tartalma | kész | F0 |
| `validate/rule.h` | szabály, regisztráció; a `validate()` csak deklaráció | részben | E |
| `canvas/canvas.h`, `painter.h` | rajzterület, rajzolófelület | csak deklaráció | B |
| `canvas/diagram_type.h` | a diagramtípusok közös felülete | kész | G–K valósítja meg |
| `ui/panels/panel.h` | panelek; a tartalmuk helykitöltő | részben | C, L |
| `ui/settings/settings.h`, `ui/theme/theme.h` | beállítások, téma | egyszerű változat | C |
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
- Az `eraseSubtree` csak az elemet és gyerekeit törli. A rá mutató hivatkozásokat és nézeteket a hívónak kell rendeznie; ehhez az A feladat ad közös függvényt.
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
- A közös kulcsokat (`edit.json`, `element.json`, `diagram.json`) az F0 hozta létre; bővítésük a koordinátoré.

## Új fájl, új típus, új szabály

- Új `.cpp` felvételéhez nem kell CMake-et módosítani, a modul mappájában automatikusan bekerül.
- Diagramtípus: `src/diagrams/<típus>/register.cpp`. Szabályok: `src/validate/rules/<típus>/register.cpp`. A közös listák már hívják ezeket.
- Teszt: `tests/<modul>/*.cpp`, doctesttel.

## Fordítás és ellenőrzés

```bash
cmake --preset debug && cmake --build --preset debug && ctest --preset debug
```

- Beadás előtt ugyanez az `asan` presettel is.
- Képernyőkép: `k-uml-designer --sample --lang hu --screenshot kep.bmp`. Ilyenkor a program nem olvassa és nem írja a felhasználó mentett elrendezését.
- Párhuzamos munkánál a `KUML_DEPS_DIR` környezeti változó mutasson egy közös mappára, benne az `imgui`, `pugixml`, `json`, `doctest` és `nfd` kicsomagolt forrásával. Ezt senki nem módosíthatja.
