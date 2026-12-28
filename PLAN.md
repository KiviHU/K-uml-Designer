# K-uml-Designer – megvalósítási terv

Asztali UML-modellező Linuxra és Windowsra, C++, SDL2 és Dear ImGui alapon. A terv úgy bontja fel a munkát, hogy több agent párhuzamosan, egymás fájljait nem érintve dolgozhasson rajta.

- **Szabvány:** OMG UML 2.5.1 (`formal-17-12-05 (1).pdf`, a repó gyökerében).
- **Oldalszámok:** a tervben a PDF oldalszáma szerepel. A nyomtatott oldalszám ennél 42-vel kisebb.
- **Állapot:** az F0 elkészült a `feat/F0-alap` ágon. Az interfészeket a `docs/contracts.md` írja le.

---

## 1. Fontos döntések

### 1.1 Amit a kérésből pontosítani kellett

| Téma | Tény | Döntés |
|---|---|---|
| Többszörös öröklés | Az UML 2.5.1 **megengedi**, csak a körkörös öröklést tiltja (9.9.4, 178. o.). | A tiltás a program saját szabálya. Alapból bekapcsolt, hiba szintű, a beállításokban kikapcsolható. Interfészből továbbra is több valósítható meg. |
| Diagramok átvitele Modelióba | A Modelio XMI-importere a **modellt** veszi át, az elrendezést nem. A forrása szerint csak a szekvenciadiagramot hozza létre automatikusan. | Az XMI a teljes modellt viszi. A többi diagramot Modelióban a modellfából kell újra összerakni. Lásd 6. fejezet. |
| Modelio → K-uml | Az XMI-ben nincsenek pozíciók. | Kell automatikus elrendezés, amely import után diagramot épít. |
| Lifeline és osztály | A lifeline közvetlenül nem mutathat osztályra, csak egy olyan elemre, amelynek a típusa az osztály (17.4.3.1, 616. o.). | A felületen osztályt választasz, a program a háttérben létrehozza a köztes `Property` elemet. |
| Lebegő ablakok | Az ImGui `SDL_Renderer2` backendje nem tud több ablakot. Waylanden az SDL2 backend sem. | OpenGL 3 renderer. Linuxon alapból X11/XWayland. Tiszta Waylanden a panelek dokkolhatók, de a főablakot nem hagyhatják el. |

### 1.2 Technológia

| Elem | Választás | Megjegyzés |
|---|---|---|
| Nyelv | C++20 | GCC és MSVC |
| Build | CMake + Ninja, `CMakePresets.json` | |
| Ablak | SDL2 `release-2.32.10` | Linuxon a rendszercsomag, Windowson FetchContent |
| UI | Dear ImGui `v1.93.1-docking` | csak a docking ág tud dokkolni |
| Renderer | OpenGL 3.3 (`imgui_impl_opengl3`) | saját GL loadert tartalmaz |
| XML | pugixml `v1.16` | XMI |
| JSON | nlohmann/json `v3.12.0` | projektfájl, beállítások, nyelvi csomagok |
| Fájldialógus | nativefiledialog-extended `v1.4.1` | az SDL2-ben nincs fájldialógus |
| Teszt | doctest `v2.5.3` + CTest | |
| Betűtípus | becsomagolt, OFL licencű font | `ő`, `ű`, `ß`, `«»` miatt kötelező |

A függőségek pontos tagre rögzítettek. A kód nyelve angol. A felület nyelve váltható: angol, német és magyar (4.6).

---

## 2. Architektúra

### 2.1 Rétegek

```
app      SDL2 + ImGui belépési pont, dokkolás, téma, beállítások
 ├─ ui         panelek, felugró properties ablak
 ├─ diagrams   öt diagramtípus: rajzolás, eszközök
 │   └─ canvas nagyítás, kijelölés, vonalak, címkék
 ├─ validate   szabályellenőrző          (ImGui nélkül)
 ├─ layout     automéretezés, elrendezés (ImGui nélkül)
 ├─ io         .kuml és .xmi             (ImGui nélkül)
 ├─ i18n       nyelvi csomagok           (ImGui nélkül)
 └─ core       modell, parancsok, undo   (ImGui nélkül)
```

A függés csak lefelé mutathat. A `core`, `i18n`, `validate`, `layout` és `io` nem hivatkozhat ImGuira vagy SDL-re, így ablak nélkül tesztelhető.

