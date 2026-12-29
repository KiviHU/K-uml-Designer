# XMI-csere a Modelióval: feltevések és ellenőrzésük

Ez a dokumentum két célt szolgál:

- a **felhasználónak** (R feladat): mit kell kipróbálni Modelióban, és mit kell látni;
- az **O feladatnak**: mire kell figyelni a viselkedési elemek írásakor.

**Állapot:** minden sor a Modelio importerének forrásából (`modelio/app/app.xmi`, 2026. decemberi `master`), az UML 2.5.1-ből vagy általános UML2-ismeretből származik. **Futó Modelióval még semmi nincs ellenőrizve.** A Modelio GPL, ez a repó MIT: csak a viselkedését írjuk le, kódot nem vettünk át belőle.

Ha egy feltevés hibásnak bizonyul, a javítás helye az `XmiDialect` osztály (`src/io/xmi/xmi_dialect.cpp`), a viselkedési elemeknél a `src/io/xmi/xmi_behavior.cpp`, kivéve ahol a táblázat mást ír.

Exportkor a program a jelentésben előre szól arról, amit a Modelio várhatóan nem vesz át: több trigger (S1), több legfelső régió (S5), aszinkron vagy létrehozó üzenet művelettel (Q2), elveszett és talált üzenet (Q4).

---

## 1. A próba menete

A kész fájlok és a rövid lista: [modelio-proba](modelio-proba/README.md). Ez a fejezet a háttere.

1. Exportáld a mintaprojektet **mindkét** változatban: *OMG UML 2.4.1* és *Eclipse UML2*.
2. Modelióban hozz létre egy üres projektet, és a modell csomópontján válaszd az XMI-importot. Előbb az OMG-, majd egy másik üres projektben az Eclipse-fájlt töltsd be.
3. Menj végig a lenti táblázatokon. Jegyezd fel soronként: **jó**, **hibás** (mit láttál helyette), vagy **nem próbáltam**.
4. Mentsd el az import végén megjelenő jelentést (hibák és figyelmeztetések listája). Ez a legfontosabb adat a javításhoz.
5. Exportáld a betöltött modellt Modelióból UML 2.4.1 formában, egyszer a kompatibilitási (annotációs) kapcsolóval, egyszer nélküle. Mindkét fájlt add vissza; bekerülnek a `tests/fixtures/xmi` mappába.

A `tests/fixtures/xmi` kézzel írt mintái ugyanígy, közvetlenül is betölthetők Modelióba:

| Fájl | Tartalom |
|---|---|
| `class.xmi` | osztálydiagram minden támogatott eleme, OMG-forma |
| `class-eclipse.xmi` | rövid osztálymodell Eclipse-formában, `Objing` annotációkkal |
| `usecase.xmi` | aktor, use case, include, extend, extension point |
| `state.xmi` | állapotgép összetett állapottal, choice, triggerek, guardok |
| `activity.xmi` | aktivitás partíciókkal, döntéssel, objektumfolyammal |
| `sequence.xmi` | interakció `alt` fragmenttel, hívás, válasz, szignál |

---

## 2. A fájl kerete

| ID | Feltevés | Alap | Ellenőrzés Modelióban |
|---|---|---|---|
| F1 | Az `http://www.omg.org/spec/UML/20110701` névterű fájl betölthető. Ez az export alapértelmezése. | Az importer szövegcserével a saját, régebbi (UML2 3.x) formájára írja át az ismert névtereket. | Az OMG-export betöltődik, a modellfa nem üres. |
| F2 | Az Eclipse UML2 5.0.0 névterű fájl is betölthető. Ez a tartalék. | Ugyanaz a csere ezt is ismeri. | Az Eclipse-export is betöltődik. |
| F3 | A 2.5.1-es `20161101` névteret nem ismeri, ezért ilyet nem írunk. A `20131001` (UML 2.5) viszont szerepel a listájában; ezt a PLAN.md 6.2 még nem említi. | Az importer mintalistája. | Nem szükséges. Ha F1 és F2 is hibás: a `20131001` névtér kipróbálása az `XmiDialect::frameOf` helyén. |
| F4 | A névtereket dupla idézőjellel, szóköz nélkül, `xmi:` és `uml:` előtaggal kell írni. | A cserék szövegmintára illeszkednek, nem értelmezett XML-re. | F1-gyel együtt derül ki. |
| F5 | Az `xmi:Documentation` elem (az exportáló program neve) nem zavar. | Az importer eldobja. | A jelentésben nincs róla hiba. |
| F6 | A hivatkozásokat attribútumként jobb írni (`type="id"`), mint beágyazott `xmi:idref` elemként. | Az utóbbiakra külön átalakítások vannak, és ezek több hivatkozásnál hiányosak. | F1-gyel együtt derül ki. |
| F7 | Minden elemhez kell kiírt `xmi:type`. | `xmi:type` nélküli tulajdonos alól az alapérték elvész. | `Order.status` alapértéke `Open`. |

