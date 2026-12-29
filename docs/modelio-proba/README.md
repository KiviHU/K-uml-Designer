# Modelio-próba

Kb. fél óra. A cél: kiderüljön, mit olvas be a Modelio a program XMI-fájljaiból, és mit ad vissza. A próbát a Modelio 6.2.0-s kiadásához terveztük.

| Fájl | Mire való |
|---|---|
| `proba.kuml` | az eredeti projekt, ezt a K-uml Designerben nyisd meg összehasonlításhoz |
| `1-omg.xmi` | ugyanez exportálva, OMG UML 2.4.1 változat |
| `2-eclipse.xmi` | ugyanez, Eclipse UML2 változat |
| `3-omg-elrendezes-nelkul.xmi` | csak akkor kell, ha az 1. nem töltődik be |
| `4-ritka-elemek.xmi` | `loop`, elveszett üzenet, megszűnő életvonal; ezeknél várható hiba |
| `ritka-elemek.kuml` | a 4. fájl eredetije |

## Lépések

1. Hozz létre Modelióban egy **üres** projektet, és a modell gyökerén jobb gombbal keresd meg az XMI-importot. Töltsd be az `1-omg.xmi` fájlt.
2. Mentsd el vagy fényképezd le az import végén látható **jelentést**. Ez a legfontosabb.
3. Menj végig a lenti listán.
4. Exportáld a modellt Modelióból XMI-be, UML 2.4.1 formában. Ha van kompatibilitási kapcsoló, készíts egy fájlt vele és egyet nélküle.
5. **Új, üres** projektben töltsd be a `2-eclipse.xmi` fájlt. Itt elég a jelentés, és az, hogy ugyanaz látszik-e.
6. **Új, üres** projektben töltsd be a `4-ritka-elemek.xmi` fájlt. Itt is elég a jelentés.
7. A Modelióból exportált fájlt importáld a K-uml Designerbe, és nézd meg, értelmesek-e a diagramok.

Ha az 1. és a 2. fájl sem töltődik be, próbáld ki a 3.-at, és állj meg: a jelentésből már javítható.

## Mit kell látni (`1-omg.xmi`)

A diagramok **nem** jönnek át, mert az XMI-ben csak a modell van. A modellfában kell keresni. Kivétel a szekvenciadiagram: azt a Modelio várhatóan magától elkészíti.

Írd mögé: jó / hibás (mi látszik helyette) / nem próbáltam. A zárójeles jel a részletes táblázat sora: [xmi-modelio.md](../xmi-modelio.md).

**Classes csomag**

- [ ] Öt csomag látszik: `Classes` (benne `types`), `UseCases`, `States`, `Activities`, `Interactions` (F1)
- [ ] `Order.tags` típusa a Modelio saját `string` típusa (C1)
- [ ] `types/Money.amount` típusa: `Real`, vagy üres? (C2)
- [ ] Az `Item` osztály *Leaf* jelölésű (C3)
- [ ] A `contains` kompozíció, a `places` nyila az `Order` felé mutat (C4, C5)
- [ ] `Order` örököl a `Document` osztálytól, és megvalósítja a `Payable` interfészt (C8)
- [ ] `Order.status` alapértéke `Open` (F7)
- [ ] `PaymentReceived.amount` látszik (C12)
- [ ] A megjegyzés szövege az `Order` és a `Customer` alatt is ott van (C9)

**UseCases csomag**

- [ ] `Place order` tartalmazza (include) a `Pay` esetet, a `Use coupon` pedig kiterjeszti (extend) (U2)
- [ ] `Shopper` és `Place order` össze van kötve, `Member` a `Shopper` leszármazottja

**States csomag** (`Order` osztály alatt: `Order lifecycle`)

- [ ] `Open` belépő művelete `reserveItems()` (S4)
- [ ] Az `Open` utáni átmenet eseménye a `pay` hívás (S1, S2)
- [ ] A `Delivery` felé vezető átmenet guardja `total > 0` (S3)
- [ ] A `Packed` → `Sent` átmenet eseménye `1 day` (E1)

**Activities csomag** (`Checkout`)

- [ ] `Shop` és `Clerk` partíció, a `Call customer` a `Clerk` alatt (A1, A2)
- [ ] Az `invoice` csomópont megvan (A3)
- [ ] Az egyik él guardja `in stock` (A4)

**Interactions csomag** (`Add item`)

- [ ] Van megnyitható szekvenciadiagram (Q8)
- [ ] A `cart` életvonal típusa `Order` (Q1)
- [ ] Az `addItem` üzenet az `Order` osztály függvényére mutat (Q2, Q3)
- [ ] Az üzenetek sorrendje: `addItem`, válasz, `pay`, `Paid` (Q9)
- [ ] Az `alt` doboz mindkét életvonalat lefedi (Q10)

**Várható veszteség, nem hiba:** az `Order` «entity» sztereotípiája, a `Use coupon` feltétele, a `Shop` és a use case-ek kapcsolata, az `addItem` argumentuma, az aszinkron `pay` üzenet kapcsolata a függvénnyel.

## Mit kérünk vissza

1. az import jelentései,
2. a kipipált lista, a hibáknál egy mondattal vagy képernyőképpel,
3. a Modelióból exportált XMI-fájlok,
4. a Modelio pontos verziószáma.