### 2.2 Modell és nézet szétválasztása

Ez teszi lehetővé a diagramok összekötését.

- **Modell (`Element`)**: az UML-tartalom. Egy osztály egyszer létezik.
- **Nézet (`NodeView`, `EdgeView`)**: egy elem megjelenése egy diagramon: pozíció, méret, töréspontok, címkeeltolások.
- Minden hivatkozás stabil `ElementId`-vel történik, sosem névvel vagy pointerrel. Az átnevezés így mindenhol megjelenik.

```cpp
struct EdgeView {
    ViewId id; ElementId element;
    ViewId source, target;
    RouteStyle style;              // Orthogonal | Free
    std::vector<Vec2> bends;       // sarokpontok a két vég között
    std::vector<LabelView> labels;
};

struct LabelView {
    LabelRole role;                // Name, Guard, SourceMultiplicity, TargetMultiplicity, ...
    float anchorT;                 // hely a vonal mentén, 0..1
    Vec2 offset;                   // szabad eltolás a horgonyponttól
};
```

### 2.3 Parancsok

A modellt és a nézetet csak `Transaction` módosíthatja; a `commit()` egy undo lépést tesz a `CommandStack`-re. Ebből következik az undo/redo, a „módosítva” jelzés és az élő ellenőrzés. Húzás közben a parancsok egyetlen undo lépéssé olvadnak össze.

### 2.4 Szálkezelés a programban

A modellhez csak a UI szál nyúl. Ellenőrzés, import és elrendezés nagy modellnél háttérszálon futhat, de csak másolaton, az eredményt a UI szál alkalmazza.

---

## 3. Diagramtípusok

| Diagram | Csomópontok | Vonalak | Spec |
|---|---|---|---|
| **Class** | Class, Interface, Enumeration, DataType, Signal, Package, Comment | Association, Aggregation, Composition, Generalization, InterfaceRealization, Dependency | 9, 11.4–11.5 |
| **Use Case** | Actor, UseCase, rendszerhatár (subject), ExtensionPoint | Association, Include, Extend, Generalization | 18 |
| **State Machine** | State (egyszerű, összetett, ortogonális), FinalState, Initial, Choice, Junction, Fork, Join, History, Entry/Exit, Terminate | Transition | 14 |
| **Activity** | Action, CallOperationAction, ObjectNode, ParameterNode, Initial, ActivityFinal, FlowFinal, Decision, Merge, Fork, Join, Partition | ControlFlow, ObjectFlow | 15, 16 |
| **Sequence** | Lifeline, ExecutionSpecification, CombinedFragment (alt, opt, loop, par, break), InteractionUse, Destruction | sync, async, signal, create, delete, reply, lost, found | 17 |

Első verzióban nem készül el: template-ek, profilok, n-áris asszociáció, komponens-, telepítési és időzítési diagram.

### 3.1 A diagramok összekapcsolása

| Honnan | Hova | Hatás |
|---|---|---|
| Lifeline | Class | kötelező; a fejléc `név : Osztály` |
| Üzenet | Operation | csak a fogadó osztály elérhető függvényei választhatók |
| StateMachine, Activity, Interaction | Class | a viselkedés tulajdonosa |
| Transition trigger | Operation vagy Signal | a tulajdonos osztályból |
| CallOperationAction | Operation | a hívott függvény |
| ObjectNode, paraméter, attribútum | Class, DataType | típus |
| Partition | Class, Actor | felelős |
| UseCase | Class | subject |
| UseCase | Sequence, Activity, StateMachine | a use case kifejtése |

- Jobb klikk → **Go to linked diagram**, illetve **Show usages**.
- Az osztály diagramra húzása a célnak megfelelő elemet hoz létre, szekvenciadiagramon például lifeline-t.
- Használatban lévő függvény törlése előtt a program felsorolja a használati helyeket.

### 3.2 Mely függvények hívhatók egy lifeline-on

Közös függvény: `core/query: accessibleOperations(senderClass, receiverClass)`. Ugyanezt használja a legördülő lista és a szabályellenőrző.

1. **Jelöltek:** a fogadó osztály saját, örökölt, valamint a megvalósított interfészekből származó függvényei. A felüldefiniált csak egyszer szerepel.
2. **Láthatóság** (7.8.24, 102. o.):
   - `public`: mindig
   - `package`: ha a hívó ugyanabban a legközelebbi csomagban van
   - `protected`: ha a hívó a függvényt birtokló osztály, vagy annak leszármazottja
   - `private`: csak ha a hívó maga a birtokló osztály