## 3. Osztálydiagram

| ID | Feltevés | Alap | Ellenőrzés Modelióban (`class.xmi`) |
|---|---|---|---|
| C1 | A `String`, `Integer`, `Boolean` és `UnlimitedNatural` hivatkozás a Modelio saját típusára fordul. | A könyvtár címét az importer kicseréli, a típust név alapján azonosítja. | `Order.tags` típusa a Modelio `string` típusa, nem egy új, azonos nevű elem. |
| C2 | A **`Real` típus elveszhet**, mert a Modelióban használt UML2 3.x könyvtárban valószínűleg nincs ilyen. | Az importer névlistájában nem szerepel. Az elveszés következtetés. | `Money.amount` típusa. Ha üres: a `Real` típust saját `PrimitiveType` elemként kell kiírni. |
| C3 | Az osztály „nem örökölhető” jelzését az `isLeaf` viszi át. Az UML 2.4 `isFinalSpecialization` tulajdonságát nem ismeri. | Az importer az `isLeaf` értékét olvassa. | Az `Item` osztálynál be van jelölve a *Leaf*. |
| C4 | Az asszociáció akkor jön létre, ha mindkét végének van típusa. | Az importer az érvényes végeket számolja. | A `contains` és a `places` asszociáció megvan, a `contains` kompozíció az `Order` oldalán. |
| C5 | A navigálhatóság onnan derül ki, hogy a vég az osztályé, vagy szerepel a `navigableOwnedEnd` listában. | UML 2.5.1, 11.5.3.1, 11.8.1. | A `places` nyila csak az `Order` felé mutat. |
| C6 | A „nem navigálható” (X) és a „nincs megadva” Modelióban egybeesik. A különbséget csak a saját annotációnk őrzi. | Az UML ezt a kettőt a modellben nem különbözteti meg. | Nem hiba, ha az X eltűnik. |
| C7 | A meg nem adott multiplicitás Modelióban 1..1 lesz. | Az importer hiányzó értéknél 1-et ír be. | `Order.status` multiplicitása 1..1. |
| C8 | Az interfész-megvalósításnál a `client`, `supplier` és `contract` együtt biztonságos. | Az importer mindhármat felhasználhatja. | `Order` megvalósítja a `Payable` interfészt. |
| C9 | A megjegyzés és a dokumentáció jegyzetként jelenik meg minden megjelölt elemen. | Az importer minden megjelölt elemhez külön jegyzetet készít. | A megjegyzés szövege az `Order` és a `Customer` jegyzetei között is ott van. |
| C10 | A **sztereotípia nem megy át**, mert ahhoz profil kellene. Saját annotációban tároljuk. | Az importer alkalmazott profilból dolgozik. | Az `Order` sztereotípia nélkül jelenik meg; ez várható. |
| C11 | Asszociációhoz nem tartozó attribútum aktor alatt elvész. Mi ilyet nem is írunk: az UML szerint aktornak nincs attribútuma. | Az importer átalakítása törli. | Nem szükséges. |
| C12 | A szignál attribútumai átmennek. | Az UML szerint megengedett (10.3); hogy az importer átviszi-e, az következtetés. | `PaymentReceived.amount` látszik. |

## 4. Viselkedési diagramok (az O feladathoz)

A program ezeket írja és olvassa. Az ellenőrzést a kézi mintákkal **és** a program saját exportjával is érdemes elvégezni (mintaprojekt, vagy a minták importja utáni export).

