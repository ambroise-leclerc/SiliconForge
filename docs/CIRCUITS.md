# Composants et circuits — format 1

Un **composant** est un type de pièce (LED, résistance, bouton…) décrit dans
`components/<type>/component.json`. Un **circuit** est un montage sur plaque d'essai décrit dans
`circuits/<nom>.json` : la puce, les composants posés sur des trous et les fils. Les deux formats
sont validés par un JSON Schema Draft 7 (`schemas/component.schema.json`,
`schemas/circuit.schema.json`), puis par des contrôles de cohérence en C++. Les schémas, les
composants de `components/` et les circuits de `circuits/` sont embarqués par CMake : une
installation ne dépend pas du répertoire source. La décision est décrite dans
l'[ADR 0005](adr/0005-composants-et-circuits.md).

L'édition du circuit dans l'interface (épique #116) est décidée dans
l'[ADR 0013](adr/0013-editeur-de-circuit.md) ; sa charte de design et son architecture sont dans
[CIRCUIT-EDITOR.md](CIRCUIT-EDITOR.md).

Pour composer un montage, il n'est pas nécessaire d'écrire ce JSON : le
[guide de l'éditeur](CIRCUIT-EDITOR.md#guide-dutilisation) montre comment poser, câbler, régler et enregistrer dans la
fenêtre. Ce document décrit le format, pour qui lit, écrit à la main ou génère un fichier.

Le circuit est calculé en C++ par un modèle électrique (`circuit::Circuit`) : l'interface et le banc de test
voient le même. Six circuits sont fournis : `arduino-demo` (par défaut), `seven-segment`, `led-buttons`, `bench-demo` (alimentation, charge et multimètre), `generator-demo` (générateur de signaux sur A0) et `rc-demo` (un condensateur qui se charge sur A0). `attiny424-demo` et `atmega2560-demo` portent une autre puce
(`chip.mcu`) : choisir l'un de ces circuits change de microcontrôleur.

```sh
siliconforge --circuit seven-segment firmware/prebuilt/counter.hex   # un circuit embarqué, par son nom
siliconforge --circuit circuits/mon-montage.json firmware.hex       # ou un fichier
siliconforge --circuit none firmware.hex                             # plaque nue
```

Le circuit choisit son microcontrôleur (`chip.mcu`) sauf si `--mcu` est donné. Dans l'interface, la liste
**Circuit**, le bouton **Load circuit…** ou le dépôt d'un fichier JSON changent de circuit ; un circuit invalide est
signalé avec le chemin JSON de la faute. Un microcontrôleur autre que celui du circuit reçoit une plaque nue.

## Trous de la plaque

| Notation | Emplacement |
| --- | --- |
| `e6` | Bande de bornes : rangée `a` à `j`, puis colonne à partir de 1 |
| `T+12`, `T-12` | Rails d'alimentation du haut (5 V et masse), colonne 12 |
| `B+3`, `B-3` | Rails d'alimentation du bas |

Les rangées `f` à `j` d'une colonne sont reliées entre elles, de même que les rangées `a` à `e`.
La puce est à cheval sur le canal central : ses broches 1 à n/2 occupent la rangée `e` à partir de
`chip.column`, les autres la rangée `f` en sens inverse.

### Points de connexion

Partout où un trou est accepté (`at`, `from`, `to`), un **point** l'est aussi : un trou de la plaque, ou un point de la
carte qui porte la puce, écrit `@` suivi de son nom (`@D13`, motif `^@[A-Za-z0-9+_-]{1,16}$`). `parsePoint` lit les deux
notations ; `circuit::resolve(circuit, point)` rend le trou qu'un point désigne. Sur une carte enfichable, un point est
le trou sous la patte de la puce (et se comporte comme lui : il est occupé) ; les cartes autonomes (story suivante) auront
leurs propres nœuds.

### Formats de plaque

`board` accepte, en plus de `columns`, trois champs facultatifs. Un circuit qui n'en a aucun est lu et dessiné comme avant.

| Champ | Valeurs | Rôle |
| --- | --- | --- |
| `layout` | `full` (défaut), `half`, `mini` | `full` : deux paires de rails, toute longueur ; `half` : 30 colonnes et rails ; `mini` : 17 colonnes, sans rails |
| `rails` | `both`, `top`, `bottom`, `none` | Les rails qui existent (`both` par défaut, `none` pour `mini`) ; seule une plaque `full` les choisit |
| `railSplit` | booléen | Les rails sont coupés au milieu, comme sur les longues plaques : deux nets chacun, dessinés et étiquetés séparément. **Le simulateur impose le potentiel des deux moitiés** (les rails sont l'alimentation) : une moitié non reliée n'est pas « morte » comme sur une vraie plaque |

Un trou de rail sur une plaque qui n'a pas ce rail est refusé avec son pointeur (`/wires/0/to`, « The board has no rail
there »). `{"op":"setBoard","board":{"columns":17,"layout":"mini"}}` change le format ou la longueur : l'opération est
refusée si un composant ou un fil a un point qui n'existe plus, ou si la puce ne tient plus (`/chip/column`) ;
l'inspecteur la fait glisser jusqu'à la dernière colonne où elle tient, et l'erreur les **nomme tous** (« 4 parts do not fit :
led-2, led-3, wire-a, wire-b »). Dans une carte `New circuit`, le support se choisit après le microcontrôleur ; l'inspecteur de la puce
le change, liste les pièces qui ne tiennent plus et propose **Remove them and switch** (un `batch`, annulé d'un seul
geste).

## Cartes

Une **carte** porte la puce : un adaptateur enfiché dans la plaque aujourd'hui, une carte autonome (Uno, Mega) ensuite.
`boards/<id>/board.json` (validé par `schemas/board.schema.json`, embarqué comme `components/`) et `boards/<id>/render.js`.

```json
{
  "formatVersion": 1,
  "id": "breakout-soic14",
  "name": "SOIC-14 breakout",
  "mcu": ["attiny424"],
  "mount": "plug-in",
  "size": [7, 3],
  "points": [{"name": "1", "pin": 1, "at": [0, 0]}, {"name": "14", "pin": 14, "at": [0, 2]}],
  "catalog": {"category": "boards", "keywords": ["adapter", "breakout", "soic"]}
}
```

| Champ | Rôle |
| --- | --- |
| `mcu` | Les microcontrôleurs que la carte porte |
| `mount` | `plug-in` : ses points occupent des trous à partir de `chip.column` ; `standalone` : posée à côté de la plaque, reliée par des fils (story suivante) |
| `size`, `points[].at` | Géométrie en pas de 2,54 mm. Sur une carte enfichable, `at` est `[décalage de colonne, 0 ou 2]` : 0 pour la rangée `e`, 2 pour la rangée `f` (la rangée des pattes, de l'autre côté du canal) |
| `points[].pin` ou `.net` | La broche du boîtier reliée, ou un potentiel fixe (`5V`, `3V3`, `2V5`, `1V8`, `GND`) |
| `points[].internal` | Un nœud de la carte sans connecteur, pour ses composants soudés : un nœud à lui, une broche du boîtier qui n'atteint aucun connecteur (`pin`) ou une alimentation de la carte (`net`). Un fil ne peut pas y aboutir |
| `banks` | Facultatif : la tension que la carte donne à des banques d'E/S de la puce (`{"3": 1.8}`), pour un FPGA dont les broches disent leur banque. Refusé pour une banque que la puce n'a pas (`/banks/7`) |

`BoardLibrary` (`Description.hpp`) charge et valide : chaque `pin` existe dans le boîtier de chaque microcontrôleur
porté (`/points/3/pin`), aucun nom ni emplacement en double (`/points/5/name`, `/points/6/at`), tout point dans `size`.
Un circuit choisit sa carte par `chip.board` ; sans lui, l'adaptateur implicite de la liste des broches du boîtier est
conservé (`circuits/attiny424-demo.json` est valide tel quel). `sf.boards(mcu)` rend les cartes d'un microcontrôleur à la
page, et `Circuit::view()` donne la carte de la puce (`chipBoard`) que la vue dessine sous elle.

### Carte autonome : l'Arduino Mega 2560 (#130)

Une carte `mount: "standalone"` est posée **à côté de la plaque** et reliée par des fils. `boards/mega2560/board.json`
est généré par `tools/boards/mega2560.py` (les 82 connecteurs du format Mega : `D0`…`D53`, `A0`…`A15`, `5V`, `3V3`,
`GND` ×4, `VIN`, `RESET`, SCL/SDA, AREF, et les points internes) : relancer l'outil plutôt que d'éditer le JSON.

| Champ du circuit | Rôle |
| --- | --- |
| `chip.board` | `mega2560`. Sans `chip.column` : la carte n'est pas enfichée |
| `chip.at` | `[x, y]` en pas de trou (2,54 mm), coin haut gauche de la carte dans le repère de la plaque. Par défaut au-dessus de la plaque (x 0, y −(hauteur + 1)) ; refusé si la carte recouvre la plaque |
| `board` | Facultatif : une carte seule, sans plaque, est un circuit valide (`sf.circuit.create` avec `"breadboard": false`) |
| `@D13`, `@GND` | Les points de la carte, acceptés où un trou l'est : extrémité d'un fil. Un composant ne se pose pas sur un point |

Règles du modèle :

- **Un fil par connecteur** (les connecteurs sont femelles) ; un fil dont une extrémité est un point de carte mesure au
  plus 60 pas. Un second fil sur le même point est refusé : `@D2: one wire per connector`.
- Les points `GND` sont reliés au rail de masse du modèle, et les points au potentiel de la puce à son rail
  d'alimentation (toujours alimentés, même rail coupé en deux) : `5V` à côté d'un ATmega2560, `3V3` à côté d'un FPGA
  (#343). L'autre potentiel de la carte (`3V3` de la Mega, `5V` d'une Tang Nano) est imposé sur son point ; `VIN`
  n'est pas alimenté. Un point sans broche ni potentiel est un nœud privé.
- Les composants embarqués s'écrivent `board:<id>` : la LED **L** (D13 par 1 kΩ), la LED d'alimentation et le quartz de
  16 MHz (`y-clock`, entre les nœuds internes `XTAL1` et `XTAL2` ; dessiné seulement : l'horloge vient de la description
  du microcontrôleur). La vue sert ces composants dans `chipBoard.components`, que le module de dessin lit. Leurs états
  (`board:led-l`, `board:led-pwr`) sont ceux d'un composant et allument le dessin de la carte.
- Les gabarits de départ sont câblés depuis `@broche` et `@GND` vers la plaque (`Starters.cpp`, `standaloneLegs`).
- `firmware/src/blink_mega.c` et l'exemple `blink_mega` : la LED L clignote à 1 Hz sans rien sur la plaque.

### Ajouter une carte

1. Créer `boards/<id>/board.json` (le répertoire est l'`id`), avec ses points et leur broche.
2. Ajouter `boards/<id>/render.js`, qui s'enregistre par `SiliconForge.boards.define(id, {create(ctx, board)})` et dessine
   la carte sous la puce ; `ctx.at` donne la position de chaque point par son nom. Une carte autonome reçoit aussi
   `ctx.box` (son rectangle), `ctx.reset()` (le bouton RESET) et `ctx.set(id, état, valeur)` pour agir sur un composant
   soudé (une touche tenue : `set("s1", "pressed", 1)`), et rend `{update(state)}` pour ses LED. Les noms de la
   sérigraphie portent la classe `bb-silk` (masquée de loin, sauf `bb-silk-ten`) ; les couleurs sont des variables CSS.
3. Relancer CMake : les fichiers sont embarqués et la carte validée au premier usage de la bibliothèque (`[board]`).

## Circuit

```json
{
  "formatVersion": 1,
  "name": "Arduino demo",
  "board": {"type": "breadboard", "columns": 30},
  "chip": {"mcu": "atmega328p", "column": 6},
  "components": [
    {"id": "r-d13", "type": "resistor", "at": {"a": "h15", "b": "h22"}, "properties": {"resistance": 220}},
    {
      "id": "led-d13", "type": "led", "at": {"anode": "f22", "cathode": "f23"},
      "properties": {"color": "red", "forwardVoltage": 1.8}, "view": {"offset": [16, -40]}
    }
  ],
  "wires": [
    {"from": "j23", "to": "T-23", "color": "black"}
  ]
}
```

- `id` identifie le composant dans les tests et l'interface (`led-d13`, `button-d2`).
- `at` associe chaque borne du type à un trou. La broche du MCU n'est pas écrite : elle se déduit
  des trous et des fils.
- `properties` ne contient que les valeurs qui diffèrent des valeurs par défaut du type.
- `view` regroupe des indications de dessin, sans effet sur le comportement.
- Un fil peut porter un `id` (`wire-3`), unique parmi les composants et les fils. À la lecture, un fil qui n'en a
  pas reçoit `wire-<rang>` (à partir de 1), ou, si ce nom est déjà pris, le plus petit `wire-<n>` libre avec `n`
  supérieur au nombre de fils ; il le garde ensuite, même quand un autre fil est supprimé (ADR 0013, décision 4).

L'éditeur enregistre un circuit sous cette forme (`circuit::format`, #126) : deux espaces d'indentation, un membre du
circuit par ligne, les clés dans l'ordre du schéma (les bornes de `at` dans l'ordre où le type les déclare, les autres
clés par ordre alphabétique), un composant ou un fil par ligne quand il tient en 120 colonnes, sinon ses membres sur les
lignes suivantes, autant par ligne qu'il en tient, et sans l'`id` qu'un fil retrouverait à la lecture (`wire-<rang>`).
Réenregistrer un circuit sans le modifier ne change pas un octet. Les circuits écrits à la main avant l'éditeur
(`arduino-demo.json`, `led-buttons.json`...) suivent déjà cette forme.

Contrôles après le schéma, chacun signalé avec le JSON Pointer de la valeur en cause :

| Contrôle | Exemple de chemin |
| --- | --- |
| Puce sur la plaque | `/chip/column` |
| Identifiants uniques | `/components/4/id` |
| Type de composant connu | `/components/0/type` |
| Borne inconnue, borne non posée | `/components/2/at/gate`, `/components/6/at` |
| Trou hors de la plaque | `/components/1/at/b`, `/wires/0/to` |
| Empreinte non respectée (rangée, écartement) | `/components/1/at` |
| Fil plus long que le `maximum` du type `wire` | `/wires/3` |
| Composant dans un rail d'alimentation (seuls les fils y vont) | `/components/1/at/b` |
| Trou déjà occupé | `/wires/0/from` |
| Propriété inconnue, de mauvais type ou hors bornes | `/components/1/properties/resistance` |

## Composant

```json
{
  "formatVersion": 1,
  "type": "led",
  "name": "LED",
  "terminals": [{"name": "anode"}, {"name": "cathode"}],
  "properties": {
    "color": {"type": "string", "default": "red", "enum": ["red", "green", "yellow", "blue"]},
    "forwardVoltage": {"type": "number", "unit": "V", "default": 1.8, "minimum": 0.5, "maximum": 5.0},
    "nominalCurrent": {"type": "number", "unit": "A", "default": 0.01, "minimum": 0.0001, "maximum": 1.0}
  },
  "footprint": {"kind": "span", "minimum": 1, "maximum": 3, "description": "Legs 2.54 mm apart, splayed up to three holes."},
  "model": {"elements": [{"type": "led", "between": ["anode", "cathode"]}]},
  "state": {"brightness": {"type": "number", "minimum": 0, "maximum": 1, "default": 0}}
}
```

- **`terminals`** : les bornes. `role: "bus"` et `bus` (par exemple `spi.sck`) sont réservés aux
  futurs écrans.
- **`properties`** : valeurs réglables par circuit, de type `number` (avec `unit`, `minimum`,
  `maximum`), `string` (avec `enum` facultatif) ou `boolean`. `default` est obligatoire.
- **`footprint`** : l'empreinte au pas de la plaque.

  | `kind` | Signification |
  | --- | --- |
  | `free` | Bornes dans des trous quelconques, rails compris (fil) ; `maximum` facultatif : longueur maximale en pas, avec deux bornes |
  | `span` | Deux bornes dans la même rangée, écartées de `minimum` à `maximum` trous |
  | `fixed` | Chaque borne à un décalage `[colonne, rangée]` ; le composant peut être retourné le long de la rangée |

  `description` (facultatif) explique ces limites. La longueur d'un fil est mesurée en ligne droite, en pas de
  2,54 mm : les colonnes, et verticalement les rangées comme sur une vraie plaque (rails à un pas l'un de l'autre et à
  deux pas des bandes, canal central de deux pas). Limites des dipôles fournis :

  | Type | Empreinte | Limites | Justification |
  | --- | --- | --- | --- |
  | `resistor` | `span` | 2 à 12 trous | Pattes axiales pliées au ras du corps, ou tendues |
  | `led` | `span` | 1 à 3 trous | Pattes au pas de 2,54 mm, écartables |
  | `crystal` | `span` | 1 à 2 trous | Boîtier HC-49, pas de 4,88 mm |
  | `push-button` | `span` | 2 trous exactement | Bouton tactile 6 mm, rigide |
  | `wire` | `free` | 24 pas au plus (6 cm) | Fil de liaison, rails compris |
  | `bench-supply` | `fixed` | bornes à 2 colonnes | Une voie d’alimentation de banc (#62) |
  | `variable-load` | `span` | 2 à 12 trous | Résistance que l’essai change en cours de route (#62) |
  | `multimeter` | `fixed` | bornes à 2 colonnes | Voltmètre continu, sans courant prélevé |
  | `signal-generator` | `fixed` | bornes à 2 colonnes | Une voie de générateur de signaux (#63) |
  | `capacitor` | `span` | 1 à 3 trous | Condensateur à pattes radiales (#136) |
  | `inductor` | `span` | 2 à 8 trous | Inductance axiale (#136) |
  | `rgb-led` | `fixed` | 4 colonnes | LED RGB : trois LED à borne commune (#131) |
  | `buzzer` | `span` | 3 à 4 trous | Buzzer actif ou passif (#131) |
  | `diode` | `span` | 3 à 5 trous | Diode axiale (#137) |
  | `transistor-npn`, `transistor-pnp`, `mosfet-n`, `bjt`, `mosfet` | `fixed` | 3 colonnes | Boîtier TO-92 (#131, #137) |
  | `slide-switch` | `fixed` | 3 colonnes | Inverseur à glissière (#132) |
  | `dip-switch-2`, `dip-switch-4`, `dip-switch-8` | `fixed` | 2, 4 ou 8 colonnes sur deux rangées | Interrupteurs DIP, un dessin pour les trois (#132) |
  | `keypad-4x4` | `fixed` | 8 colonnes | Clavier matriciel de 16 touches (#132) |
  | `rotary-encoder` | `fixed` | 5 colonnes | Encodeur rotatif à poussoir (#132) |
  | `photoresistor`, `thermistor-ntc` | `span` | 1 à 3 trous | Capteurs de lumière et de température (#132) |
  | `tft-kmrtm28028` | `fixed` | 9 colonnes | Module TFT 2,8" 240 × 320, ILI9341, SPI (#64) |
  | `tft-mcufriend` | `fixed` | 15 colonnes | Shield TFT 3,5" 320 × 480, ILI9481, bus parallèle 8 bits (#64) |

- **`model`** : le comportement électrique, comme une liste d'éléments reliant des bornes. Un
  composant simple a un élément ; un afficheur 7 segments en aura huit de type `led`, nommés.

  | Élément | Bornes (`between`) | Propriétés lues | État |
  | --- | --- | --- | --- |
  | `wire` | 2 | — | — |
  | `resistor` | 2 | `resistance` | — |
  | `led` | anode, cathode | `forwardVoltage` (ou `<nom>ForwardVoltage` pour un élément nommé), `nominalCurrent` | `brightness` (nombre) |
  | `switch` | 2 | — | `pressed` (booléen) |
  | `potentiometer` | extrémité, curseur, extrémité | `resistance` | `position` (nombre) |
  | `capacitor` | 2 | `capacitance` (F), `esr` (Ω) | `voltage`, `current`, `charge` (nombres) |
  | `inductor` | 2 | `inductance` (H), `resistance` (Ω, le bobinage) | `current`, `voltage` (nombres) |
  | `buzzer` | 2 | `resistance` (Ω), `resonance` (Hz), `kind` (texte, `active` ou `passive`) | `frequency` (Hz), `sounding` (booléen), `level` (nombre) |
  | `first-order` | 2, sans effet électrique | `timeConstant` (s) | `value`, `target` (nombres) |

  `capacitance`, `inductance` et `timeConstant` ont un minimum au-dessus de zéro. Un élément `first-order` ne relie pas
  ses bornes : sa valeur rejoint `target` avec la constante de temps `timeConstant` (temps de réponse d’un capteur,
  persistance d’un afficheur, inertie d’un moteur), sans que le composant écrive son intégration.

  Un élément `led` peut porter `swapWhen`, le nom d'une propriété qui inverse anode et cathode quand elle est vraie,
  ou qu'elle vaut `anode` (afficheur ou LED RGB à anode commune). Un élément `bjt` ou `mosfet` peut fixer sa
  `polarity` pour un type qui n'en a qu'une. Une propriété `deprecated` reste lue dans les anciens circuits et n'est
  pas montrée. Une LED peut aussi déclarer l'état `current` (ampères) et un potentiomètre
  l'état `voltage` (tension du curseur) : le modèle les renseigne.

  Une liste vide décrit une pièce seulement dessinée (quartz). Quand un modèle a plusieurs
  éléments, chacun porte un `name` et son état est préfixé : `a.brightness`.
- **`state`** : ce que le composant expose à l'interface et aux tests. `unit` ou `values` (les mots d'un état numérique
  à choix) le font écrire sous **Readings** dans l'inspecteur. `interactive: true` marque
  ce que l'utilisateur modifie (appui, position). Le type `bytes` est réservé aux états binaires
  volumineux (mémoire d'image d'un écran).
- **`catalog`** (facultatif) : comment le catalogue de l'éditeur range, cherche et montre le type ; voir
  [Catalogue](#catalogue).

## Catalogue

Le catalogue de l'éditeur de circuit ([ADR 0013](adr/0013-editeur-de-circuit.md), décision 9) est construit à partir
de `components/` : un type y apparaît dès que son répertoire existe, sans autre déclaration. Son entrée `catalog` le
range et le montre :

```json
"catalog": {
  "category": "passives/resistors",
  "keywords": ["resistance", "résistance", "ohm", "pull-up", "pull-down"],
  "common": 2,
  "placement": {"a": "h1", "b": "h6"},
  "presets": [
    {"label": "220 Ω", "properties": {"resistance": 220}},
    {"label": "10 kΩ", "properties": {"resistance": 10000}}
  ]
}
```

| Champ | Rôle |
| --- | --- |
| `category` | Obligatoire. Une catégorie de `components/catalog.json`, ou l'une de ses sous-catégories (`opto`, `opto/leds`) : deux niveaux au plus |
| `keywords` | Termes de recherche : synonymes, références (« HD44780 »), termes français, usages (« pull-up ») |
| `common` | Rang dans la barre des composants courants, à partir de 1. Absent : pas dans la barre |
| `placement` | Les trous d'une pose de référence, toutes les bornes nommées : la vignette et la forme initiale du fantôme |
| `presets` | Variantes proposées à la pose : un libellé et des valeurs de propriétés (valeurs usuelles d'une résistance, couleurs d'une LED) |

`validateComponent` vérifie, avec le pointeur JSON de la faute, que la catégorie existe, que `placement` nomme toutes
les bornes, une par trou, et respecte l'empreinte comme un circuit (même rangée et écart d'un `span`, décalages d'un
`fixed`, longueur d'un `free`), et que chaque variante ne règle que des propriétés déclarées, du bon type et dans
leurs bornes. Un type sans `catalog` reste valide : il est rangé dans la catégorie `uncategorized`, ajoutée en dernier
à la liste, et le test `The built-in catalog files every type` refuse qu'un type embarqué y soit.

`components/catalog.json`, validé par `schemas/catalog.schema.json`, est la liste ordonnée des catégories : un `id`,
un libellé anglais (`label`), une ligne de `description`, et des `subcategories` de même forme. Composants courants,
dans l'ordre : fil, résistance, LED, bouton poussoir, potentiomètre.

| Catégorie | Sous-catégories | Types |
| --- | --- | --- |
| `passives` | `resistors`, `capacitors`, `others` | `resistor` ; `capacitor` ; `crystal`, `inductor` |
| `opto` | `leds`, `displays` | `led` ; `seven-segment`, `lcd1602`, `lcd1602-i2c`, `tft-kmrtm28028`, `tft-mcufriend` |
| `inputs` | `buttons`, `knobs`, `sensors` | `push-button` ; `potentiometer` |
| `outputs` | `sound`, `motion`, `power` | — |
| `logic` | — | — |
| `communication` | — | — |
| `connections` | `wires` | `wire` |
| `instruments` | — | `bench-supply`, `multimeter`, `signal-generator`, `variable-load` |

`circuit::Library::catalog()` rend le catalogue d'une bibliothèque, `sf.catalog()` le sert à la page et
`window.siliconForge.catalog()` le garde en cache :

```json
{
  "categories": [{"id": "passives", "label": "Passives", "description": "…", "subcategories": [{"id": "resistors", "label": "Resistors", "description": "…"}]}],
  "types": [{"type": "resistor", "name": "Resistor", "description": "", "catalog": {"category": "passives/resistors", "…": "…"},
             "terminals": [{"name": "a"}, {"name": "b"}], "properties": {"resistance": {"…": "…"}}, "footprint": {"kind": "span", "…": "…"}}]
}
```

Les types sont triés par catégorie, dans l'ordre du catalogue (une catégorie avant ses sous-catégories), puis par nom.
Un type sans `catalog` y porte `"catalog": {"category": "uncategorized"}` et une `description` vide quand il n'en a pas.

**Vignettes.** `SiliconForge.components.preview(type, properties, options)` (`ui/breadboard.js`) rend une promesse d'un
`<svg>` autonome : le `render.js` du type dessine le composant sur sa `placement`, avec les valeurs par défaut de ses
propriétés remplacées par `properties`, puis la vue est cadrée sur ce qui a été dessiné, avec 4 px de marge (`width`
et `height` en donnent la taille naturelle). `options.state` est passé à `update` (`{brightness: 1}` : la LED allumée) ;
`options.holes: true` dessine en dessous les trous de plaque couverts, en `--panel-edge`, pour l'échelle. Le module
reçoit le contexte de la plaque (`el`, `layer`, `at`, `hole`, `pitch`, `glow`, `probe`, `instrumentTag`) avec des
interactions neutres (`set`, `capture`, `screen`, `floating`, `refit`, `plate`, `netLabel`, `wireColor`) : rien de ce
qu'il fait n'atteint le circuit. La vignette n'est pas interactive (`pointer-events: none`, aucun `tabindex`) et porte
le nom du type comme `aria-label`. Un type absent du catalogue, sans `placement` ou sans `render.js`, ou dont le module
lève une exception, donne une vignette de repli (un carré arrondi avec les initiales du type, `data-fallback`) et un
avertissement dans la console.

## Modèle électrique

- Les rangées `f` à `j` d'une colonne, les rangées `a` à `e`, et chaque rail forment un nœud ; les fils et les
  boutons appuyés les réunissent en nets.
- Sources idéales : rails `+` (5 V) et `−` (0 V), sondes posées depuis l'interface ou le banc, alimentation de
  laboratoire. Une **sortie du MCU** est son rail derrière une résistance de sortie (voir ci-dessous).
- Entre les nets : résistances, deux moitiés de potentiomètre, résistance de rappel de 35 kΩ d'une entrée qui
  l'active, et les éléments non linéaires (LED, diodes, transistors).
- **Éléments non linéaires** (#137). Le système est résolu par Newton-Raphson (1 µV, 1 nA, 50 itérations au plus,
  `gmin` de 1 pS par jonction, gmin stepping en cas d'échec (`gmin` à 1 mS, ramené à 1 pS par paliers de deux décades, puis directement à 1 pS), diagnostic `not-converged` si rien
  n'y fait). `led` et `diode` suivent l'équation de Shockley avec leur résistance série (ramenée à 30 % de `forwardVoltage / nominalCurrent` au plus, pour toute jonction : une pièce de puissance garde un vrai courant de saturation) ; `forwardVoltage` est la tension
  directe **au courant `nominalCurrent`** (le courant d'une LED n'est donc plus `(V − Vf) / R` : une LED rouge de
  1,8 V à 10 mA derrière 220 Ω sur une broche à 25 Ω prend 12,9 mA, pas 14,2). La famille d'une diode (`kind` :
  `silicon`, `schottky`, `zener`) fixe le facteur d'idéalité (1,0 ; 1,05) et la résistance série (0,5 Ω ; 0,2 Ω ; 5 Ω) ;
  une Zener conduit 5 mA à `breakdownVoltage`. `bjt` suit Ebers-Moll (`gain`, `reverseGain`, `saturationCurrent`,
  `polarity` `npn` ou `pnp`) : bloqué, linéaire (Ic = β·Ib) ou saturé (`region` de l'état : 0, 1, 2). `mosfet` suit le
  niveau 1 de Shichman-Hodges (`threshold`, `transconductance` K, `polarity` `n` ou `p`) : le courant de saturation est
  K/2·(Vgs − Vth)², avec la diode de structure. Le courant d'une LED au-delà de deux fois `nominalCurrent` porte
  `overdriven`. Sont ajoutés : les composants `diode`, `bjt` et `mosfet` (catégorie « Semiconductors »).
- **Broches du MCU** (#137). Une sortie est une source de Thévenin : son rail derrière `outputResistanceHigh` ou
  `outputResistanceLow` (champ facultatif `electrical` de `mcus/*.json`, 25 Ω sans lui). Le courant de chaque broche
  se lit par `circuit.pinCurrent("D13")` et alimente le diagnostic `pin-overcurrent` (20 mA, 40 mA). `circuit.portCurrents()` en donne la somme par port, ce que
  les broches fournissent à part de ce qu’elles absorbent ; pour une puce dont la description range les broches en
  banques d’E/S (un FPGA), la somme est par banque (#304). L’état envoyé à la page porte `amps` sur chaque broche et
  `ports` (`port`, `bank`, `sourced`, `sunk`, en ampères ; `bank` vrai quand `port` est le numéro d’une banque), et l’inspecteur de la puce les affiche. Ce sont les valeurs de
  l’instant, non la moyenne de la trame ; aucun diagnostic ne porte encore sur la somme d’un port. Un court-circuit est
  un courant au-delà de `pinCurrentLimit` (40 mA) alors qu'un rail, une sonde ou une autre sortie tient le net à une autre tension (une alimentation réglable en tension n'entre pas dans ce test : le courant de la broche est alors signalé par `pin-overcurrent`). Les entrées
  ont des **diodes de protection** vers les rails, prises en compte dès qu'une tension dépasse un rail de 0,4 V (sauf si une source idéale tient le net de la broche : sa tension est alors imposée et le courant des diodes n'est pas calculé ; à travers 1 Ω ou plus, il l'est) : 9 V à
  travers 10 kΩ se lit un seuil de diode au-dessus de 5 V. Les résistances de sortie sont les pentes des courbes
  « I/O Pin Output Voltage vs. Sink/Source Current » des fiches, lues à 5 V, 25 °C et 20 mA, à environ 1 Ω près :

  | Puce | État haut / bas (Ω) lu | Retenu dans `mcus/*.json` | Fiche et figures |
  | --- | --- | --- | --- |
  | ATmega328P | 26 / 23 | 25 / 25 | Atmel 7810D-AVR-01/15, figures 29-8 et 29-10 |
  | ATmega2560 | 26 / 23 | 26 / 23 | Atmel 2549Q-AVR-02/2014, figures 32-23 et 32-25 |
  | ATtiny424 | 27 / 23 | 27 / 23 | DS40002311A (préliminaire, 2021), figures 34-7 et 34-11 |

  L'ATmega328P garde 25 Ω dans les deux sens, la valeur des montages de référence ngspice (moins de 9 % d'écart avec la
  courbe). Ce sont des valeurs typiques : la température et la tension d'alimentation les font varier, ce que le modèle
  ignore. La limite de 40 mA par broche est le maximum absolu des trois fiches. Les rails de la plaque sont des sources
  idéales, sans limite de courant propre : un court-circuit de rail est un conflit de tensions sur un même net.
  Une LED rouge sur D13 derrière 220 Ω, une diode et deux transistors, puis les courants de la puce dans l'inspecteur
  (thème sombre, puis clair) :

  ![Diode et transistors sur la plaque](images/nonlinear-parts.png)
  ![La même plaque dans le thème clair](images/nonlinear-parts-light.png)
  ![Courant de D13 et du port B dans l'inspecteur de la puce](images/nonlinear-currents.png)
  ![Les mêmes courants dans le thème clair](images/nonlinear-currents-light.png)

- **Références ngspice** : `tests/fixtures/spice/*.json` (circuit, stimuli, point de fonctionnement attendu), régénérés
  par `tools/spice/generate.py` (voir son en-tête). Ajouter un montage : le décrire dans `CIRCUITS` du script (netlist et
  circuit), lancer le script, ajouter le `.json` et le `.cir` produits.
- Limites des éléments non linéaires : pas de capacités de jonction ni de temps de commutation, pas d'effet Early, pas de
  température (300 K), pas d'amplificateur opérationnel.
- La luminosité d'une LED est son courant rapporté à `nominalCurrent`, bornée à 1 ; l'interface en reçoit la moyenne
  sur la trame, ce qui rend une PWM comme l'œil la voit.
- Un écran TFT (éléments `tft-spi` et `tft-parallel`) ne tire aucun courant : il lit les niveaux de ses nets (voir [Écrans TFT](#écrans-tft)).
- Un afficheur LCD à caractères (éléments `hd44780` et `hd44780-i2c`) ne tire aucun courant ; il pilote D0-D7 (ou D4-D7) pendant un cycle de lecture seulement, ce que reçoivent les entrées du MCU reliées à ces nets (voir [Afficheur LCD à caractères](#afficheur-lcd-à-caractères)).
- Deux sources de tensions différentes sur un même net sont un **court-circuit**, signalé dans un bandeau et par
  `circuit.shorts()` (pour une sortie du MCU : quand elle dépasse sa limite de courant).
- **Régime transitoire** (#136, [ADR 0013](adr/0013-editeur-de-circuit.md#modèle-électrique)) : un condensateur se
  charge, une inductance établit son courant, un élément du premier ordre rejoint sa consigne. Ils sont intégrés par
  Euler implicite, pilotés par événements : à chaque changement d’une source, le modèle rejoint d’abord cet instant,
  puis applique le changement ; entre deux, il fait ses propres pas sur l’horloge du microcontrôleur, un quarantième
  de la plus petite constante de temps (16 cycles à 1 ms), et s’arrête quand plus rien ne bouge (moins de 1 mV ou de
  1 µA à parcourir). Ce qu’ils portent part de zéro au démarrage et à chaque reset (`restart()`), et survit au
  déplacement d’un composant.
- Une constante de temps sous 320 cycles (20 µs à 16 MHz) est résolue en régime établi, avec un avertissement
  localisé (`circuit.warnings()`, `warnings` de la vue) : « /components/3: time constant 1.2 µs is below what this
  clock can step ». Un condensateur entre deux rails (découplage) est tenu par eux : il ne coûte rien.
- L’ADC lit la tension du net à l’instant de son échantillon : le modèle y est amené d’abord. Une entrée numérique
  applique les seuils de la fiche technique avec hystérésis (`inputThresholds` de la description, 0,3 et 0,6 Vcc pour
  l’ATmega328P) : une rampe lente donne un seul front, daté au cycle près. L’oscilloscope reçoit un point par pas.
- Ce qui n’est pas simulé : le couplage magnétique (transformateur), les lignes de transmission, le bruit, l’effet de
  la température sur les composants ; sans microcontrôleur, le temps ne passe pas.
- Ordre de grandeur du coût : un circuit sans élément à mémoire, ou avec un condensateur de découplage, n’en paie
  aucun (la mémoire des solutions sert toujours). Un filtre RC sur une PWM à 490 Hz ne s’arrête jamais : environ
  2 500 pas par seconde simulée en plus des fronts, et l’émulation reste à une vingtaine de fois le temps réel
  (`docs/benchmarks/circuit-transient.json`, cible `siliconforge_circuit_bench`).

Le circuit `rc-demo` charge 10 µF sous 10 kΩ sur A0 dès que le microcontrôleur démarre ; l’oscilloscope en montre la
courbe (thème sombre, puis clair) :

![La charge d’un RC de 100 ms sur A0, vue par l’oscilloscope](images/transient-rc.png)

![La même charge dans le thème clair](images/transient-rc-light.png)

## Rendu

`components/<type>/render.js` dessine le composant. Le module s'enregistre et reçoit l'état calculé en C++ :

```js
SiliconForge.components.define("led", {
  create(ctx, component) {            // ctx.layer : groupe SVG ; ctx.at : coordonnées des bornes ; ctx.el : création SVG
    const lens = ctx.el("circle", {cx: ctx.at.anode.x, cy: ctx.at.anode.y - 20, r: 8}, ctx.layer);
    return {update(state) { lens.setAttribute("fill-opacity", state.brightness); }};
  },
});
```

`ctx.set(nom, valeur)` transmet une interaction (`pressed`, `position`) au modèle. `component` porte `id`, `type`,
`properties` (valeurs par défaut comprises), `view` et `pin`, la broche du MCU à laquelle le composant est relié à
travers fils et résistances. Un type sans `render.js` est simulé mais pas dessiné.

## Déplacer les composants dans l'interface

La vue Breadboard est un éditeur : sélection, déplacement, suppression et annulation y sont décrits dans
[CIRCUIT-EDITOR.md](CIRCUIT-EDITOR.md#sélectionner-déplacer-supprimer). Chaque geste devient une opération d'édition
(`sf.circuit.edit`) que le C++ (`circuit::apply`) valide avant de reconstruire le modèle électrique, sans arrêter la puce
et en gardant ce que l'utilisateur avait réglé (bouton, potentiomètre).

## En C++

```cpp
#include <siliconforge/testing/Bench.hpp>

testing::Bench bench{mcu::create("atmega328p")};
bench.attach(circuit::builtinDescription("arduino-demo"));   // ou circuit::loadDescription(chemin).value()
bench.load("blink.hex");
bench.runFor(250ms);
CHECK(bench.component("led-d13").brightness() == 1.0);
bench.press("button-d2");                                    // release(), turn("pot-a0", 0.5)
CHECK(bench.circuit().shorts().empty());
```

Sans banc, `circuit::Circuit::create(description)` puis `attach(mcu)` ; appeler `update()` depuis
`Pin::subscribeDrive` de chaque broche.

### Descriptions

```cpp
#include <siliconforge/circuit/Description.hpp>
using namespace siliconforge;

auto circuit = circuit::loadDescription("circuits/mon-montage.json");
if (!circuit) {
    // circuit.error().path : JSON Pointer ; circuit.error().message : diagnostic
}

circuit::Library library = circuit::Library::builtin();   // types embarqués
library.addFile("mes-composants/buzzer/component.json");   // puis les vôtres
auto autre = circuit::loadDescription("circuits/alarme.json", library);
```

`circuit::validateComponent(json)` et `circuit::validateCircuit(json, library)` valident sans
lire de fichier ; `circuit::apply(json, opération)` applique une opération d'édition (voir
[CIRCUIT-EDITOR.md](CIRCUIT-EDITOR.md#opérations-dédition)) ; `circuit::move(json, "r-d13", {{"b", "h20"}})` rend le
circuit validé avec des bornes déplacées (un fil se désigne par son `id`, `"wire-3"` pour le troisième fil d'un fichier
qui n'en donne pas) ; `circuit::builtinDescription("arduino-demo")` rend le circuit de démonstration ;
`circuit::empty("atmega328p", 30, "Mon montage")` rend un circuit valide sans composant, la puce centrée ;
`circuit::format(json)` rend le texte que l'éditeur enregistre ; `circuit::placeStarter(départ, circuit, boîtier)` place
une carte de départ (voir [CIRCUIT-EDITOR.md](CIRCUIT-EDITOR.md#partir-de-zéro-enregistrer-ne-rien-perdre)).
Cible CMake : `SiliconForge::circuit`.

## Ajouter un type de composant

1. Créer `components/<type>/component.json` ; le nom du répertoire est le `type`. Lui donner une entrée `catalog`
   (catégorie, mots-clés, pose de référence, variantes ; voir [Catalogue](#catalogue)) : le type apparaît alors dans
   le catalogue de l'éditeur sans autre déclaration, rangé, cherchable et avec sa vignette.
2. Ajouter `components/<type>/render.js` pour le dessiner. Il dessine aussi la vignette du catalogue, sur la pose de
   référence et avec des interactions neutres : il ne doit pas supposer qu'un clic ou un écran lui répondent.
3. Relancer CMake : les deux fichiers sont embarqués et la description validée par les tests (`ctest -R component`) ;
   `UI-Catalog` dessine la vignette de chaque type.
4. Si le comportement n'est pas exprimable avec les éléments ci-dessus, il faut un nouvel élément dans
   `src/circuit/Circuit.cpp`.

## Alimentation pilotable et charge variable

Deux types modélisent les ressources « alimentation » et « charge simulée » de l’[ADR 0010](adr/0010-banc-programmable.md).

`bench-supply` est une voie d’alimentation de banc. Ses états modifiables sont `voltage` (consigne, 0 à 30 V),
`currentLimit` (limite, 1 mA à 3 A) et `enabled` ; elle relève `outputVoltage`, `outputCurrent` et `mode`
(0 sortie coupée, 1 régulation de tension, 2 limitation de courant). Sortie coupée, ses bornes sont ouvertes. Activée,
elle tient `voltage` entre `positive` et `negative` tant que la charge demande au plus `currentLimit` ; au-delà elle
limite le courant et la tension chute à `courant × résistance`. La borne `negative` doit être reliée à une référence
(le rail de masse ou une autre source) : sans référence la voie ne délivre rien et `mode` reste à 0.

`variable-load` est une résistance dont l’état `resistance` (0,1 Ω à 100 MΩ) se change pendant un essai. Elle relève
`voltage` et `current` à ses bornes. Un scénario règle ces états avec `set` et les attend avec `waitFor`
(`{"component": "psu", "state": "mode", "above": 1.5}`), sans autre extension du format.

`multimeter` lit `voltage` entre `v` et `com` ; un voltmètre ne prélève aucun courant et ne relie rien. Les faces avant de ces
trois composants sont dans le panneau Instruments ([INSTRUMENTS.md](INSTRUMENTS.md#les-appareils-du-banc)).

Qualification : [`tests/unit/BenchSupplyTests.cpp`](../tests/unit/BenchSupplyTests.cpp) compare le modèle à la loi
d’Ohm sur des valeurs de référence (5 V, 100 mA : 100 Ω donne 50 mA en régulation, 25 Ω donne 100 mA et 2,5 V en
limitation, 50 Ω est la résistance critique).

## Générateur de signaux

`signal-generator` est la ressource « GBF et générateur d’ondes » de l’[ADR 0010](adr/0010-banc-programmable.md) : une
source de tension idéale entre `output` et `common`, dont la tension change à des instants planifiés sur l’horloge du
MCU (`Mcu::schedule`). `common` doit être relié à une référence (le rail de masse ou une autre source) ; sans elle la
voie ne délivre rien.

| État | Rôle |
| --- | --- |
| `waveform` | 0 sinus, 1 carré, 2 triangle, 3 arbitraire |
| `frequency` | 0,1 à 100 000 Hz (sinus, carré, triangle) |
| `amplitude`, `offset` | Amplitude crête 0 à 10 V, décalage ±10 V : la sortie reste dans ±20 V |
| `duty` | Part haute d’un carré, 1 à 99 % |
| `period` | Durée sur laquelle se répètent les échantillons d’une onde arbitraire, 0,1 ms à 10 s |
| `enabled` | Sortie. Coupée, les bornes sont ouvertes ; l’activer démarre l’onde à son premier échantillon |
| `setpoint`, `outputVoltage`, `outputCurrent`, `mode` | Tension tenue à cet instant, tension et courant obtenus (négatif quand la voie absorbe du courant), 0 coupée, 1 tenue, 2 surcharge |

Un changement de forme, de fréquence, d’amplitude, de décalage, de rapport cyclique ou de période relance l’onde à partir
de son premier échantillon, au cycle courant, de même qu’une réinitialisation du MCU.

**Résolution temporelle.** Chaque pas tombe sur un cycle d’horloge du MCU, placé depuis l’origine de l’onde sans cumul
d’arrondi : à 16 MHz, 62,5 ns. Un sinus ou un triangle est un escalier de 64 pas par période, chacun tenu jusqu’au
suivant (l’écart à l’onde idéale est au plus `amplitude × 2π / 64` pour un sinus, `amplitude × 4 / 64` pour un
triangle) ; un carré change à ses deux fronts, exactement à `fréquence` et `duty` ; une onde arbitraire tient chaque
échantillon `period / nombre`.

**Bornes et refus.** Deux pas ne peuvent être séparés de moins de 16 cycles d’horloge (une résolution du modèle
résistif qui coûte un calcul par pas). La fréquence maximale dépend donc de l’horloge et de la forme : à 16 MHz,
15 625 Hz pour un sinus ou un triangle, 100 000 Hz pour un carré à 50 %. `Circuit::limits(id)` publie ces bornes et la
résolution, `view()` les joint à chaque générateur, et la face avant les affiche. `Circuit::refusal(id, état, valeur)`
dit pourquoi un réglage est refusé, avant qu’il s’applique : `Circuit::set` le refuse, la fenêtre et l’outil MCP
`set_component` rapportent la raison, et le moteur de scénarios refuse l’étape (`capacity`) avant d’exécuter la moindre
instruction, en rejouant les étapes dans l’ordre sur le circuit qui vérifie le scénario.

```cpp
bench.attach(circuit::builtinDescription("generator-demo"));
bench.set("gbf", "waveform", 1);   // carré
bench.set("gbf", "frequency", 1000);
bench.set("gbf", "amplitude", 2.5);
bench.set("gbf", "offset", 2.5);
bench.set("gbf", "enabled", 1);
const std::vector<double> samples{0.5, 4.0, 1.0, 3.0, 2.0};
bench.circuit().program("gbf", samples, 0.005);   // onde arbitraire de 5 ms, rend la raison d’un refus
```

Chaque pas du générateur prévient les observateurs du circuit (`Circuit::onChange`) une fois le circuit résolu : le moteur
de scénarios enregistre alors les états au cycle du pas et évalue ses `waitFor`, de sorte qu’une attente sur
`gbf.outputVoltage` voit le pas qui franchit son seuil même sans aucun front sur une broche.

Sans MCU il n’y a pas d’horloge : `Circuit::set` n’a alors que les bornes du type à vérifier. `Circuit::attach` revérifie
chaque générateur et refuse (`/components/<indice>`) celui que le MCU ne peut pas suivre, par exemple un sinus de 100 kHz
réglé avant l’attachement, ou une onde arbitraire sans échantillons. Dans un scénario, l’état initial d’un composant
est un état, pas une suite : `waveform` est appliquée avant les autres clés, quel que soit l’ordre du JSON.

La voie est une source idéale de ±20 V : elle fournit et absorbe du courant. Au-delà de `currentLimit` (100 mA), elle
tient sa tension mais le signale comme une surcharge (`mode` 2 et un message dans `shorts()`), sans impédance de
sortie de 50 Ω ni limitation de courant. Une autre source à une autre tension sur sa sortie est un court-circuit.

Qualification : [`tests/unit/GeneratorTests.cpp`](../tests/unit/GeneratorTests.cpp) compare les captures à des
références qui découlent de la définition de chaque onde (le cycle exact de chaque pas, le niveau et les fronts d’un
carré, la distance au sinus et au triangle idéaux, les échantillons arbitraires), et une conversion ADC sur A0 au niveau
que l’onde a à cet instant. `ScenarioTests.cpp` mesure la fréquence et le rapport cyclique d’une onde programmée par
un scénario et vérifie les refus.

## Écrans TFT

Deux écrans de référence (#64, [ADR 0010](adr/0010-banc-programmable.md)) :

| Composant | Écran | Contrôleur | Bus |
| --- | --- | --- | --- |
| `tft-kmrtm28028` | KMRTM28028, 2,8" 240 × 320 | ILI9341 | SPI 4 fils : VCC, GND, CS, RESET, DC, SDI, SCK, LED, SDO |
| `tft-mcufriend` | MCUFRIEND 3,5" 320 × 480 | ILI9481 | Parallèle 8080 : CS, RS, WR, RD, RESET, D0 à D7 |

Le modèle ne tire aucun courant et ne pilote rien : il lit les niveaux des nets de ses bornes, au cycle du MCU où ils
changent (`Circuit::update`), et les donne à un décodeur (`circuit::Tft`). Au-dessus de la moitié de VCC, un niveau est
haut. Hors tension (moins de 2,5 V entre VCC et GND), le contrôleur oublie tout et la mémoire est noire. Un RESET non
relié est maintenu haut par le module, comme un RD non relié sur le shield ; un CS non relié se lit bas (sélectionné).

- **SPI** : mode 0. SDI est échantillonné à chaque front montant de SCK, CS bas, bit de poids fort d’abord ; D/C est lu au
  huitième front (bas : commande, haut : paramètre ou pixel). Un CS relâché au milieu d’un octet perd l’octet et est
  compté (`framing`). Le périphérique SPI du MCU (`avr.spi`, maître seulement) date chaque front d’horloge et chaque
  changement de MOSI à son cycle : un firmware en SPI matériel et un firmware qui agite les broches sont décodés de la
  même façon.
- **Parallèle** : l’octet de D0-D7 est pris au front montant de WR, CS bas ; RS bas : commande. Un cycle de lecture (RD)
  est compté dans `unsupported`, sans réponse : le module ne pilote pas le bus.

Ce que la dalle **montre** (`shown()`, l’image de l’interface, l’étape `screen` d’un scénario) est noir quand
l’affichage est éteint ou en veille, quand le module n’est pas alimenté et quand son rétroéclairage est éteint
(broche LED du KMRTM28028 débranchée ou à zéro ; le shield MCUFRIEND n’a pas de broche LED) : un écran qui reste noir
physiquement ne peut pas réussir une comparaison d’image. La mémoire (`memory()`) reste celle que le firmware a écrite.

Les deux contrôleurs partagent le modèle des commandes qui comptent pour les pixels : `CASET`/`PASET` (la fenêtre),
`RAMWR`/`RAMWRC` (l’écriture, qui avance dans la fenêtre en ordre de lecture), `MADCTL` (MY, MX, MV et BGR),
`COLMOD` (16 bits RGB565 ou 18 bits), veille (`SLPIN`/`SLPOUT`), affichage (`DISPON`/`DISPOFF`), inversion, reset
logiciel (la mémoire est conservée) et matériel (broche RESET). Les commandes des séquences d’initialisation usuelles
(alimentation, cadence, gamma) sont acceptées et comptées sans effet sur les pixels. Une commande que le contrôleur n’a
pas est comptée dans `unknown`, une commande de lecture dans `unsupported`.

Limites : le sens de balayage de la dalle (ML, MH), les modes partiel et défilement, la lecture de la mémoire et de
l’identifiant ne sont pas modélisés ; l’image est la mémoire. Les dalles de ces modules ont leurs filtres en ordre BGR
et le contrôleur compense quand le bit BGR de `MADCTL` est à 1 : à 0, le rouge et le bleu sont échangés.

`Circuit::display(id)` donne le contrôleur : `shown()` (ce que la dalle montre : la mémoire, inversée si demandé, noire
éteinte ou en veille), `memory()`, `transactions()` (une entrée par commande : cycle, cadence de l’horloge en cycles par bit,
octets de données, somme FNV-1a et premiers octets, pour vérifier un long flux sans le garder) et les compteurs. Les
états du composant (`commands`, `dataBytes`, `pixelsWritten`, `unknown`, `unsupported`, `framing`, `displayOn`,
`sleeping`, `backlight`, `powered`, `revision`) sont lisibles comme ceux des autres composants, et l’image
(RGB565 en base64) se lit à part avec `Circuit::screenImage(id)`, ou `sf.screen(id)` côté page : trop lourde pour
chaque trame, la page la demande quand `revision` change.
La dalle est une plaque flottante : on la glisse à la souris sur la planche ou en dehors, et sa position est
retenue par le navigateur. Tant qu’elle dépasse de la planche, la vue grandit pour la montrer ; posée sur la planche,
elle la laisse à sa taille pleine.
La dalle est montrée en paysage (la mémoire en portrait est tournée d’un quart de tour, sauf si le firmware choisit
lui-même une orientation paysage) et ses connecteurs, au bas de la plaque, prennent la couleur du fil branché dans la
même rangée de trous que la broche du module sur la planche, pour faire le lien du regard.
Un fil de la couleur du connecteur le relie à sa broche sur la planche, et chaque connecteur porte le nom de la
broche de l’ATmega à laquelle il est câblé (`CS D10`), suivie à travers les fils de liaison. La plaque est dessinée
au-dessus de la puce et des sondes, même déplacée. L’exemple « SPI display ILI9341 » règle aussi l’analyseur
logique : SCK, SDI, CS, DC et RESET, déclenchement unique sur le front montant de DC (le premier octet de paramètre
de l’initialisation), 1,2 µs par division ; « Single » le réarme, et la capture complète du rafraîchissement
(environ 300 000 fronts de SCK) reste disponible pour un zoom arrière. Circuits : `circuits/tft-spi-demo.json` (avec
`firmware/src/tft_spi.c`) et `circuits/tft-parallel-demo.json` (avec `firmware/src/tft_parallel.c`).

Qualification : [`tests/unit/TftTests.cpp`](../tests/unit/TftTests.cpp) vérifie d’abord le bus avec un firmware
connu (commandes, paramètres, fenêtre, somme des octets de pixels, cadence de l’horloge : deux cycles par bit), puis
compare les pixels à une image qui découle de la définition du dessin du firmware, avec des essais concordants et
divergents (deux quadrants échangés, une image décalée d’un pixel) ; [`tests/unit/SpiTests.cpp`](../tests/unit/SpiTests.cpp)
vérifie les fronts du périphérique SPI, ses modes, l’ordre des bits, SPIF et WCOL.

## Afficheur LCD à caractères

`lcd1602` est un afficheur de 16 colonnes sur 2 rangées de caractères de 5 × 8 points, avec un contrôleur HD44780
(ou compatible : KS0066, SPLC780…), branché par son connecteur de 16 broches sur 16 trous voisins : VSS, VDD, V0
(contraste), RS, R/W, E, D0 à D7, A et K (rétroéclairage). Les propriétés `columns` et `rows` (16 et 2) servent
aussi à un 0802 ou un 4001 ; un 2004, qui a deux contrôleurs, n’est pas modélisé.

Le bus est celui du 6800 : le contrôleur prend D0-D7 au front descendant de E, RS bas pour une instruction et haut pour
une donnée. Après un *function set* avec DL à 0, seuls D4-D7 servent et chaque octet passe en deux fois, le quartet de
poids fort d’abord. R/W haut, le module pilote le bus tant que E est haut : drapeau *busy* et compteur d’adresse
(RS bas) ou caractère à l’adresse courante (RS haut) ; en 4 bits, la première impulsion donne le quartet fort, la
seconde le faible. Les entrées du MCU reliées à ces nets lisent alors ce que le module pilote (les autres composants
du net ne le voient pas) ; une sortie du MCU sur le même net l’emporte.

Les instructions sont celles de la fiche technique : effacement, retour, mode d’entrée, contrôle de l’affichage
(D, C, B), décalage du curseur ou de l’affichage, *function set*, adresses CGRAM et DDRAM ; les huit caractères de la
CGRAM se définissent et s’affichent (codes 0 à 7, et 8 à 15 qui les répètent). Les autres codes viennent de la ROM A00
(ASCII avec ¥ et les flèches, katakana demi-chasse, lettres grecques et symboles). En deux lignes, l’adresse passe de
0x27 à 0x40 et de 0x67 à 0x00.

Une instruction dure 37 µs, un effacement ou un retour 1,52 ms, et la réinitialisation interne 10 ms après la mise sous
tension (au moins 2,7 V entre VDD et VSS) : le drapeau *busy* est levé pendant ce temps. Une écriture arrivée pendant
qu’il est levé est perdue, comme sur la puce, et comptée (`early`) ; une impulsion de E de moins de 230 ns, ou à moins de
500 ns de la précédente, est comptée (`timing`) mais exécutée. Un firmware qui attend « assez » ou qui lit le drapeau
fonctionne ; un firmware trop pressé perd des caractères, et `early` dit pourquoi.

Le contraste suit VDD − V0 : rien en dessous de 3 V, net à partir de 4,5 V (`contrast`, de 0 à 1) ; V0 non relié ne
montre rien. Le rétroéclairage s’allume quand A dépasse K de plus de 2,6 V (`backlight`, de 0 à 1). La propriété `color`
choisit une dalle vert-jaune à caractères sombres ou bleue à caractères blancs.

`Circuit::characterDisplay(id)` donne le contrôleur (`circuit::Hd44780`) : `text()` (les rangées affichées en UTF-8,
la CGRAM en U+0000 à U+0007, blanches affichage éteint), `ddram()`, `glyph(code)`, `cursorCell()` et les compteurs. Les
états du composant (`powered`, `contrast`, `backlight`, `displayOn`, `cursor`, `blink`, `dataBits`, `lines`,
`instructions`, `dataWrites`, `reads`, `early`, `timing`, `revision`) se lisent comme ceux des autres composants ;
`Circuit::screenImage(id)` (`sf.screen` côté page) donne les points de chaque case, le curseur et le texte, que la page
demande quand `revision` change. La plaque se glisse comme celle des écrans TFT ; le curseur clignotant alterne
toutes les 0,4 s environ.

Circuit : `circuits/lcd1602-demo.json` (avec `firmware/src/lcd1602.c`), en 4 bits avec R/W relié pour lire le drapeau
*busy* : RS D8, R/W D9, E D10, D4-D7 sur D4-D7, contraste par un potentiomètre sur V0. L’exemple « Character LCD 1602 »
règle l’analyseur logique sur RS, R/W, E et D4-D7.

### Module I2C

`lcd1602-i2c` est le même afficheur derrière le module I2C courant, un PCF8574 branché par un connecteur de 4 broches :
GND, VCC, SDA, SCL. Le PCF8574 répond à son adresse 7 bits (propriété `address`, 0x27 par défaut ; 0x20 à 0x27, ou 0x38
à 0x3F pour un PCF8574A) en tirant SDA au niveau bas pendant l’impulsion d’acquittement. Chaque octet écrit devient
l’état de P0-P7 à son acquittement ; à la lecture, il envoie les niveaux de P0-P7, relevés à l’acquittement de l’adresse
puis de chaque octet que le maître acquitte. Le port est quasi bidirectionnel : un bit à 1 est un niveau haut faible que
l’afficheur peut tirer au niveau bas, ce qui permet de lire le drapeau *busy*. Câblage du module : P0 RS, P1 R/W, P2 E,
P3 rétroéclairage (par un transistor, cavalier en place), P4-P7 D4-D7 ; l’afficheur s’utilise donc en 4 bits. Le module
porte les résistances de rappel de SDA et SCL : une ligne que rien ne tire au niveau bas est haute, pour le PCF8574 comme
pour les entrées du MCU qui y sont reliées. Plusieurs modules peuvent partager le bus à des adresses différentes : les
lignes sont un ET câblé, un niveau bas tiré par l’un l’emporte sur les rappels de tous les autres. Le contraste vient du potentiomètre du module (état interactif `trimmer`,
V0 de GND à VCC, 0,1 par défaut). États en plus de ceux du `lcd1602` : `port` (l’état écrit de P0-P7), `i2cWrites`,
`i2cReads`.

Côté MCU, le TWI de l’ATmega328P (`avr.twi`, maître seulement, voir [Descriptions de MCU](MCU-DESCRIPTIONS.md)) prend
SDA (A4) et SCL (A5) en drain ouvert : il les tire au niveau bas ou les relâche, et chaque front tombe sur son cycle, au
rythme F_CPU / (16 + 2 × TWBR × 4^TWPS). Circuit : `circuits/lcd1602-i2c-demo.json` (avec `firmware/src/lcd1602_i2c.c`,
qui vérifie chaque code d’état et lit le drapeau *busy* à travers le PCF8574 après un START répété) ; l’exemple
« Character LCD 1602 over I2C » règle l’analyseur logique sur A4 et A5, déclenchement sur le START. Non modélisés : les
modes esclaves du TWI, l’étirement de l’horloge par un esclave, la détection d’un autre maître sur le bus.

Qualification : [`tests/unit/Hd44780Tests.cpp`](../tests/unit/Hd44780Tests.cpp) pilote le contrôleur fil à fil (8 et
4 bits, CGRAM, lecture du drapeau et de la mémoire, passage d’une ligne à l’autre, décalage, écriture perdue, impulsion
trop courte), puis vérifie le texte écrit par les firmwares de démonstration, en parallèle et en I2C (avec une adresse
qui ne répond pas), et l’étape `screen` en texte du banc ; [`tests/unit/TwiTests.cpp`](../tests/unit/TwiTests.cpp)
vérifie le TWI face au modèle du PCF8574 : cadence, START, START répété, STOP, codes d’état, lecture, TWWC, perte
d’arbitrage et interruption.

## Composants du premier lot (#131)

Chacun est dans `components/<type>/` (`component.json`, `render.js`) ; les composants **assemblent** les éléments du modèle (ils n’en réimplémentent aucun) : `capacitor`, `inductor`, `diode`, `bjt`, `mosfet`, `led`. Seul `buzzer` a son élément (`Circuit.cpp`).

| Type | Bornes et propriétés | Ce qu’il fait et dit (état) | Ce qu’il ne simule pas |
| --- | --- | --- | --- |
| `capacitor` | `a`, `b` ; `capacitance`, `esr`, `polarized` (la borne `a` est alors le plus), `ratedVoltage`. Variantes : 100 nF ceramic, 1 µF, 10 µF et 100 µF electrolytic | Se charge, se décharge, filtre, découple. `voltage`, `current`, `charge`, `reversed` (à plus de 0,1 V à l’envers), `overvoltage` ; liseré `--error` et diagnostic `capacitor-reversed` ou `capacitor-overvoltage` | Les fuites, l’absorption diélectrique, le dommage d’un montage inversé, la tenue en température |
| `inductor` | `a`, `b` ; `inductance`, `resistance`. Variantes : 100 µH, 1 mH, 10 mH | `current`, `voltage` ; un filet lumineux d’autant plus vif que le courant est fort | La saturation, le couplage |
| `diode` | `anode`, `cathode` ; `kind` (`silicon`, `schottky`, `zener`), `forwardVoltage`, `nominalCurrent`, `breakdownVoltage`. Variantes : 1N4148-like, Schottky, 3.3 V et 5.1 V Zener | `current`, `voltage`, `conducting` (plus de 0,1 mA), `breakdown` (Zener, plus de 0,1 mA en inverse). Verre orangé pour la diode de signal (silicium, `nominalCurrent` de 50 mA au plus), corps noir sinon ; lueur en conduction, anneau `--accent` en claquage | Les capacités de jonction, le recouvrement, la température |
| `transistor-npn`, `transistor-pnp` | `collector`, `base`, `emitter` ; `gain` (100), `reverseGain`, `saturationCurrent` | `region` (0 `cutoff`, 1 `active`, 2 `saturation`), `collectorCurrent`, `baseCurrent`, `vce`, `power` (les deux jonctions), `overheating` au-delà de 0,5 W (TO-92) et diagnostic `overheating` | L’effet Early, les capacités et temps de commutation, la température, le claquage |
| `mosfet-n` | `drain`, `gate`, `source` ; `threshold` (2 V), `onResistance` (0,33 Ω), la résistance du canal avec 5 V sur la grille (K = 1 / (R·(5 − seuil))) | `region` (`cutoff`, `ohmic`, `saturation`), `drainCurrent`, `vgs`, `vds`, `power` (canal et diode de structure), `overheating` | La modulation de longueur de canal, les capacités (la grille ne tire rien), la température, le claquage |
| `rgb-led` | `red`, `green`, `blue`, `common` ; `common` (`cathode` ou `anode`), `redForwardVoltage`, `greenForwardVoltage`, `blueForwardVoltage` (2,0 V par défaut ; les variantes du catalogue posent 2,0, 3,0 et 3,0 V, valeurs usuelles et non d’une fiche), `nominalCurrent` | Trois éléments `led` indépendants ; `red.brightness`, `green.brightness`, `blue.brightness` (0 à 1) et `<couleur>.current`. Dôme au mélange additif, blanc laiteux éteint. Les diagnostics regardent la résistance de **chaque canal** | Le décalage de teinte avec le courant, la température |
| `buzzer` | `plus`, `minus` ; `kind` (`active` ou `passive`), `resonance`, `resistance` | `frequency`, `sounding`, `level`. Actif : sonne au-dessus de 3 V, à `resonance`. Passif : fréquence mesurée sur les fronts montants datés au cycle près, sur une fenêtre glissante d’au plus huit périodes des 40 dernières millisecondes, reprise quand une période s’écarte de plus de 5 % (autre note) ; muet 40 ms après le dernier front ; aucun coût sans buzzer. La page écrit la note la plus proche (« 440 Hz · A4 »). Bouton **Sound** de l’inspecteur (Web Audio, onde carrée), coupé à chaque chargement | Les harmoniques, la réponse en fréquence, la bobine comme inductance |

Les transistors sont dessinés en TO-92 vu de face (pattes nommées au zoom), s’éclaircissent avec le courant et portent un
halo `--error` en surchauffe ; la région est dans l’infobulle et, avec le courant et la puissance, sous **Readings** dans
l’inspecteur (un état avec `unit` ou `values` dans `component.json` y est écrit).

Les types génériques `bjt` (**Generic bipolar transistor**) et `mosfet` (**Generic MOSFET**), livrés par #137 et la version
0.1.0, restent au catalogue : les circuits qui les nomment restent valides, et le canal P n’existe que par `mosfet`. Une
LED RGB enregistrée par la 0.1.0 (`commonAnode`, un seul `forwardVoltage`) est lue comme `common` et trois seuils ; sans
réglage, elle se simule comme avant (2,0 V par canal).

Coût sur les circuits existants (`docs/benchmarks/circuit-discretes.json`) : médianes à 1,3 % au plus sous celles du
commit précédant le lot, pour un critère de 2 %.

![Les variantes en tuiles de 44 px, dans les deux thèmes](images/batch-one-tiles.png)
![Les composants du lot avec leurs états](images/batch-one.png)
![Les mêmes dans le thème clair](images/batch-one-light.png)

Exemples (`sf.examples()`) avec firmware dans `firmware/src/`, binaire dans `firmware/prebuilt/` et scénario de banc dans `scenarios/` : `rgb_fade` (trois PWM, dont un logiciel : le seul timer à sorties de l’ATmega328P émulé est Timer0) et `buzzer_melody` (Timer0 en CTC, une mélodie sur un buzzer passif).

Exemples des composants discrets (#131) :

- `pwm_dac` : une PWM à 977 Hz filtrée par 10 kΩ et 1 µF, relue par l’ADC (moyenne de 256 conversions) et envoyée sur
  l’USART ; l’oscilloscope, réglé sur A0 et D6, montre la tension lissée et son ondulation d’environ 0,1 V.
- `transistor_switch` : D5 commute environ 200 mA (quatre 100 Ω en parallèle, chacune sous son quart de watt) par un
  transistor NPN ; la broche donne moins de 5 mA.
- `button_debounce` : filtre RC, appuis comptés par l’interruption du Timer0 (les interruptions externes et de
  changement de broche ne sont pas émulées).

L’inspecteur d’une pièce montre sous **Environment** chacun de ses états interactifs (lumière, température, position,
leviers, crans, touche), réglables au clavier. Exemple `night_light` : une photorésistance sur A0 allume la LED de D13 dans le noir.

Exemple `lm75_read` : un LM75 lu par le TWI, la température sur le port série. L’inspecteur d’un module montre le nombre
d’erreurs de protocole qu’il a comptées.

## Entrées et capteurs (#132)

Un élément `switch` peut nommer son état en entier (`"state": "on3"`), s’inverser (`"invert": true`, fermé tant que
l’état est faux : c’est ce qui fait l’inverseur) ou n’être fermé que pour une valeur d’un état numérique
(`"equals": 6` : une touche de clavier). Deux éléments de capteur, `photoresistor` et `thermistor`, sont des résistances
dont la valeur suit un état ; l’élément `encoder` relie `a` et `b` à `common` selon la quadrature.

| Type | Modèle | États interactifs | Limites |
| --- | --- | --- | --- |
| `slide-switch` | `common` relié à `a` (`position` faux) ou à `b` | `position` | Les deux contacts rebondissent ensemble, jamais fermés tous les deux ; pas de résistance de contact |
| `dip-switch-2`, `-4`, `-8` | N interrupteurs indépendants `a<i>`–`b<i>` | `on1`…`onN` | Pas de résistance de contact |
| `rotary-encoder` | `a` et `b` vers `common` en quadrature, poussoir entre `sw1` et `sw2` ; propriétés `detents` (20), `transitionTime` (1 ms), `bounce` | `steps` (entier cumulé, −100 000 à 100 000), `pressed` | Pas de résistance de contact ; `detents` ne sert qu’au dessin |
| `keypad-4x4` | 16 interrupteurs entre une ligne et une colonne ; propriété `layout` (`123A/456B/789C/*0#D`) | `key` (la touche tenue, 0 pour aucune) | Une touche à la fois ; pas de touches fantômes ni de résistance de contact |
| `photoresistor` | Résistance de `darkResistance` à `lightResistance`, **en échelle logarithmique**, selon `light` (0 à 1) ; `responseTime` (30 ms), `darkResponseTime` (300 ms) | `light` | Pas d’auto-échauffement, de tolérance de fabrication ni de réponse spectrale |
| `thermistor-ntc` | Équation bêta, R = R0·e^(B(1/T − 1/T0)), T0 = 25 °C ; `responseTime` (5 s) | `temperature` (−40 à 125 °C) | Pas d’auto-échauffement ni de tolérance de fabrication |

Les trois types DIP forment une seule entrée du catalogue (`catalog.family`), dont l’aperçu propose les variantes ; ils
partagent un même `render.js` (`render-from`).

### Rebond des contacts

Le poussoir, l’inverseur, les interrupteurs DIP, les touches du clavier et les contacts de l’encodeur ont une propriété
`bounce` (ms, 0 par défaut, 50 au plus) ; la variante « Realistic (5 ms bounce) » la met à 5. Non nulle, un changement
est appliqué aussitôt puis suivi d’une à quatre paires d’allers-retours, à des seizièmes distincts de la durée, planifiés
au cycle. Le tirage ne dépend que de l’identifiant du composant, du contact et du rang du changement depuis la
réinitialisation : deux exécutions donnent les mêmes fronts. La loi du rebond est un choix de simulation, pas la mesure
d’un contact réel. Le rebond du poussoir de l’encodeur suit la même propriété.

### Quadrature de l’encodeur

Une unité de `steps` joue quatre transitions : `a` se ferme, `b` se ferme, `a` s’ouvre, `b` s’ouvre ; en arrière, `b`
mène. Les deux contacts sont ouverts au repos. La première transition a lieu aussitôt (ou `transitionTime` après la
précédente), les suivantes toutes les `transitionTime`. Plusieurs crans se jouent à la suite ; un changement en cours de
route repart de la position atteinte.

### Temps de réponse des capteurs

La grandeur réglée est suivie par un élément `first-order` (état `sensed`) : 63 % de l’écart en `responseTime`. La
photorésistance prend `darkResponseTime` quand la lumière baisse. 0 répond immédiatement. Les valeurs par défaut de la
photorésistance sont un choix de simulation.

### Ce qui reste d’un réglage

Un état réglé à la main survit à une édition, à une annulation et à la reprise d’une session : le composant est alors
rétabli dans son état final (`Circuit::restore`), sans rebond ni rotation rejouée ; la grandeur qu’un capteur avait
atteinte est conservée. Il en va de même des réglages `initial` d’un scénario.

### Réglages par un scénario ou un agent

Chaque état interactif se règle par une étape `set` d’un scénario et par l’outil `set_component` de l’agent. `key`
accepte aussi le caractère de la touche (`"5"`), `""` pour aucune.

### Sur la plaque

Les gestes se font sur le composant : levier, touche, bouton et curseur restent actifs quand il est sélectionné ; on le
déplace par le reste de son dessin. L’inverseur se glisse ou bascule d’un clic ; un glisser bascule les leviers DIP
survolés ; l’encodeur tourne à la molette ou par un glisser circulaire (flèches gauche et droite au clavier, `Entrée`
pour le poussoir), un clic sans rotation l’appuie 150 ms ; le clavier est une plaque flottante reliée par une nappe, qui
entend les caractères de son `layout` quand il a le focus. Un capteur sélectionné montre son curseur au-dessus de lui.
L’inspecteur les reprend sous **Environment**.
Un `render.js` marque de la classe `bb-control` ce qui garde ses gestes quand le composant est sélectionné.

![Entrées et capteurs, thème sombre](images/inputs-dark.png)
![Entrées et capteurs, thème clair](images/inputs-light.png)
![Les gestes, image par image](images/inputs-gestures.gif)

### Exemples

| Exemple | Circuit | Scénario |
| --- | --- | --- |
| `encoder` : l’encodeur fait défiler une valeur sur le LCD 16×2 | `encoder-menu` | `scenarios/encoder-menu.json` |
| `keypad` : le code 1234 allume la LED de D13, `*` l’éteint | `keypad-lock` | `scenarios/keypad-lock.json` |
| `night_light` : la photorésistance en pont sur A0 allume la LED dans le noir | `night-light` | `scenarios/night-light.json` |

Les interruptions externes et de changement de broche n’étant pas émulées, `encoder.c` décode la quadrature dans
l’interruption du Timer0 (toutes les 250 µs). `input_probe.c` sert aux tests (fronts avec et sans anti-rebond, A0).

## Composants à protocole (#133)

Six composants dont le comportement est un protocole daté en temps simulé : le registre à décalage 74HC595, le servomoteur, le module relais, le ruban WS2812B, le thermomètre 1-Wire DS18B20 et le capteur I2C LM75. Leur machine à états est en C++ (`include/siliconforge/circuit/Peripherals.hpp`, `src/circuit/Peripherals.cpp`), nourrie des niveaux de leurs nœuds à la date du cycle du MCU ; un composant peut dire au circuit qu’il doit se réveiller à une date (fin de conversion, fin d’une impulsion), et un changement de ce qu’il pilote (une sortie du 595, un bus qu’il tire à zéro) fait résoudre le circuit une seconde fois au même instant (`Circuit::reobserve`, au plus quatre niveaux).

Un modèle peut nommer des nœuds privés (`model.nodes`) et fixer les valeurs d’un élément (`values`) au lieu des propriétés du composant.

Les six fichiers `components/<type>/component.json` sont produits par `tools/components/lot3.py` ; les quatre circuits des exemples par `tools/components/lot3_circuits.py`.

| Type | Éléments du modèle | États | Limites |
| --- | --- | --- | --- |
| `shift-register-74hc595` | Un élément `shift-register-74hc595` (SER, SRCLK, RCLK, OE, SRCLR, VCC, GND) ; par sortie, une alimentation `q0`…`q7`, `qhs` derrière sa résistance de sortie `rq0`…`rq7`, `rqhs` | `outputs`, `shift`, `powered`, `shifts`, `latches`, `q<i>.outputCurrent`, `rq<i>.resistance` | 33 Ω à l’état haut et 28 Ω à l’état bas (QH’ : 50 et 42 Ω). Au-delà de 35 mA sur une sortie, ou de 70 mA par VCC ou GND, un diagnostic le dit. Le courant des sorties n’est pas tiré de la broche VCC. OE et SRCLR non reliés sont lus à bas et à haut. Ni délais de propagation, ni limite des 6 V ; les impulsions minimales (16 à 20 ns) sont plus courtes qu’un cycle du MCU : rien ne peut les violer, et la puce n’a pas d’`errors` |
| `servo` | Un élément `servo` et une charge `load` entre VCC et GND | `angle`, `target`, `pulse`, `powered`, `moving`, `errors` ; propriété `speed` (s pour 60°, 0,12) | Impulsion de 500 à 2500 µs pour 0 à 180°, période de 5 à 30 ms ; hors limites, l’impulsion est comptée dans `errors` et ignorée. 10 mA au repos, 250 mA tant qu’il lui reste du chemin (charge résistive calculée à 5 V). Ni couple, ni zone morte |
| `relay-module` | L’entrée `input` (3,3 kΩ, IN vers GND ou VCC vers IN selon `activeLow`), la commande `drive` et sa résistance de base de 1 kΩ, un transistor NPN, la bobine `coil` (inductance et 70 Ω), la diode de roue libre `flyback`, deux interrupteurs COM–NO et COM–NC sur `energized` | `energized`, `powered`, `clicks`, `coil.current`, `transistor.*`, `flyback.*` ; propriété `activeLow` (vrai) | Les contacts collent à 75 % du courant nominal (71,4 mA) et relâchent à 10 %. Ni course de l’armature, ni rebond, ni isolation de l’optocoupleur. Un IN que rien ne pilote laisse le relais au repos |
| `ws2812-strip` | Un élément `ws2812-strip` (DIN), une alimentation `dout` et une charge | `pixel0`…`pixel63` (0xRRGGBB), `errors`, `frames`, `powered`, `current` ; propriété `count` (1 à 64) | Temps haut de 0,20 à 0,41 µs (zéro) ou de 0,64 à 1,00 µs (un), verrou au-delà de 80 µs ; les temps bas ne sont pas contrôlés. Entrée logique à 0,7 VDD. 0,6 mA par LED, 12 mA par couleur (36 mA au blanc). Une fois alimenté, le ruban garde ses couleurs (et son courant) tant qu’il reste une tension : la mise sous tension insuffisante n’est pas simulée plus loin. Les bits suivants sont transmis sur DOUT sans régénération |
| `ds18b20` | Un élément `ds18b20` (DQ, VDD, GND) | `temperature` (interactif), `errors`, `resets`, `converting`, `riseTime`, `powered` ; propriétés `busCapacitance` (50 pF), `serial` | Bus à drain ouvert : sans tirage, la ligne reste basse. Le temps de montée (1,2·R·C, C somme des `busCapacitance` des composants du fil) est simulé : au-delà de 15 µs les lectures échouent et `errors` compte chaque relâchement. Sont comptés : un créneau d’écriture de 15 à 60 µs, un bas de moins de 1 µs ou de 120 à 480 µs, un créneau commencé moins de 60 µs après le précédent, moins de 1 µs après la remontée de la ligne ou moins de 480 µs après un reset. Commandes 33h, 55h, CCh, 44h (750 ms), BEh, 4Eh, avec CRC ; pas d’alimentation parasite, de Search ROM, d’alarme ni de résolution inférieure à 12 bits (la conversion dure toujours 750 ms). Copy Scratchpad n’est pas pris en charge : TH, TL et la configuration reviennent à leurs valeurs à la mise sous tension. La pièce ne tire aucun courant de VDD. La capacité de 25 pF de sa broche n’est pas reprise : c’est `busCapacitance` qui compte |
| `lm75` | Un élément `lm75` (SDA, SCL, VCC, GND, A0–A2) | `temperature` (interactif), `errors`, `transfers`, `address`, `powered` ; propriété `busCapacitance` | Adresse 0x48 + A2A1A0, registres température, configuration, THYST, TOS ; 9 bits par pas de 0,5 °C. Un pointeur hors registre ou une horloge de plus de 400 kHz n’est pas acquitté et compté. La montée lente du bus (tirage et capacités) est vue par le microcontrôleur : des lectures échouent, sans compter dans `errors`. Pas de sortie OS ni de mode comparateur |

Le courant du servomoteur (10 et 250 mA), la largeur et la période de ses impulsions sont des choix du modèle : **non vérifiés** sur une fiche.

#### Sources

- 74HC595 : Texas Instruments, SN74HC595, SCLS041J (rév. octobre 2021), 6.1 (±35 mA par sortie, ±70 mA par VCC ou GND) et 6.5 (VOH et VOL typiques à VCC 4,5 V). La fiche Nexperia a refusé la requête et n’a pas été lue.
- Relais : Songle, série SRD, « Coil Data » du modèle 5 V (71,4 mA, 70 Ω, collage à 75 % au plus, relâchement à 10 % au moins, 10 ms au plus pour l’un et l’autre). La fiche ne donne pas d’inductance : 100 mH (L/R = 1,4 ms) est un choix.
- WS2812B : XL-5050RGBC-WS2812B-S, « Signal transmission definition » (temps hauts, verrou) et courants ; VIH d’après Worldsemi (exemplaire diffusé par Adafruit).
- LM75 : Texas Instruments, LM75B/LM75C, SNIS153D, 7.6 (registres) et chronogramme I2C (période de SCL d’au moins 2,5 µs).
- DS18B20 : Maxim, 19-7487 (rév. 6, juillet 2019), « AC Electrical Characteristics », « Memory », « Configuration Register », « CRC Generation », « Hardware Configuration » (tirage d’environ 5 kΩ, 4,7 kΩ sur les figures), « ROM Commands », « Function Commands » et « 1-Wire Signaling ». Le temps de montée à 1,2·R·C (jusqu’à 0,7 VDD) est plus sévère que le VIH de 2,2 V de la fiche.
- Servomoteur : fiche SG90, vitesse seule (0,12 s pour 60° à 4,8 V).

### Exemples

| Exemple | Circuit | Scénario |
| --- | --- | --- |
| `shift_register_chase` : SPI matériel sur un 595, une LED allumée va et vient sur huit sorties | `shift-register-chase` | `scenarios/shift-register-chase.json` |
| `servo_sweep` : A0 règle une impulsion de 1 à 2 ms sur D9, le palonnier va de 45 à 135° | `servo-sweep` | `scenarios/servo-sweep.json` |
| `ws2812_rainbow` : huit LED, chaque bit cadencé au cycle près (6 cycles pour un zéro, 14 pour un un) | `ws2812-rainbow` | `scenarios/ws2812-rainbow.json` |
| `thermostat` : DS18B20 lu en 1-Wire, relais actif à bas sous 23,5 °C, température sur l’USART | `thermostat` | `scenarios/thermostat.json` |

Le `.hex` de chaque exemple est dans `firmware/prebuilt/` (sources dans `firmware/src/`, `make -C firmware prebuilt`).

### Coût en temps

Un périphérique absent du circuit ne coûte rien. Mesures en `--headless --speed max`, construction Release, médiane de cinq passes sur la machine de développement, contre le même firmware sans la pièce :

| Exemple | Avec | Sans | Écart |
| --- | --- | --- | --- |
| `ws2812_rainbow`, 5 s simulées (ruban remplacé par une résistance) | 523 ms | 517 ms | +1 % |
| `thermostat`, 20 s simulées (module relais retiré) | 2 059 ms | 1 828 ms | +13 % |

Le module relais a une bobine inductive : le circuit passe alors par le chemin des régimes transitoires, qui ne garde pas les solutions en cache. Un firmware qui fait commuter un bus sans arrêt à côté d’un relais coûte donc bien plus : le thermostat qui scrutait le bit d’occupation du DS18B20 pendant la conversion mettait 12,5 s pour 20 s simulées ; il attend maintenant les 750 ms.