3. `sync` és `async` üzenethez függvény, `signal` üzenethez Signal tartozik. A `reply` a hozzá tartozó hívás függvényét kapja.
4. A lista alján **New operation…** gomb hoz létre új függvényt a fogadó osztályban.

---

## 4. Funkciók

### 4.1 Ablakok és téma

- Dokkolható panelek: **Toolbox**, **Model Explorer**, **Diagram** (fülenként egy), **Properties** (alapból a diagram **alatt**), **Problems**, **Minimap**.
- Mindegyik lebegtethető és átrendezhető. Az elrendezés mentődik, **Reset layout** visszaállítja.
- Két téma: **Dark** és **Light**, eltérő lekerekítéssel, térközökkel és rácsstílussal is.
- Az accent szín a beállításokban szabadon állítható, témánként külön tárolva. A hover, active és kijelölés árnyalatok ebből számolódnak, a rajta lévő szöveg színe a kontraszt alapján választódik.
- A beállítások az `SDL_GetPrefPath` mappába kerülnek.

### 4.2 Vonalak

- Minden **sarokpont** húzható.
- Minden **szakasz közepén** fogópont van:
  - *Orthogonal* stílusban a szakaszt merőlegesen tolja el, a szomszédos sarkok követik;
  - *Free* stílusban új töréspontot hoz létre.
- Dupla kattintás egy sarokra törli azt. Az egy egyenesbe eső sarkok maguktól összeolvadnak.
- A végpont másik elemre húzható. Az elemek mozgatásakor a vonal vége követi az elem szélét.
- **Címkék** (guard, multiplicitás, szerepnév, név) a vonaltól függetlenül húzhatók. Kijelöléskor szaggatott vonal jelzi, mihez tartoznak. **Reset label position** visszateszi őket.
- A címke eltolása a horgonyponthoz képest tárolódik, így a vonal mozgatásakor a címke vele megy.

### 4.3 Szerkesztés

**Properties panel**, a diagram alatt: a kijelölt elem fő adatai, gyors szerkesztésre.

**Felugró ablak**, dupla kattintásra:

| Elem | Szerkeszthető |
|---|---|
| Osztály | név, sztereotípia, láthatóság, abstract, leaf, csomag |
| Attribútum | név, típus, láthatóság, static, readOnly, derived, multiplicitás, alapérték, ordered, unique |
| Függvény | név, láthatóság, static, abstract, query, visszatérési típus és multiplicitás |
| Paraméter | név, irány (in, out, inout), típus, multiplicitás, alapérték |
| Asszociáció | név; végenként szerepnév, multiplicitás, nyíl/navigálhatóság, tartalmazás (none, shared, composite), láthatóság, tulajdonos |
| Átmenet | trigger, **guard**, effect, kind |
| Activity él | **guard**, weight |
| Üzenet | fajta, függvény vagy signal, argumentumok |

- A lista elemei átrendezhetők. **OK**, **Cancel** és **Apply** gomb; a változás egy undo lépés.
- A csak az adott vonaltípusra érvényes mezők látszanak. A Generalization nyilának alakját az UML rögzíti, ezért nem állítható.
- Az attribútumok és függvények szövegként is beírhatók az UML jelölésével (9.5.4, 155. o. és 9.6.4, 159. o.), például `+ getName(id : int) : String`.
- A statikus tag aláhúzva, az absztrakt dőlten jelenik meg.

### 4.4 Automatikus átméretezés

- Gomb: **Fit to content**, a kijelölésre vagy az egész diagramra. Minden szöveg egy sorban kifér.
- A mérés a rekeszek legszélesebb sorából, a belső margóból és az alakzatból számol. Ellipszisnél és rombusznál a beírható téglalap számít.
- Összetett elemeknél belülről kifelé halad.
- Bekapcsolható elemenként: **Auto-size**, amely szerkesztéskor magától igazít.
- A mérés nagyítástól független. A `layout` egy `ITextMeasurer` interfészt kap, tesztben ez rögzített szélességű.
- Az átméretezés miatt átfedésbe kerülő elemeket az opcionális **Resolve overlaps** tolja szét.

### 4.5 Automatikus elrendezés