| ID | Feltevés | Alap | Ellenőrzés Modelióban |
|---|---|---|---|
| U1 | A use case `subject` hivatkozása elvész. | Az importer nem olvassa. | `usecase.xmi`: a `Place order` és a `Shop` között nincs kapcsolat. |
| U2 | Az `extend` feltétele elvész, az extension point megmarad. | Csak az `extensionLocation` értékét veszi át. | `Use coupon` → `Place order`, `discount` ponttal, feltétel nélkül. |
| S1 | Az átmenet **első** triggere megy át, a többi nem. | Az importer csak az elsőt nézi. | `state.xmi`: az `Open` utáni átmenet eseménye a `pay` hívás. Több triggernél exportkor figyelmeztetni kell. |
| S2 | A trigger külön `CallEvent`, `SignalEvent`, `TimeEvent` vagy `ChangeEvent` elemre mutat, amely a csomagban áll. | UML 2.5.1, 13.3; az importer is innen olvas. | Ugyanaz, mint S1. |
| S3 | A guard `guard="id"` attribútum, a szabály pedig `ownedRule` elemként áll az átmenetben. | Az Eclipse UML2 így tárolja. Az OMG szerint közvetlen `guard` elem is lehetne. | A guard szövege `total > 0`. |
| S4 | Az entry, do, exit és effect `OpaqueBehavior` elemként megy át. | Az importer ezt a formát képezi le. | `Open` belépő művelete `reserveItems()`. |
| S5 | A legfelső régióból egy lehet. | A Modelio állapotgépének egyetlen felső régiója van. | Több régiónál exportkor figyelmeztetni kell. |
| A1 | A csomópont egyetlen partícióhoz tartozhat. | Az importer a legbelsőt választja, és az lesz a tulajdonosa. | `activity.xmi`: `Call customer` a `Clerk` partícióban van. |
| A2 | Partíció: `group` elem, mellette `partition` és `inPartition` hivatkozás. | UML 2.5.1, 15.7.1 és 15.7.7. | Mindkét partíció megvan. |
| A3 | Az általános objektumcsomópont `CentralBufferNode` legyen, mert az `ObjectNode` absztrakt. | UML 2.5.1, 15.7.8 és 15.7.23. | Az `invoice` csomópont megvan. |
| A4 | Az él guardja `LiteralString`. | Az importer a szöveges értéket kéri. | `in stock` látszik az élen. |
| Q1 | A lifeline akkor kapcsolódik osztályhoz, ha a `represents` olyan `Property`, amelyből Modelióban példány lesz. Az Interaction saját attribútuma ilyen. | Az importer az Interaction attribútumait külön kezeli, és egy `locals` nevű együttműködésbe teszi. | `sequence.xmi`: a `cart` életvonal típusa `Order`. Tartalék: az osztály vagy egy együttműködés legyen a tulajdonos. |
| Q2 | Függvény csak `synchCall` üzenethez kapcsolódik. | Az importer feltétele. | Az `addItem` üzenet a függvényre mutat, az aszinkron `pay` nem. Exportkor figyelmeztetni kell. |
| Q3 | **A `signature` attribútum önmagában kevés lehet.** Az UML2 3.x-ben ez valószínűleg számított, csak olvasható érték, amelyet az üzenet végeinek eseményéből (`SendOperationEvent`, `SendSignalEvent`) képez. | A Modelio UML2 3.2–4.0 közötti könyvtárat kér, és saját exportja is ilyen eseményeket ír, `signature` értéket nem. A következmény általános ismereten alapul. | Ha Q2-nél az `addItem` sem kapcsolódik: az exportnak a két végponthoz ilyen eseményeket is kell írnia. Ezek az UML 2.4 óta nem léteznek, ezért ez külön dialektusdöntés. |
| Q4 | **Az elveszett és a talált üzenet kimarad.** | Az importer csak akkor készít üzenetet, ha a küldő és a fogadó vég is megvan. | Tartalék: a hiányzó véghez életvonal nélküli `MessageOccurrenceSpecification`, ezt az importer felismeri elveszett, illetve talált üzenetként. |
| Q5 | Az üzenet argumentumai elvesznek. | Az importer nem olvassa őket. | Az `addItem` argumentuma üres; ez várható. |
| Q6 | A `DestructionOccurrenceSpecification` nem biztos, hogy betölthető. | Az UML 2.4-ben jelent meg, a Modelio könyvtára régebbi metamodellt követ. | Az O feladat mintájával kell kipróbálni. |
| Q7 | A `loop` határai és az interakció-hivatkozás célja elvész. | Az importer az operandusnál csak a guardot olvassa, az `InteractionUse` célját nem. | Az O feladat mintájával kell kipróbálni. |
| Q8 | Interakcióhoz magától készül szekvenciadiagram, más elemhez nem. | Az importer csak itt hoz létre diagramot. | `sequence.xmi` után van megnyitható diagram. |
| Q9 | Az időrendet a `fragment` elemek sorrendje adja. | UML 2.5.1, 17.3.3.1. | Az üzenetek a mintabeli sorrendben állnak. |
| Q10 | A `covered` elég a fragmenteken; `coveredBy` értéket az életvonalra nem írunk. | Az UML-ben egy asszociáció két vége, az UML2 a másikat maga tölti ki. | Az exportunk importja után az `alt` doboz mindkét életvonalat lefedi. Ha nem: a `coveredBy` értéket is írni kell. |
| E1 | Az esemény nélküli `Call` és `Signal` trigger esemény-eleme hivatkozás nélkül, a `TimeEvent` `isRelative="true"` értékkel íródik ki. | UML 2.5.1, 13.3; a szöveg az „after (…)” belseje. | Időzített triggeres átmenet exportja: az átmeneten `1 day` esemény látszik. |
| E2 | Az `extend` feltétele, a régió guardja és az operandus határai `LiteralString` értékek. | Az UML 2.5.1 bármely `ValueSpecification` elemet enged. | `loop` operandus határaival exportálva; Q7 szerint a határ elveszhet. |
| E3 | Több partícióba tartozó csomópont `inPartition` listát kap. | UML 2.5.1, 15.7.7. | A1: csak a legbelső marad meg. |
| D1 | Az elrendezésünk nélküli fájlhoz a program maga készít diagramokat: csomagonként osztálydiagramot, egy use case diagramot, viselkedésenként egyet. 3000 csomópontnál nagyobb diagramot és 200-nál több diagramot nem készít. | Saját döntés, nem Modelio-feltevés. | A Modelióból visszaexportált fájl importja után a diagramok megvannak és olvashatók. |

