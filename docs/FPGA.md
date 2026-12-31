# FPGA : netlists, designs et puces

Un FPGA est, pour SiliconForge, une puce sans processeur ([ADR 0014](adr/0014-cibles-programmables-et-fpga.md)) : ses
broches sont celles de son boîtier, et ce qu’elles font est le *design* dont on l’a configuré. Ce document décrit ce
qui existe aujourd’hui dans `arch/fpga` et ce qui n’y est pas encore.

## Le parcours dans la fenêtre

De rien à une LED qui clignote, puis au fichier qu’on programme dans la puce :

1. **Choisir la puce.** Le GW1NSR-4C d’une Tang Nano 4K ou le GW1NR-9 d’une Tang Nano 9K, comme un microcontrôleur
   (carte **New**, environnement FPGA).
2. **Démarrer un design.** Dans un dossier de projet sans manifeste, la section Build de l’onglet Bench propose de
   créer le source d’un clignotant, les contraintes de la carte et un manifeste
   ([Démarrer un design](PROJECT.md#démarrer-un-design-depuis-la-fenêtre)).
3. **Construire.** **Build** montre les commandes du manifeste, les lance une fois approuvées (le bouton devient
   **Stop** tant qu’elles tournent : une synthèse dure parfois des minutes), et charge la netliste
   dans la puce ([Construire le projet](PROJECT.md#construire-le-projet)). Il faut l’OSS CAD Suite sur le poste
   ([Outils](#outils)).
4. **Lire les erreurs.** Les messages des outils sont relevés au fichier et à la ligne ; un clic ouvre le source, où
   la ligne est marquée ([Sources](EDITOR.md)).
5. **Lire les rapports.** Ce que le design prend de la puce, et la fréquence que chaque horloge atteint après
   placement-routage ([Jusqu’au bitstream](PROJECT.md#jusquau-bitstream--placement-routage)).
6. **Observer.** Les broches par les instruments du banc, les signaux internes par l’appareil Design signals
   ([Signaux internes](#signaux-internes-dun-design)).
7. **Avec un agent.** Dans le terminal, un agent charge un design (`load_design`) et construit le projet (`build`)
   avec les commandes que vous avez approuvées ([Agent](AGENT-MCP.md#avec-un-fpga)).
8. **Programmer la carte.** **Program** lance la commande du manifeste qui met le bitstream dans la puce de la carte
   (`openFPGALoader`), avec votre accord ([Programmer la carte](PROJECT.md#programmer-la-carte)).
9. **Avec les outils du fabricant.** **Export for Gowin EDA…** écrit le projet pour Gowin EDA : mêmes sources, mêmes
   broches, l’horloge de la carte en contrainte de temps ([Vers Gowin EDA](PROJECT.md#vers-gowin-eda-les-outils-du-fabricant)).

![La section Build après la construction réelle d’un design démarré pour une Tang Nano 4K](images/build-real.png)

Ce parcours est rejoué par un test sur un poste qui a la chaîne ouverte : un design démarré pour chaque carte est
construit jusqu’au bitstream ([la commande](PROJECT.md#jusquau-bitstream--placement-routage)). La capture ci-dessus
vient de la spec `UI-StartDesign`, lancée sur un tel poste : c’est le bouton Build qui a construit et chargé le design.

Ce qui n’est pas vérifié : le projet écrit pour Gowin EDA n’a été ouvert dans aucun Gowin EDA (il est comparé aux
projets publiés par Sipeed).

Ce qui n’est pas vérifié non plus : la programmation d’une vraie carte. Le bouton Program lance `openFPGALoader` et
montre ce qu’il répond, mais aucune carte n’était branchée : le bitstream produit n’a été chargé dans aucune puce.

Le VHDL passe par GHDL, vérifié sous Linux et sous Windows ([En VHDL](#en-vhdl)).

## Du source au design

Le « firmware » d’un FPGA est une netlist que Yosys écrit en JSON, après une synthèse générique qui s’arrête avant
toute cellule d’un fabricant :

```sh
yosys -p "read_verilog blink.v; hierarchy -check -top blink; proc; opt; memory -nomap; opt; write_json blink.json"
```

SiliconForge n’embarque pas Yosys : il charge la netlist, comme il charge un fichier HEX pour un microcontrôleur. La
fenêtre peut lancer cette commande pour vous quand le manifeste du projet la nomme
([Construire le projet](PROJECT.md#construire-le-projet)).

### En VHDL

Le moteur exécute une netliste, quel que soit le langage du source. Un source VHDL passe par GHDL, qui l’écrit en
Verilog ; Yosys fait du reste ce qu’il fait d’un source Verilog. Les commandes sont les mêmes sur les trois systèmes :

```sh
ghdl synth --std=08 --out=verilog blink.vhd -e blink > blink.v
yosys -p "read_verilog blink.v; rename -hide */w:n[0123456789]*; hierarchy -check -top blink; proc; opt; memory -nomap; opt; write_json blink.json"
```

`rename -hide` cache les fils que GHDL ajoute et numérote (`n12`) : sans lui ils se mêlent aux signaux du source dans
Design signals. Ne nommez pas vos signaux ainsi (`n` suivi d’un nombre) : la commande les cacherait aussi, et surtout
GHDL 6.1 peut donner le même nom à l’un de ses fils, ce qui produit un Verilog faux.

| Système | D’où vient GHDL |
| --- | --- |
| Linux | L’OSS CAD Suite l’a |
| Windows | L’OSS CAD Suite ne l’a pas. Décompresser une version publiée par GHDL ([versions](https://github.com/ghdl/ghdl/releases), par exemple `ghdl-mcode-6.1.0-ucrt64.zip`), et mettre son dossier `bin` dans le `PATH` ou désigner le dossier qui le contient par `SILICONFORGE_GHDL` |
| macOS | Non essayé. GHDL publie des versions pour les Mac à puce Apple, au même endroit |

Le greffon Yosys de GHDL (`yosys -m ghdl`) épargne le fichier intermédiaire et donne le même résultat, mais aucune
distribution ne l’a pour Windows : un design démarré depuis la fenêtre ne s’en sert pas. Un manifeste peut le nommer.

`designs/blink-vhdl` est le jumeau VHDL du clignotant, et l’exemple « FPGA blink in VHDL » le charge. Vérifié sous
Linux avec l’OSS CAD Suite du 2026-12-28 (GHDL 7.0.0-dev, Yosys 0.72), et sous Windows avec la même suite et GHDL 6.1.0 :

- la netliste de GHDL a les mêmes cellules que celle du Verilog (un registre de 24 bits avec sa remise à zéro, un
  additionneur), les mêmes ports et le signal `counter` par son nom ; un test fait tourner les deux côte à côte, front
  après front, touche comprise (`FpgaDesignTests`), et la spec `UI-FpgaProject` voit l’exemple clignoter ;
- la chaîne ouverte va du VHDL au bitstream pour les deux cartes : `ghdl` puis `synth_gowin`, `nextpnr-himbaechel` et
  `gowin_pack` ;
- un message de GHDL est relevé à son fichier, sa ligne et sa colonne (`bad.vhd:1:1:error: …`), comme ceux de Yosys ;
- au-delà du clignotant : `tests/data/fpga/vhdl_twin.vhd` tient ce qu’un design VHDL contient d’ordinaire (une mémoire
  écrite et lue à l’horloge, une table, une entité instanciée deux fois avec un générique, un automate remis à zéro
  sans horloge, une comparaison signée). Son jumeau Verilog donne la trace de référence d’Icarus Verilog. La netliste
  faite par `ghdl synth` et celle faite par le greffon la rejouent à l’identique, 400 pas chacune (`FpgaDesignTests`).

Cette qualification a trouvé un défaut du moteur, côté Verilog : il refusait l’instance d’un module à paramètres, que
Yosys nomme `$paramod\stage\STEP=…` et qu’il prenait pour une de ses cellules. Corrigé (#299).

Ce qui n’est pas vérifié : le VHDL sous macOS. Un design se démarre depuis la fenêtre en Verilog ou en VHDL
([Démarrer un design](PROJECT.md#démarrer-un-design-depuis-la-fenêtre)).

| Étape | Classe | Rôle |
|---|---|---|
| Lecture | `fpga::Netlist` | La netlist telle que Yosys l’écrit : modules, ports, cellules, signaux, mémoires déclarées. Une erreur est située par son pointeur JSON |
| Compilation | `fpga::Design` | La hiérarchie instanciée, les cellules ordonnées, les registres groupés par horloge. On pilote ses entrées, on appelle `settle()`, on lit ses sorties |
| Puce | `fpga::Device` | Un `core::Device` : le design placé sur les broches du boîtier par un fichier de contraintes, cadencé par l’oscillateur de la carte |

## Ce que le moteur exécute

- Les opérateurs mot à mot de Yosys : `$not`, `$pos`, `$neg`, `$and`, `$or`, `$xor`, `$xnor`, `$reduce_*`,
  `$logic_*`, `$add`, `$sub`, `$mul`, `$div`, `$mod`, `$divfloor`, `$modfloor`, `$shl`, `$sshl`, `$shr`, `$sshr`,
  `$shift`, `$shiftx`, `$lt`, `$le`, `$eq`, `$ne`, `$eqx`, `$nex`, `$ge`, `$gt`, `$mux`, `$pmux`, `$bmux`, `$lut`,
  `$concat`, `$slice`, `$buf`.
- Les portes élémentaires `$_BUF_`, `$_NOT_`, `$_AND_`, `$_NAND_`, `$_OR_`, `$_NOR_`, `$_XOR_`, `$_XNOR_`,
  `$_ANDNOT_`, `$_ORNOT_`, `$_MUX_`, `$_NMUX_`, `$_AOI3_`, `$_OAI3_`, `$_AOI4_`, `$_OAI4_`.
- Les registres `$dff`, `$dffe`, `$adff`, `$adffe`, `$sdff`, `$sdffe`, `$sdffce` et leurs équivalents `$_DFF…_`,
  `$_DFFE…_`, `$_SDFF…_`, `$_SDFFE…_`, `$_SDFFCE…_` ; les verrous `$dlatch` et `$_DLATCH_?_`.
- Les mémoires que Yosys a rassemblées en une cellule (`$mem_v2`) : contenu initial, ports de lecture cadencés (avec
  validation, remises à zéro, transparence à une écriture au même front) ou immédiats, un ou plusieurs ports
  d’écriture cadencés avec validation bit à bit, adresses qui ne commencent pas à zéro.
- Une hiérarchie de modules, y compris ceux que Yosys dérive d’un module à paramètres (`$paramod\…`) ; les valeurs
  initiales des registres (`init`) ; les horloges dérivées.
- Les broches pilotées ou relâchées (#345) : un tampon à trois états (`$tribuf`, ou la porte `$_TBUF_`) dont la sortie
  est un bit d’un port du sommet, et les ports bidirectionnels (`inout`). Voir « Trois états » plus bas.

Limites actuelles, refusées à la compilation avec le nom de la cellule et sa position dans le source :

- un tampon à trois états dont la sortie n’est pas un port du sommet (un bus interne), deux tampons sur le même bit
  d’un port, ou un seul tampon à cheval sur un port bidirectionnel et un port de sortie ;
- les mémoires dont les mots dépassent 64 bits, celles qu’on écrit sans horloge, les ports plus larges qu’un mot, et
  les accès non rassemblés (`$memrd`, `$memwr` : lancer `memory -nomap` dans Yosys) ;
- les primitives d’un fabricant qui ne sont pas encore modélisées, dont les BSRAM instanciées à la main (les
  tampons d’E/S, l’oscillateur interne et les PLL de Gowin le sont, voir « Primitives d’un fabricant » et « Horloges
  internes ») ;
- l’arithmétique, les comparaisons d’ordre et les décalages de plus de 64 bits (la logique bit à bit, les
  multiplexeurs, les égalités, les réductions et les registres n’ont pas de limite) ;
- les registres à mise à un et à zéro séparées (`$dffsr`), à chargement asynchrone (`$aldff`) ;
- une boucle combinatoire, un fil à deux pilotes.

La simulation a deux états : un bit indéfini (`x`), en haute impédance (`z`) ou que rien ne pilote se lit 0 ; le
design les compte (`Design::statistics()`).

### Primitives d’un fabricant

Un design peut instancier des primitives du fabricant de la puce (#344). Chaque fabricant a son registre :
`fpgas/primitives/<fabricant>.v` décrit chaque primitive modélisée par un module de cellules génériques, et Yosys en
fait la netliste embarquée `fpgas/primitives/<fabricant>.json`. Le fabricant est ce qui précède le premier point de
`family` dans la description de la puce (`gowin` pour `gowin.gw1ns-4`).

| Gowin | Rôle |
| --- | --- |
| `IBUF`, `OBUF` | Tampons d’entrée et de sortie : des fils |
| `TBUF` | Sortie pilotée tant que `OEN` est bas, relâchée quand il est haut |
| `IOBUF` | Broche bidirectionnelle : pilotée avec `I` tant que `OEN` est bas ; `O` est ce que la broche montre |

- Dans le flux de synthèse, les primitives se déclarent depuis la bibliothèque de Yosys et restent des boîtes noires
  dans la netliste : `read_verilog -lib +/gowin/cells_sim.v; read_verilog top.v; hierarchy -check -top top -purge_lib;
  proc; opt; write_json top.json`. La puce exécute son propre modèle de chacune.
- `Device::build(netliste)` construit le design avec les primitives du fabricant de la puce ; le chargement dans la
  fenêtre et le banc passent par là. `Design::parse` seul n’en connaît aucune.
- Une primitive que le fabricant n’a pas dans son registre est refusée par son nom, à sa cellule.
- Ajouter une primitive : écrire son module dans le `.v`, relancer la commande Yosys en tête du fichier. Une primitive
  qui a besoin du temps (oscillateur, PLL) ne s’écrit pas ainsi : la puce lui donne son horloge (section suivante).

### Horloges internes

Un design fabrique ses horloges comme sur la vraie puce, avec l’oscillateur interne et les PLL (#344).

| Puce | Oscillateur | PLL |
| --- | --- | --- |
| GW1NSR-4C (Tang Nano 4K) | `OSCZ`, 250 MHz / `FREQ_DIV` | `PLLVR` |
| GW1NR-9 (Tang Nano 9K) | `OSC`, 250 MHz / `FREQ_DIV` | `rPLL` |

- **Les fréquences sont exactes.** Une PLL donne `CLKOUT` = `CLKIN` × (`FBDIV_SEL` + 1) / (`IDIV_SEL` + 1), et ses
  sorties `CLKOUTP` (déphasée, rapport cyclique réglable), `CLKOUTD` (divisée) et `CLKOUTD3` (par trois). Aucune
  période n’est arrondie : 27 MHz × 11 / 4 donne 742 500 fronts en 10 ms, et deux horloges qui montent ensemble sur le
  papier montent ensemble dans le design. Les chronogrammes et le fichier VCD datent ces fronts à la picoseconde.
- **Le verrouillage prend du temps.** `LOCK` monte 64 périodes de `CLKIN` après la fin du reset ; les sorties ne
  battent pas avant. La durée réelle dépend de la puce : un design ne doit pas compter sur cette valeur.
- **Un réglage hors des limites est signalé.** Le comparateur de phase, le VCO et la sortie ont chacun leur plage dans
  la description de la puce (`clocking`). Hors de l’une d’elles, la PLL ne se verrouille pas, et la section Design
  donne la fréquence fautive et la plage permise.
- **L’oscillateur interne est à sa fréquence nominale.** Le fabricant ne la garantit qu’à 5 % près : pour une liaison
  série ou une mesure de temps, partez du quartz de la carte.
- **Le reste du circuit garde sa base de temps.** Ce qu’un design fait sur une broche entre deux cycles de cette base
  (54 MHz) est vu au cycle où cela tombe, soit à 18,5 ns près.

Une horloge connectée coûte en vitesse à proportion de sa fréquence : ne connectez que les sorties utiles.

Ne sont pas modélisés, et sont signalés : les diviseurs, la phase et le rapport cyclique changés en marche (`DYN_…`),
la contre-réaction externe (`CLKFB_SEL`) et une PLL nourrie par de la logique. La gigue et les retards fins (`FDLY`)
sont ignorés.

Déclarez ces primitives depuis les deux bibliothèques de Yosys :

```bash
yosys -p "read_verilog -lib +/gowin/cells_sim.v +/gowin/cells_xtra_gw1n.v; read_verilog top.v; hierarchy -check -top top -purge_lib; proc; opt; memory -nomap; opt; write_json top.json"
```

### Trois états

La haute impédance existe là où est une broche, et nulle part ailleurs (décision de l’ADR 0014) :

```verilog
inout wire sda;
assign sda = oe ? 1'b0 : 1'bz;   // Une ligne à collecteur ouvert, comme en I2C
wire seen = sda;                 // Ce que la broche montre
```

- Yosys garde `1'bz` comme une constante d’un multiplexeur ; la passe `tribuf` en fait un tampon à trois états :
  `proc; tribuf; opt; memory -nomap; opt`. Sans elle, le `z` se lit 0 et la broche est pilotée en permanence (ou la
  netlist est refusée pour un fil à deux pilotes, quand le port est bidirectionnel).
- Tampon validé, la broche est une sortie au niveau donné ; tampon invalidé, elle redevient une entrée, avec son
  tirage si les contraintes en demandent un (`PULL_MODE=UP`).
- Dans le design, le bit d’un port bidirectionnel se lit comme une entrée : c’est le niveau de la broche, qu’elle soit
  pilotée par le design ou par le circuit. Un port bidirectionnel sans tampon est une entrée.
- Un port de sortie derrière un tampon se lit, à l’intérieur du design, au niveau que le design pilote, et 0 quand
  il est relâché.
- `Design::releasable`, `drives` et `driven` disent si un bit peut être relâché, s’il est piloté, et à quel niveau ;
  `statistics().releasableBits` les compte.
- Non modélisé : un bus à trois états interne, un état indéfini (`x`), deux tampons sur un même bit.

## Puces décrites

`fpgas/<nom>.json` suit `schemas/fpga.schema.json` et est embarqué dans l’exécutable.

| Puce | Boîtier | E/S | LUT4 | Registres | Carte |
|---|---|---:|---:|---:|---|
| GW1NSR-4C | QFN48P | 39 | 4 608 | 3 456 | Sipeed Tang Nano 4K |
| GW1NR-9 | QFN88P | 71 | 8 640 | 6 480 | Sipeed Tang Nano 9K |

Ces descriptions sont produites par `tools/apicula2json/apicula2json.py` à partir de la base de puces de
[Project Apicula](https://github.com/YosysHQ/apicula) : noms des broches, banque, fonctions spéciales, et décompte des
ressources. La base ne recense que les E/S utilisateur ; les autres broches du boîtier (alimentations, masses) sont
marquées comme telles sans être distinguées.

`clockHz` est la base de temps de la simulation (54 MHz) : la demi-période de tout oscillateur doit en être un nombre
entier de cycles, ce qui est le cas du quartz de 27 MHz des deux cartes. `oscillators` dit l’horloge que la carte de
référence de la puce amène sur une broche : 27 MHz sur la broche 45 du GW1NSR-4C (Tang Nano 4K) et sur la broche 52 du
GW1NR-9 (Tang Nano 9K). La puce seule n’a pas d’horloge : c’est le circuit qui la lui donne (`chip.oscillators`,
`{"pin": 45, "hz": 27000000}`), et un circuit créé pour cette puce commence avec celle de sa carte de référence.

## La carte Tang Nano 4K

`boards/tang-nano-4k` est la carte de Sipeed, posée à côté de la plaque comme la Mega 2560 (voir
[CIRCUITS](CIRCUITS.md)) et reliée par des fils depuis ses deux rangées de 22 broches. La table vient du schéma de
Sipeed (`Tang_Nano_4K_3603_Schematic`, connecteurs P6 et P7) ; `tools/boards/tang_nano.py` l’écrit, et
`tests/unit/CircuitTangNanoTests.cpp` la vérifie contre une seconde copie.

![Une Tang Nano 4K à côté d’une plaque : la touche S2 tenue allume la LED de la carte](images/tang-nano-4k.png)

| Sur la carte | Broche | Comportement |
| --- | --- | --- |
| Oscillateur de 27 MHz | 45 | L’horloge du circuit (`chip.oscillators`) |
| LED | 10 | Allumée quand la broche est haute (330 Ω vers la masse, et 1 kΩ qui tient la broche basse) |
| Touche S1 | 14 | Basse quand la touche est tenue ; tirée à 1,8 V par 100 kΩ |
| Touche S2 | 15 | Idem |

- Un point porte le numéro de la broche du boîtier, comme le brochage publié par Sipeed : `@10`, `@15`. Les
  alimentations sont `@3V3`, `@5V`, `@2V5`, `@1V8`, `@GND` et `@GND-2`.
- `@3V3` est le rail d’alimentation du circuit (la puce est à 3,3 V) ; les autres potentiels sont imposés sur leur
  point.
- Les touches se tiennent au pointeur ou au clavier, comme un bouton poussoir de la plaque ; leurs identifiants sont
  `board:s1` et `board:s2`, celui de la LED `board:led`.
- Non modélisé : les condensateurs des touches, le pont USB (JTAG seulement sur cette carte), la prise HDMI et ses
  tirages, la mémoire flash, le Cortex-M3 de la puce. La couleur de la LED n’est pas sourcée.
- **Banques d’E/S.** La carte alimente la banque 3 (broches 13 à 23, dont les touches) en 1,8 V et la banque 2
  (broches 27 à 35) en 2,5 V : `"banks": {"2": 2.5, "3": 1.8}` dans `board.json`. Une broche de ces banques pilote
  son niveau haut, est tirée vers le haut et lit son niveau à la tension de sa banque ; les autres sont à 3,3 V, la
  tension de la puce. Une sortie de la banque 3 n’atteint donc pas le seuil haut d’une entrée à 3,3 V ou à 5 V, comme
  sur la carte. Sur un adaptateur, toutes les banques sont à 3,3 V. La vue « Pins », l’oscilloscope et l’outil
  `read_pins` de l’agent montrent cette tension, et un clic qui met une broche à l’état haut l’y met.

## La carte Tang Nano 9K

`boards/tang-nano-9k` porte le GW1NR-9. La table vient des schémas de Sipeed (`Tang_Nano_9k_3672_Schematic` et
`Tang_nano_9K_3674_schematics`, connecteurs J5 et J6, identiques sur ce point) et de la sérigraphie du dos de la carte,
qui imprime le numéro de la broche à côté de chaque position.

![Une Tang Nano 9K à côté d’une plaque : la LED 1 allumée par une broche basse](images/tang-nano-9k.png)

| Sur la carte | Broche | Comportement |
| --- | --- | --- |
| Oscillateur de 27 MHz | 52 | L’horloge du circuit (`chip.oscillators`) |
| LED 1 à 6 | 10, 11, 13, 14, 15, 16 | **Allumée quand la broche est basse** : l’anode est au 1,8 V de la carte, sans résistance |
| Touche S1 | 4 | Basse quand la touche est tenue ; tirée à 1,8 V par 10 kΩ |
| Touche S2 | 3 | Idem |

- La banque 3 est à 1,8 V (`"banks": {"3": 1.8}`) : les LED, les touches et les broches 79 à 86 du connecteur du haut.
  Les banques 1 et 2 sont à 3,3 V.
- Les LED, les touches et le 1,8 V n’ont pas de position sur les connecteurs : ce sont des points internes de la carte
  (`board:led1` à `board:led6`, `board:s1`, `board:s2`), qu’un fil n’atteint pas.
- Quelle touche est S1 : les schémas nomment les signaux dans un sens et les composants dans l’autre, avec une note de
  révision sur la sérigraphie. S1 sur la broche 4 et S2 sur la broche 3 est ce que la carte actuelle imprime, d’après
  le placement des composants ; c’est une déduction, pas une lecture directe.
- Non modélisé : la ligne série vers le pont USB (broches 17 et 18), la carte TF, la mémoire flash, les prises HDMI et
  d’écran et leurs tirages, les condensateurs et les diodes des touches. La couleur et la tension directe des LED ne
  sont pas dans le schéma (jaune, 1,6 V ici, soit 8 mA à travers la sortie de la broche).

## Placer un design

Un fichier de contraintes Gowin (`.cst`) dit où va chaque bit de chaque port :

```text
IO_LOC "clk" 45;
IO_LOC "led" 10;
IO_PORT "button" PULL_MODE=UP;
IO_LOC "button" 15;
```

`fpga::Constraints::parseCst` lit `IO_LOC` (numéro de broche ou nom, `IOT7A`) et le `PULL_MODE` de `IO_PORT` ; les
autres instructions ne disent rien que la simulation utilise. Un tirage vers le haut est celui de la broche ; un tirage
vers le bas est lu mais non modélisé : une broche n’en a pas dans SiliconForge, et une entrée que rien ne pilote se
lit déjà basse. `Device::configure(design, contraintes)` refuse, à la
ligne de la contrainte, un port absent du design, une broche que le boîtier n’a pas ou qu’un autre bit occupe, un
port large sans indice, un port bidirectionnel.

`Device::setOscillator("45", 27'000'000)` alimente une broche par une horloge, comme le fait le quartz de la carte.
L’horloge atteint le design sans passer par la broche : un instrument posé sur cette broche ne la voit pas.

## Dans la fenêtre

### Signaux internes d’un design

La fenêtre suit des signaux du design, et non plus seulement les broches (#347). Avec un FPGA, la barre des appareils
du banc propose « Design signals » :

![L’appareil Design signals : le compteur du clignotant et sa LED, le compteur écrit en hexadécimal](images/design-signals.png)

- **Signals…** ouvre la liste des signaux du design, rangés par leur chemin dans la hiérarchie (un module instancié
  est un groupe qui se replie). Un filtre cherche par nom ; les noms que Yosys a donnés sont montrés sur demande.
- **Les ports du design sont ses broches.** Un signal qui est un port du design le dit, avec son sens et la broche où
  les contraintes l’ont placé (« out · pin 10 ») ; **Tick the ports** les coche tous. Suivi avec les signaux internes,
  un port montre ce que fait sa broche telle que le design la voit, sur le même axe de temps qu’eux. Ce que le circuit
  fait de la broche (une tension, une charge) reste l’affaire des instruments du banc.

  ![Le choix des signaux du clignotant : l’horloge, la touche et la LED sont des ports, chacun avec sa broche](images/design-signals-ports.png)
- Un signal d’un bit est une ligne ; un bus est une bande qui porte sa valeur, en hexadécimal, en décimal ou en binaire.
  La valeur à droite de chaque nom est celle du bord droit du tracé.
- **Live** suit le design ; un glissement du tracé le fige pour regarder en arrière. La molette et les boutons − et +
  changent la base de temps.
- **Deux curseurs mesurent.** Un clic sur le tracé pose le curseur A, un clic avec Maj le curseur B ; chacun se pose
  sur le changement le plus proche quand il y en a un à moins de six pixels. La barre dit l’intervalle entre eux et sa
  fréquence (« Δt 74.1 ns · 1/Δt 13.50 MHz »), et les lignes donnent les valeurs au curseur A. « Clear cursors » les
  retire.

  ![Deux curseurs sur le compteur du clignotant : l’intervalle entre deux changements et sa fréquence](images/design-signals-cursors.png)
- **Un déclenchement fige l’affichage sur un changement.** « Trigger » choisit un signal suivi, et ce qu’on attend de
  lui : un front montant, un front descendant, ou tout changement (pour un bus, montant veut dire de zéro à une autre
  valeur). C’est la capture de l’application qui attend, pas la fenêtre, qui ne lit que la fin de ce que fait un
  design : le changement n’est pas manqué parmi des millions d’autres. La capture continue pour la moitié de ce
  qu’elle garde, puis s’arrête ; l’affichage se fige avec l’instant du changement en son milieu, marqué « T », et
  montre ce que le design a fait avant et après. **Live** réarme : ce que le signal a fait pendant l’arrêt ne
  déclenche rien, c’est son changement suivant qui est attendu, fût-il immédiat. Une remise à zéro commence une autre
  capture, où le déclenchement attend encore.

  ![Le déclenchement sur la LED du clignotant : l’affichage figé sur l’instant où elle s’allume](images/design-signals-trigger.png)
- **Un déclenchement attend aussi une valeur.** « = value » fige l’affichage à l’instant où le signal prend la valeur
  tapée à côté, en hexadécimal (`0x2A`), en binaire (`0b101010`) ou en décimal (`42`) : l’état d’un automate, une
  adresse, un compteur qui arrive à son terme. Une valeur que le signal ne peut pas prendre (trop large pour lui) est
  refusée, et dite à côté du champ.

  ![Le déclenchement sur une valeur : l’affichage figé à l’instant où le compteur prend 5](images/design-signals-trigger-value.png)
- **Export VCD** écrit ce qui est gardé de ces signaux, avec leur hiérarchie.
- Le bouton × d’une ligne arrête le suivi de ce signal.
- **Le choix est gardé pour chaque design**, par le nom de son module sommet, avec les préférences de la fenêtre.
  L’application oublie ce qui était suivi quand elle redémarre ou quand la puce n’est plus un FPGA ; le design qui
  revient retrouve ses signaux dès que l’appareil est montré, ceux qu’il a encore, à la place de ce que l’application
  avait reporté du design précédent (les signaux que les deux ont). Ne plus rien suivre d’un design est un choix gardé
  aussi ; un design pour lequel aucun choix n’a été fait garde ce qui a été reporté.

Ce que cela n’est pas encore : les signaux du design ne sont pas tracés dans l’analyseur logique avec les broches (un
port du design, lui, est un signal du design : `led`, `clk`), le déclenchement attend un changement ou une valeur
d’un seul signal et non une combinaison de plusieurs, et le choix des signaux n’est pas gardé avec la session. La fenêtre lit 20 000
changements de part et d’autre de celui du déclenchement, pas toute la capture : l’export VCD, lui, écrit tout ce qui
est gardé.

Le pont les sert par cinq fonctions :

| Fonction | Rôle |
| --- | --- |
| `sf.design.signals()` | `{"signals": [{"name", "width", "hidden"}], "watched": [noms]}` : les signaux du design avec leur chemin (`uart.tx.counter`), `hidden` pour ceux que Yosys a nommés. Un port du design a aussi `"port": {"direction": "input"\|"output"\|"inout", "pins": [...]}` : la broche de chaque bit, poids faible d’abord, `null` pour un bit que les contraintes ne placent pas. Vide sans FPGA ou sans design |
| `sf.design.watch(noms)` | Suit ces signaux (un tableau JSON de noms, 64 au plus) à la place des précédents. Refusé en bloc par `siliconforge.unknownSignal` (`<nom>: …`), `siliconforge.notAnFpga` ou `siliconforge.overLimit` |
| `sf.design.changes({"epoch", "cursor", "tail"})` | Les changements depuis le curseur : `{"epoch", "first", "from", "next", "now", "clockHz", "signals", "changes": [[cycle, signal, valeur]]}`, la valeur étant ses bits, poids fort en tête. Avec `tail`, un lecteur en retard de plus d’un appel (16 384 changements) reçoit les derniers plutôt que les suivants |
| `sf.design.trigger({"signal", "edge", "value"})` | Arme un déclenchement sur un signal suivi, à la place du précédent : `edge` vaut `rising` (par défaut), `falling`, `change`, ou `equals` pour l’instant où le signal prend `value` (un nombre, ou un texte `"0x2A"`, `"0b101010"`, `"42"` ; rendu en hexadécimal). La capture continue jusqu’à ce changement, puis pour la moitié de ce qu’elle garde, et s’arrête ; `sf.design.changes` le dit par `trigger`, `triggered` (`{"cycle", "change"}`) et `stopped`. Armer de nouveau la laisse relever ; un `signal` vide désarme. Refusé par `siliconforge.unknownSignal` |
| `sf.design.vcd()` | Les changements gardés, en VCD, avec la hiérarchie des signaux |

- Les signaux suivis sont relevés à chaque front, tant qu’il y en a : la simulation est plus lente pendant ce temps.
- Les 262 144 derniers changements sont gardés ; un lecteur en retard repart du plus ancien (`first`). `values` donne
  ce que valait chaque signal juste avant le premier changement rendu, et le VCD commence par ces valeurs.
- `epoch` change à chaque nouvelle capture : une remise à zéro, un autre design, un autre choix de signaux. Les
  changements sont alors rendus depuis le premier.
- Un autre design chargé garde le suivi des signaux qu’il a encore ; une autre puce l’oublie.
- La trame d’état dit combien de signaux sont suivis (`design.watched`).

### Ce que la fenêtre montre

- **Nouveau projet.** La carte « New » propose l’environnement FPGA et ses puces. Le GW1NSR-4C est proposé d’abord sur
  sa carte, la Tang Nano 4K (voir plus bas), posée à côté d’une plaque. Une puce peut aussi être posée sur la carte
  d’adaptation de son boîtier (`boards/breakout-qfn48`, `boards/breakout-qfn88`) : deux rangées de broches au pas de la
  plaque, chaque broche du boîtier sur la broche de même numéro. La QFN-88 occupe 44 colonnes et demande la plaque
  de 60.
- **Charger un design.** À la place du firmware, « Load design… » prend deux fichiers choisis ensemble : la netlist
  que Yosys a écrite (`.json`) et ses contraintes (`.cst`). Les deux fichiers déposés ensemble sur la fenêtre sont pris
  de même. Ce qui ne convient pas est dit avec son endroit
  (`netlist/modules/top/cells/ram: …`, `constraints/3: …`). Côté pont : `sf.loadDesign(nom, netlist, contraintes)`,
  refusé avec `siliconforge.invalidDesign` ou `siliconforge.notAnFpga`.
- **Trame d’état.** `environment` vaut `fpga`, `processor` est faux, et `design` dit ce que la puce exécute
  (`top`, `cells`, `registers`, `latches`, `memoryBits`, `ports`, `settled`), `null` sans design.
- **Brochage.** La vue « Pinout » suit le boîtier : un QFN est dessiné avec ses broches sur quatre côtés, numérotées
  autour du boîtier depuis le coin de son point, à sa taille (le panneau défile). Un clic sur le nom d’une broche la
  pilote, comme pour un microcontrôleur.
- **Design.** Là où sont les registres d’un processeur, le panneau dit ce que le design contient : son module
  sommet, ses cellules, ses bits de registres, de verrous et de mémoires, ses ports, et s’il ne se stabilise pas.
- **Le panneau « Design ».** Là où un microcontrôleur montre ses registres, le panneau dit ce que contient le design
  (cellules, bits de registre, mémoires, ports) et porte ce nom.
- **Ce qu’un FPGA n’a pas.** Le moniteur série et les témoins `L`, `TX` et `RX` ne sont pas montrés ; le bouton « Step »
  est désactivé ; la section Design n’a ni drapeaux ni vue de débogage (points d’arrêt, pile, mémoire), qui sont ceux
  d’un processeur.

  ![La fenêtre d’un GW1NSR-4C sans design : la section Design dit seulement ce que le design contient](images/design-section.png)
- **Une fenêtre par environnement.** La fenêtre se compose d’après la puce qu’elle montre (`ui/environments.js`), sans
  être rechargée, et garde une disposition pour chaque environnement : la vue de la plaque, les sections repliées,
  l’onglet de la colonne latérale et les appareils du banc que vous laissez à un FPGA ne changent pas ceux d’un
  microcontrôleur. La galerie « Open an example… » montre d’abord les exemples de l’environnement de la fenêtre.

  ![La galerie des exemples dans la fenêtre d’un FPGA : ses exemples d’abord, puis ceux des microcontrôleurs](images/examples-environment.png)
- **Exemple de l’afficheur 7 segments.** « FPGA 7-segment counter » (`designs/segments`, circuit `fpga-segments`) :
  une Tang Nano 4K compte de 0 à 9 sur un afficheur à cathode commune posé sur la plaque, un chiffre par demi-seconde.
  Les segments a à g sont reliés par sept fils et sept résistances de 150 Ω aux broches 39, 40, 41, 42, 43, 47 et 48
  du connecteur du haut, dont la banque est à 3,3 V. La table des chiffres devient une ROM du design ; la touche S2
  tient le chiffre affiché.

  ![L’exemple FPGA 7-segment counter : une Tang Nano 4K et son afficheur sur la plaque](images/fpga-segments.png)

- **Exemple de modulation de largeur d’impulsion.** « FPGA PWM » (`designs/pwm`, circuit `fpga-pwm`) : la LED d’une
  Tang Nano 4K respire. Une impulsion est répétée 824 fois par seconde, et sa largeur monte puis descend en 255 pas, soit
  0,62 s par respiration ; la touche S2 tient la largeur où elle est. L’analyseur logique montre l’impulsion.

  ![L’exemple FPGA PWM : l’analyseur logique montre l’impulsion de la broche 10](images/fpga-pwm.png)

- **Exemple du compteur.** « FPGA counter 9K » (`designs/counter`, circuit `fpga-9k-counter`) : les six LED de la
  Tang Nano 9K comptent en binaire, quatre fois par seconde, une LED allumée valant 1 ; la touche S1 tient le compte à
  zéro, la touche S2 l’arrête. L’analyseur logique montre les six broches.

  ![L’exemple FPGA counter 9K : l’analyseur logique suit les six broches des LED](images/fpga-counter-9k.png)

- **Exemple sur la Tang Nano 9K.** « FPGA blink 9K » (circuit `fpga-9k-blink`) : la même netliste, placée par
  `designs/blink/tang-nano-9k.cst`. La LED 1 de la carte clignote ; elle s’allume quand sa broche est basse, si bien
  que la touche S2, qui tient le compteur à zéro, la laisse allumée.
- **Exemple des horloges internes.** « FPGA clocks » (`designs/clocks`, circuit `fpga-clocks`) : deux LED clignotent
  une fois par seconde, celle de la carte par une PLL nourrie par le quartz, celle de la plaque par l’oscillateur de la
  puce. La touche S2 arrête la PLL. Sur une vraie carte, les deux LED se décalent peu à peu.

  ![L’exemple FPGA clocks : les deux LED et les horloges nommées dans la section Design](images/fpga-clocks.png)

- **Exemple série.** « FPGA serial hello » (`designs/hello`, circuit `fpga-hello`) : le design lit « Hello, FPGA! »
  dans une ROM et l’émet à 115 200 bauds sur la broche 18, quatre fois par seconde ; l’analyseur logique le décode.
- **Exemple.** « FPGA blink » (`designs/blink`, circuit `fpga-blink`) : une Tang Nano 4K à côté d’une plaque. La LED
  de la carte (broche 10) clignote avec une période de 0,62 s, ainsi qu’une seconde LED posée sur la plaque et reliée
  par deux fils à la broche 10 et à la masse de la carte ; la touche S2 les retient éteintes.

Le design chargé est gardé avec la session, comme un firmware (`.session/design.json` : la netlist et les contraintes
en un document) ; à la réouverture, la puce est configurée de nouveau.

Dans la fenêtre native, l’entrée du menu qui ouvre un firmware ouvre le design : deux dialogues du système, la
netlist puis les contraintes.

La tension vient de la puce (`supplyVoltage`, 3,3 V pour ces deux FPGA) : le rail d’alimentation du circuit, les
sorties à l’état haut, les tirages et les seuils des entrées sont à cette tension, et l’oscilloscope s’y met à
l’échelle (#304). Limite : une seule tension pour toute la puce ; les banques d’E/S n’ont pas la leur.

## Observer les signaux internes

`fpga::Trace` suit des signaux du design par leur nom, avec leur chemin dans la hiérarchie (`uart.tx.counter`) et leur
largeur ; `Device::record(&trace)` les relève chaque fois que le design se stabilise, et `Trace::vcd(clockHz)` écrit
un fichier VCD qu’un visualiseur de chronogrammes (GTKWave, Surfer) ouvre. `Design::memories()` et
`Design::memoryWord()` donnent le contenu des mémoires.

## Vérification

`tests/data/fpga/` contient des sources Verilog, les netlists que Yosys en a faites et, pour chacune, la trace de
référence calculée par Icarus Verilog à partir du **source** ; le moteur rejoue les mêmes entrées sur la **netlist**
et doit lire les mêmes sorties (`tests/unit/FpgaDesignTests.cpp`, `tests/data/fpga/README.md`). Les tests n’ont besoin
ni de Yosys ni d’Icarus.

## Vitesse

`tests/bench/FpgaBench.cpp` mesure le moteur sur les designs de `tests/data/fpga`, placés sur un GW1NSR-4C cadencé
à 27 MHz ; `docs/benchmarks/fpga-engine.json` garde les chiffres. Mesure du 2026-12-29 (Intel Core i7-8700, Windows,
MSVC, Release), en millions de périodes d’horloge simulées par seconde ; le temps réel est à 27.

| Design | Avant #328 | Après |
|---|---:|---:|
| `blink`, la LED et trois bits du compteur sur des broches | 5,9 | 8,9 |
| `blink`, la LED seule sur une broche | 7,0 | 16,0 |
| `registers` (deux fronts, compteur en cascade) | 2,4 | 4,4 |
| `alu`, entrées immobiles | 12,9 | 19,2 |
| `alu` en portes | 8,5 | 11,0 |
| `memories`, écrites à chaque front | 4,4 | 4,4 |

Une seconde mesure dit où part le temps. La puce cadencée sans design sur son horloge simule 128 millions de
périodes par seconde : sa boucle coûte 8 ns par période. Le clignotant piloté et stabilisé à chaque front, sans la
puce, en simule 21,6 millions : 46 ns par période. Le temps est donc dans la stabilisation du design, pas dans la
puce. Stabiliser en une passe le front d’une horloge qui est une entrée (quand aucun registre n’en cadence un autre
et qu’aucune remise à zéro n’agit sans horloge) porte le design seul à 27,6 et le clignotant avec sa LED à 19,4.

Quand les horloges d’un design sont des entrées, un front ne relit que les registres et les ports d’écriture dont une
entrée a changé depuis leur dernier front (#297) ; une remise à zéro sans horloge est admise tant qu’elle est inactive.
Mesuré le 2026-12-31 : `alu` passe de 18,8 à 34,1 millions de périodes par seconde, `alu` en portes de 10,4 à 34,2,
`memories` de 4,5 à 36,5. Ces designs ont ici des entrées immobiles : c’est le gain de registres au repos, comme ceux
d’un port série entre deux bits. Le clignotant n’y gagne rien (son seul registre change à chaque front). `registers`,
dont un compteur en cascade fait d’un registre une horloge, reste sur l’ancienne voie et perd 5 %.

Le moteur reste plus lent que le temps réel à 27 MHz pour un design dont tout bouge : une seconde du clignotant demande 1,4 s. Une sonde
temporaire a mesuré 8 ns pour une stabilisation qui n’a rien à faire et 24 ns pour un front dont le registre garde sa
valeur : ce sont des coûts fixes par front, que seul un profil d’exécution permettra de réduire encore. Ce qui a
été gagné : les entrées sont trouvées une fois (`Design::input`), le front qu’aucune cellule ne suit n’est pas
simulé (le front descendant d’une horloge qui ne cadence que sur son front montant), et seuls les bits qu’une broche
montre sont surveillés. Une sortie qui bascule à chaque période coûte l’appel de ses observateurs, comme pour un
microcontrôleur.

## Outils

### Ce que l’application trouve sur le poste

L’application n’embarque aucun compilateur ([ADR 0014](adr/0014-cibles-programmables-et-fpga.md), décision 7) : elle
cherche la chaîne installée et dit ce qui manque (#346). `sf.toolchain()` rend :

```json
{"ready": true, "suite": null, "suiteVariable": "SILICONFORGE_OSS_CAD_SUITE", "ghdlVariable": "SILICONFORGE_GHDL",
 "problem": null,
 "tools": [{"name": "yosys", "role": "…", "needed": true, "found": true, "path": "…", "version": "Yosys 0.72 …"}]}
```

- Les programmes cherchés : `yosys` (le seul nécessaire pour exécuter un design), `nextpnr-himbaechel`, `gowin_pack`,
  `openFPGALoader`, `iverilog` et `ghdl`. Chacun est cherché dans le `PATH` de l’application.
- Une suite décompressée mais non activée se désigne par la variable `SILICONFORGE_OSS_CAD_SUITE`, le dossier qui
  contient son `bin` : ses dossiers `bin` et `lib` passent alors en tête du `PATH` donné aux commandes d’un
  projet, comme le ferait le script `environment` de la suite. Une variable qui ne désigne pas une suite est dite
  (`problem`).
- GHDL se désigne de même par `SILICONFORGE_GHDL`, le dossier qui contient son `bin`. Il vient après la suite : là où
  elle a un GHDL, c’est le sien qui est lancé.
- `ready` vaut vrai quand Yosys est là. Sa version est celle qu’il donne à `yosys -V`.
- Le service (`--saas`) ne lance aucune commande et n’a pas cette fonction ; `sf.mode()` le dit par `build`.

Les commandes d’un projet sont lancées par `process::shell` (`apps/siliconforge/Process.hpp`) : une ligne donnée à
l’interpréteur du système (`cmd` sous Windows, `sh` ailleurs), dans le dossier du projet, sans entrée, avec une
limite de temps et une limite sur la sortie gardée ; ce qu’elle a lancé est arrêté avec elle.

### La chaîne retenue

La chaîne ouverte retenue est [OSS CAD Suite](https://github.com/YosysHQ/oss-cad-suite-build). Constat sur la
distribution Windows du 2026-12-28 : Yosys 0.72, Icarus Verilog, nextpnr-himbaechel, `gowin_pack` et openFPGALoader y
sont ; GHDL et son greffon Yosys n’y sont pas. La distribution Linux de la même date les a. Sous Windows, une version
publiée par GHDL la complète ([En VHDL](#en-vhdl)) : le VHDL se construit alors par les mêmes commandes sur les deux
systèmes.