Rétegezett elrendezés osztály-, állapot-, aktivitás- és use case diagramhoz. Szekvenciadiagramon a lifeline-ok sorrendje és az üzenetek időrendje adja a helyeket. Főleg XMI-import után kell, de gombbal is indítható.

### 4.6 Nyelvek

- Három csomag: **angol** (`en`), **német** (`de`), **magyar** (`hu`). A beállításokban váltható, újraindítás nélkül.
- Első indításkor a rendszer nyelvét követi, ha az a három egyike, különben angol.
- A kódban nincs beégetett felirat, csak kulcs: `tr("canvas.fit_to_content")`. Hiányzó fordításnál az angol szöveg jelenik meg.
- A csomagok JSON-fájlok, modulonként külön: `assets/lang/<nyelv>/<modul>.json`. Így a párhuzamosan dolgozó agentek nem ugyanazt a fájlt írják, és új nyelv kódmódosítás nélkül, új mappával adható hozzá.
- A szövegekben nevesített helyőrzők vannak (`{class}`), mert a szórend nyelvenként eltér.
- A szabályellenőrző kulcsot és paramétereket ad vissza, nem kész mondatot. Nyelvváltáskor így a Problems panel is átvált.
- Az ImGui ablakok azonosítója nyelvtől független (`Felirat###properties`), különben nyelvváltáskor elveszne a panelek elrendezése.
- **Nem fordítjuk:** a felhasználó által írt neveket, az UML jelölés kulcsszavait (`«include»`, `alt`, `loop`, `{ordered}`) és a fájlformátumok tartalmát.
- Teszt: a három csomag kulcsai és helyőrzői megegyeznek. A német és a magyar szövegek hosszabbak lehetnek, ezért a gombok és ablakok mérete a felirathoz igazodik.

---

## 5. Szabályellenőrző

- Minden szabály külön osztály: azonosító, súlyosság (`Error`, `Warning`, `Info`), leírás, spec-hivatkozás, érintett elemek, opcionális gyorsjavítás.
- Szerkesztés után rövid késleltetéssel fut, illetve a **Validate** gombra teljesen.
- Az eredmény a **Problems** panelen és az elem jelvényén látszik. Kattintásra az elemhez ugrik.
- Szabályonként kapcsolható és átsúlyozható.
- Félkész modell nem akadályozza a mentést. XMI-export előtt figyelmeztet.
- Rajzolás közben a nyilvánvalóan értelmetlen vonal (például átmenet végállapotból) létre sem jön.