## 5. Saját és Modelio-annotációk

| ID | Feltevés | Alap | Ellenőrzés Modelióban |
|---|---|---|---|
| K1 | A saját `eAnnotations` elemünk (`source="KUmlDesigner"`) nem zavarja az importot. | Általános Eclipse-bővítmény; a Modelio is ilyet használ. | A jelentésben nincs róla hiba. Próbáld ki elrendezéssel és anélkül is, ha az O feladat elkészült. |
| K2 | A Modelio a saját adatait `source="Objing"` annotációban, `contents` elemekben (név és alapérték) tárolja. | Az export és az import forrása. | A visszaadott, kompatibilitási kapcsolóval készült fájlban így szerepel. |
| K3 | Az `Objing` adatait csak akkor olvassa vissza, ha a gyökérben jelzi, hogy oda-vissza használatra készült. Mi ilyet nem írunk. | Az importer feltétele. | Nem szükséges. |

Az `Objing` annotációkból jelenleg a sztereotípiát olvassuk ki. A technikai azonosítókat eldobjuk, minden másról figyelmeztetés készül.

### A saját annotáció kulcsai

Csak akkor kerül a fájlba, ha az adat az UML-ben nem fejezhető ki.

| Kulcs | Jelentés |
|---|---|
| `stereotype` | sztereotípia |
| `name`, `visibility` | olyan elemé, amelynek az UML szerint nincs neve (öröklés, megjegyzés) |
| `navigability` | ha a tárolt forma nem adja vissza pontosan |
| `owner`, `index` | öröklés, megvalósítás és függőség helye a mi modellünkben, ha az XMI máshová teszi |
| `role` = `documentation` | a megjegyzés valójában az elem dokumentációja |
| `primitives` | mely beépített típusok vannak meg, ha nem mind az öt |
| `layout` | a `uml:Model` elemen: a diagramok a `.kuml` formátum JSON-jában (csak elrendezéssel együtt exportálva) |
| `ids` | a `uml:Model` elemen: a saját elemazonosítóink, `szám` + jel + `xmi:id`; `+`: az `xmi:id` importált azonosító, `-`: generált, `*`: a fájlba nem írt beépített típus neve |
| `order` | a `uml:Model` elemen: a gyökér gyerekeinek sorrendje |
| `context`, `specifies` | viselkedés: kontextus, ha nem a tulajdonosa; a megvalósított use case (a művelet `specification` attribútum) |
| `operation`, `body` | `OpaqueAction` művelete, `CallOperationAction` törzse |
| `parameter` | paraméter-csomóponttól eltérő objektumcsomópont paramétere |
| `replyTo` | a válaszüzenet melyik hívásra felel |
| `event`, `expression` | a `trigger` elemen: ami a trigger fajtájához az UML eseményében nem fér el |

---

## 6. Amit a mi importunk másképp ad vissza

- A beépített típusok az import után mindig a gyökér elejére kerülnek.
- Az alapérték típusa nem marad meg: minden érték szövegként (`LiteralString`) íródik ki.
- A segédelemek (multiplicitás, alapérték) `xmi:id` azonosítója nem őrződik meg, a modellelemeké igen.
- `Component` → osztály, `Usage`, `Abstraction`, `Realization` → függőség, sztereotípiával és figyelmeztetéssel.
- Külső fájlra mutató hivatkozást a program sosem nyit meg. A szabványos primitív típusokat név alapján ismeri fel, a többiről figyelmeztet.