| ID | Szabály | Forrás |
|---|---|---|
| CLS-01 | Egy osztálynak legfeljebb egy ősosztálya lehet | saját szabály |
| CLS-02 | Nincs körkörös öröklés | 9.9.4, 178. o. |
| CLS-03 | Leaf/final osztályból nem lehet örökölni | 9.9.4, 178. o. |
| CLS-04 | Kompozíció tartalmazó végén a felső multiplicitás legfeljebb 1 | 9.9.17, 194. o. |
| CLS-05 | Bináris asszociációnak legfeljebb az egyik vége lehet aggregáció vagy kompozíció | 11.8.1, 262. o. |
| CLS-06 | Az asszociáció minden végének van típusa | 11.8.1, 262. o. |
| CLS-07 | Multiplicitás: alsó ≤ felső | 7.8.8, 89. o. |
| CLS-08 | Osztályon belül nincs két azonos szignatúrájú függvény vagy azonos nevű attribútum | 7.4 |
| CLS-09 | Osztály és interfész között megvalósítás van, nem öröklés | saját szabály |
| UC-01 | Az aktornak és a use case-nek van neve | 18.2.1, 689. o.; 18.2.5, 692. o. |
| UC-02 | Az include nem alkot kört | 18.2.5, 692. o. |
| UC-03 | Azonos subjecthez tartozó use case-ek között nincs asszociáció | 18.2.5, 692. o. |
| UC-04 | Az extend a kiterjesztett use case extension pointjára hivatkozik | 18.2.2, 690. o. |
| SM-01 | Régiónként legfeljebb egy initial | 14.5.8, 396. o. |
| SM-02 | Az initialból legfeljebb egy átmenet indul, trigger és guard nélkül | 14.5.6, 392–393. o. |
| SM-03 | FinalState-ből nem indul átmenet | 14.5.2, 388. o. |
| SM-04 | Fork: 1 be, legalább 2 ki. Join: legalább 2 be, 1 ki | 14.5.6, 393. o. |
| SM-05 | Fork és join szakaszán nincs guard és trigger | 14.5.11, 403–404. o. |
| SM-06 | Choice és junction: legalább 1 be és 1 ki | 14.5.6, 392–393. o. |
| SM-07 | Az átmenet két vége ugyanabban az állapotgépben van | 14.5.11, 404. o. |
| SM-08 | Belső átmenet forrása és célja ugyanaz az állapot | 14.5.11, 403. o. |
| SM-09 | Nem elérhető állapot (figyelmeztetés) | saját szabály |
| ACT-01 | InitialNode-ba nem fut él, és csak ControlFlow indul belőle | 15.7.18, 467–468. o. |
| ACT-02 | Végcsomópontból nem indul él | 15.7.15, 466. o. |
| ACT-03 | Decision: 1–2 be, legalább 1 ki | 15.7.12, 464. o. |
| ACT-04 | Merge, join: 1 ki. Fork: 1 be | 15.7.17, 467. o.; 15.7.20–21, 469. o. |
| ACT-05 | Fork és merge élei azonos fajtájúak | 15.7.17, 467. o.; 15.7.21, 469–470. o. |
| ACT-06 | Az él két vége ugyanabban az Activityben van | 15.7.2, 456. o. |
| ACT-07 | Decision kimenő élein van guard (figyelmeztetés) | saját szabály |
| SEQ-01 | Minden lifeline-hoz tartozik osztály | saját szabály |
| SEQ-02 | A hívott függvény a fogadó osztályban elérhető (3.2) | 7.8.24, 102. o.; saját szabály |
| SEQ-03 | Üzenetfajta és szignatúra illeszkedik, a nevük egyezik | 17.12.18, 667. o. |
| SEQ-04 | Az argumentumok száma és típusa megfelel a paramétereknek | 17.12.18, 668. o. |
| SEQ-05 | Üzenet nem lépi át a CombinedFragment határát | 17.12.18, 667. o. |
| SEQ-06 | Saját magának küldött üzenetnél a küldés megelőzi a fogadást | 17.12.18, 666–667. o. |
| SEQ-07 | Destruction után nincs esemény a lifeline-on | 17.12.6, 652. o. |
| REF-01 | Nincs törölt elemre mutató hivatkozás | saját szabály |

---

## 6. Fájlformátumok

### 6.1 `.kuml` – saját formátum

Verziózott JSON, a modellel és a nézetekkel együtt. Determinisztikus sorrendű, ezért git alatt jól követhető. Mentés ideiglenes fájlba, majd átnevezéssel.

### 6.2 `.xmi`

A Modelio 6 forráskódja alapján:

| Megfigyelés | Következmény |
|---|---|
| Az importer listája az OMG UML 2.4.1-ig és az Eclipse UML2 5.0.0-ig ismer névtereket; a 2.5.1 `20161101` névtere nincs köztük. | Az export kezdeti célja `http://www.omg.org/spec/UML/20110701`, tartalék az Eclipse UML2. A Modelio-próba (R) dönti el. |
| Függvényt csak `synchCall` üzenethez köt. | `asynchCall` esetén a kapcsolat Modelióban elveszhet; exportkor figyelmeztetünk. |
| A lifeline csak akkor kapcsolódik, ha a `represents` elemből `Instance` lesz. | A köztes `Property` tulajdonosa kezdetben maga az Interaction, mert ezt az importer külön kezeli; a Modelio-próba ellenőrzi. |
| Saját adatait `Objing` forrású annotációkban tárolja, köztük `LineNumber`, `DiagramName`. | Importkor olvassuk, ha van. Szükség esetén exportkor is írjuk. |

Ezek a kód olvasásából származnak, futó Modelióval **még nincsenek ellenőrizve**. A próbát a felhasználó végzi el, amikor a program nagyjából kész (R feladat). Addig ezek feltevések, ezért:

- minden Modelio-függő döntés egyetlen helyen, az `XmiDialect` osztályban van, így később olcsón javítható;
- az export dialógusban választható a változat (OMG UML 2.4.1 vagy Eclipse UML2), így a próbán mindkettő kipróbálható;
- az XMI-támogatás az R feladat végéig **kísérleti** jelölést kap.

- **Elrendezés az XMI-ben:** saját annotációba kerül (`source="KUmlDesigner"`), így K-uml → XMI → K-uml veszteségmentes. A Modelio-próba ellenőrzi, hogy nem zavarja az importot; az exportnál kikapcsolható.
- **Ismeretlen elemek:** import után jelentés sorolja fel, mi maradt ki. Csendben semmi nem veszhet el.
- **Azonosítók:** az `xmi:id` megőrződik.
- **Biztonság:** az importált fájl nem megbízható bemenet; hibás hivatkozás vagy túl mély beágyazás hibaüzenetet ad, nem összeomlást.
- **Licenc:** a Modelio GPL, ez a repó MIT. A viselkedése tanulmányozható, **kódot átvenni belőle tilos**.

---

## 7. Könyvtárszerkezet

```
CMakeLists.txt  CMakePresets.json  cmake/  .github/workflows/
assets/fonts/   assets/lang/{en,de,hu}/
docs/contracts.md  docs/xmi-modelio.md
src/core/       model/  view/  command/  query/
src/i18n/
src/io/         kuml/  xmi/
src/validate/   rules/{common,class,usecase,state,activity,sequence}/
src/layout/
src/canvas/
src/diagrams/   common/ class/ usecase/ state/ activity/ sequence/
src/ui/         panels/ dialogs/ theme/ settings/
src/app/
tests/          core/ i18n/ io/ validate/ layout/ canvas/ fixtures/
```

Minden könyvtárnak saját `CMakeLists.txt`-je van. A diagramtípusok és szabálycsoportok regisztrációs függvényeit az F0 előre létrehozza üres törzzsel, ezért később senkinek nem kell közös fájlt módosítania.

---

## 8. Munkafelosztás

### 8.1 Hullámok

```
0. hullám   F0 alap és szerződések ─┬─ X0 XMI-minták
                                    │
1. hullám   A core │ B canvas │ C app és téma │ D XMI │ E layout
                                    │
2. hullám   G class │ H usecase │ I state │ J activity │ K sequence │ L properties
                                    │
3. hullám   M összekapcsolás │ N szabályok lezárása │ O XMI teljes kör
                                    │
4. hullám   P csomagolás │ Q végső ellenőrzés
                                    │
5. lépés    R Modelio-próba (felhasználó) és javítás
```

A következő hullám akkor indul, ha az előző minden ága bekerült a `master`-be, és a CI Linuxon és Windowson is zöld. **Egyszerre legfeljebb 4 agent dolgozik**; ha több feladat van, a szabaddá váló agent veszi a következőt.

### 8.2 Feladatok

Minden feladat ága `feat/<ID>-<név>`, és csak a saját fájljaihoz nyúlhat.

#### 0. hullám

| ID | Feladat | Saját fájlok | Kész, ha |
|---|---|---|---|
| **F0** | CMake, CI, függőségek, üres ablak dokkolással. A `core` adattípusai és az összes modul közti interfész. Regisztrációs vázak. Az `i18n` modul és a három nyelv üres csomagjai. | minden | Linuxon és Windowson fordul, a nyelvváltás egy mintafeliraton működik, egy minta modellt felépítő teszt fut, `docs/contracts.md` kész |
| **X0** | Kézzel írt minta XMI mind az öt diagramtípushoz, a spec és a Modelio importerének forrása alapján. A feltevések listája. | `docs/xmi-modelio.md`, `tests/fixtures/xmi/` | mind az öt minta elkészült, és minden feltevéshez tartozik egy későbbi próbalépés |

Az F0-t **egy** agent végzi. Az X0 futhat mellette, mert külön fájlokat ír. Futó Modelio nem kell hozzá.

#### 1. hullám

| ID | Feladat | Saját fájlok | Kész, ha |
|---|---|---|---|
| **A** | Modellműveletek (átnevezés, törlés a hivatkozásokkal együtt, típusváltás), lekérdezések (`core/query`), köztük az `accessibleOperations`, `.kuml` mentés és betöltés | `src/core`, `src/io/kuml`, `tests/core` | véletlen parancssor undo után az eredeti állapotot adja; mentés-betöltés azonos |
| **B** | Vászon: nagyítás, kijelölés, rács, vonalak sarok- és középponttal, mozgatható címkék | `src/canvas`, `tests/canvas` | a vonalgeometria tesztelt, demódiagramon minden fogópont működik |
| **C** | Panelek, alapelrendezés, két téma, accent, nyelvválasztó, beállítások, menü, gyorsbillentyűk | `src/app`, `src/ui/{panels,theme,settings}` | az elrendezés, az accent és a nyelv újraindítás után megmarad; nyelvváltás nem bontja fel az elrendezést |
| **D** | XMI-olvasó és -író váza, osztálydiagram elemei | `src/io/xmi`, `tests/io` | osztálymodell oda-vissza azonos, hibás fájl nem okoz összeomlást |
| **E** | Automéretezés, átfedések feloldása, rétegezett elrendezés, a validátor motorja | `src/layout`, `src/validate/*.{h,cpp}`, `tests/layout` | minden szöveg kifér a mintákon, a motor egy mintaszabállyal működik |

#### 2. hullám

A G–K feladat mindegyike tartalmazza a rajzolást, az eszköztárat, a típushoz tartozó szabályokat és a teszteket.

| ID | Feladat | Saját fájlok |
|---|---|---|
| **G** | Class: rekeszek, öröklés, asszociációvégek | `src/diagrams/class`, `src/validate/rules/class` |
| **H** | Use Case: aktor, ellipszis, rendszerhatár | `src/diagrams/usecase`, `src/validate/rules/usecase` |
| **I** | State Machine: beágyazás, régiók, pszeudoállapotok | `src/diagrams/state`, `src/validate/rules/state` |
| **J** | Activity: vezérlőcsomópontok, partíciók, objektumfolyam | `src/diagrams/activity`, `src/validate/rules/activity` |
| **K** | Sequence: lifeline, üzenetek, végrehajtás, fragmentek, függvényválasztó | `src/diagrams/sequence`, `src/validate/rules/sequence` |
| **L** | Properties panel tartalma, felugró ablakok, UML-szöveg értelmezése | `src/ui/dialogs`, `src/ui/panels/properties` |

**Kész, ha:** a 3. fejezet elemei létrehozhatók, szerkeszthetők, menthetők; minden szabályhoz van egy jó és egy hibás minta; a *Fit to content* után nincs kilógó szöveg.
**Indítási sorrend:** G, K, L, I, majd H és J. A K a legnagyobb feladat, ezért indul korán.

#### 3. és 4. hullám, 5. lépés

| ID | Feladat | Kész, ha |
|---|---|---|
| **M** | Navigáció a diagramok között, *Show usages*, áthúzás, törlési figyelmeztetés | a 3.1 minden sora működik |
| **N** | Gyorsjavítások, szabálybeállítások, a teljes szabálylista átnézése a PDF alapján | az 5. fejezet minden sora tesztelt |
| **O** | XMI az öt diagramtípusra, elrendezés-annotáció, import utáni elrendezés, importjelentés | a K-uml → XMI → K-uml kör veszteségmentes, az X0 mintái betöltődnek |
| **P** | Linux AppImage, Windows zip, README, ikon | tiszta gépen elindul |
| **Q** | Végigpróbálás mindkét rendszeren és mindhárom nyelven, teljesítmény, hibajavítás | a 9. fejezet teljesül, az 5. és 6. próba kivételével |
| **R** | Modelio-próba. Az agent mintaprojektet, exportokat és rövid ellenőrzőlistát készít; a **felhasználó** kipróbálja Modelióban, és visszaad egy onnan exportált XMI-t; az agent a visszajelzés alapján javít. | az 5. és 6. próba sikeres, a Modelio-exportok bekerülnek a tesztminták közé |

Az R a P után jön, mert a felhasználónak futtatható program kell hozzá.

### 8.3 Szabályok az agenteknek

1. **A `master`-en senki nem dolgozik.** Minden feladat, az F0 is, saját ágon (`feat/<ID>-<név>`) és külön worktree-ben készül, saját `build/` könyvtárral. A `master`-re közvetlenül commitolni vagy pusholni tilos.
2. **Csak a saját fájlok** módosíthatók. Ha közös interfészt kell változtatni, az agent megáll, leírja az igényt, és a koordinátor külön kis PR-ben vezeti át.
3. **Fordítás legfeljebb `-j4`**: négy agent így tölti ki a gép 16 szálát.
4. A függőségek egy közös, csak olvasható mappából jönnek (`KUML_DEPS_DIR` környezeti változó).
5. A PDF a repó része, ezért minden worktree-ben elérhető.
6. Jelöléshez és szabályhoz a spec fejezetét kell elolvasni, nem emlékezetből dolgozni.
7. **Beadás előtt:** figyelmeztetés nélküli fordítás, zöld tesztek, ASan/UBSan futás, UI-nál képernyőkép. Új felirat mindhárom nyelven, a saját modul nyelvi fájljában.
8. Kész munka csak pull requesttel, zöld CI-vel és a felhasználó jóváhagyásával kerülhet a `master`-be. Merge előtt az ág a friss `master`-re épül. Egyszerre egy ág kerül be.

### 8.4 Minta az agentek megbízásához

```
Feladat: <ID> – <név>
Ág: feat/<ID>-<név>, külön worktree-ben; a master-re ne commitolj és ne pusholj
Olvasd el: PLAN.md <fejezetek>, docs/contracts.md, UML PDF <oldalak>
Saját fájlok: <lista> – máshoz ne nyúlj
Kész, ha: <feltételek>
Jelentés: mi készült el, mi maradt ki, milyen teszt futott, kell-e interfészváltozás
```

---

## 9. Átvételi próbák

1. **Összekötés:** `Order` osztály két függvénnyel, ebből az egyik `private`. Más osztály lifeline-járól csak a `public` választható. Átnevezés után a szekvenciadiagram is frissül.
2. **Öröklés:** második ősosztály bekötése hibát ad a Problems panelen; a szabály kikapcsolásával eltűnik.
3. **Vonalak:** sarok és középpont húzható, a guard és a multiplicitás elmozdítható; mentés és betöltés után minden a helyén van.
4. **Átméretezés:** hosszú, ékezetes nevekkel egy kattintás után minden szöveg egy sorban kifér.
5. **XMI ki (R feladat):** az öt diagramtípusból készült modell hiba nélkül megnyílik Modelióban, az elemek és kapcsolatok megvannak.
6. **XMI be (R feladat):** Modelióból exportált modell betöltődik, és automatikusan elrendezett diagram készül belőle.
7. **XMI kör:** K-uml → XMI → K-uml után a modell és az elrendezés azonos.
8. **Felület:** panel kihúzható külön ablakba (Windows, X11), az elrendezés, a téma és az accent megmarad.
9. **Teljesítmény:** 500 elem és 800 vonal mellett a mozgatás folyamatos, 60 FPS a cél.
10. **Nyelv:** futás közben mindhárom nyelvre átvált, minden felirat és hibaüzenet lefordítva jelenik meg, az elrendezés és a felhasználó nevei nem változnak.
11. **Platform:** minden próba Linuxon és Windowson is sikeres.

---

## 10. Kockázatok

| Kockázat | Kezelés |
|---|---|
| Modelio másképp olvassa az XMI-t, mint a kódból látszik | ez csak a projekt végén derül ki: `XmiDialect` egy helyen, két exportváltozat, kísérleti jelölés, külön idő a javításra (R) |
| Az interfészek menet közben változnak, és minden agentet érintenek | F0 egy kézben, minta modellel kipróbálva; változás csak a koordinátoron át |
| A szekvenciadiagram másképp működik, mint a többi (idősorrend, fragmentek) | saját elrendezési logika, korai indítás |
| Fejlesztés Linuxon folyik, a Windows-hibák későn derülnek ki | Windows CI az első naptól, a 2. hullám végén kézi próba |
| Wayland alatt a panelek nem hagyhatják el az ablakot | X11/XWayland az alap, dokumentált korlát |

---

## 11. Eldöntött és nyitott kérdések

**Eldöntve**
- Az agentek külön ágakon dolgoznak, a `master`-en soha.
- A felület nyelve váltható; az első három csomag angol, német és magyar.
- A Modelio-próbát a felhasználó végzi el, amikor a program nagyjából kész.

**Nyitott** – a munka ezek nélkül is elindulhat, az alapértelmezés zárójelben szerepel.
1. Melyik Modelio-verzióval lesz a próba? (6.2.0, az elérhető legfrissebb kiadás)
2. Elég, ha Modelióban a modell jelenik meg, és a diagramokat ott kell összerakni? (Igen, mert az XMI-importer nem veszi át az elrendezést.)
3. A többszörös öröklés tiltása hiba vagy figyelmeztetés legyen? (Hiba, kikapcsolható.)
