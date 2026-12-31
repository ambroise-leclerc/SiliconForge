# ADR 0014 — Cibles programmables : puce générique, facette processeur, FPGA par netlist

- Statut : proposée
- Date : 2026-12-28
- Épiques : [#294](https://github.com/ambroise-leclerc/SiliconForge/issues/294) (socle, stories #302 à #306),
  [#297](https://github.com/ambroise-leclerc/SiliconForge/issues/297) (moteur),
  [#298](https://github.com/ambroise-leclerc/SiliconForge/issues/298) (cibles Gowin),
  [#299](https://github.com/ambroise-leclerc/SiliconForge/issues/299) (chaîne HDL),
  [#301](https://github.com/ambroise-leclerc/SiliconForge/issues/301) (carte réelle et outils industriels)

## Contexte

SiliconForge doit accueillir des FPGA à côté des microcontrôleurs : une puce posée sur le circuit, que la personne
programme, et dont les broches agissent sur les composants. La différence est dans ce qu’on y charge : une description
matérielle, pas un programme.

**La première cible.** Le MAX 10 d’Altera, envisagé d’abord, est écarté : ancien, coûteux, et sans chaîne ouverte
jusqu’au bitstream (Yosys sait synthétiser pour lui, mais le placement-routage reste celui de Quartus). La famille
Gowin des cartes Sipeed Tang Nano coûte une quinzaine de dollars la carte et dispose d’une chaîne entièrement ouverte :
Yosys (`synth_gowin`), nextpnr-himbaechel, Apicula (`gowin_pack`) et openFPGALoader. La Tang Nano 4K (GW1NSR-4C) est
la première cible, la Tang Nano 9K (GW1NR-9) la seconde.

**Ce que le code permet aujourd’hui**, vérifié dans les sources :

- **Le circuit ne demande presque rien à la puce.** `Circuit::attach` (`src/circuit/Circuit.cpp`) n’utilise que
  `chipJson()`, `pin()`, `clockHz()`, `cycles()`, `schedule()` et `cancel()`, puis les `Pin`. Il n’appelle ni `load`,
  ni `step`, ni `registers`.
- **Tout le reste suppose un processeur AVR**, contrairement à ce qu’annonce l’[ADR 0001](0001-architecture-multi-cible.md) :
  - `schemas/mcu.schema.json` fixe `architecture` à `avr` et rend obligatoires `memories`, `cpu`, `vectors`,
    `registers` et `peripherals` ;
  - `mcu::loadJson` (`src/mcu/Description.cpp`) rend toujours un `avr::Device` ; `src/mcu/Registry.cpp`,
    `builtinDescription` et `src/CMakeLists.txt` énumèrent trois puces ;
  - l’alimentation vaut 5 V en dur (`circuit/Circuit.hpp`, `apps/siliconforge/WebBridge.hpp`) ;
  - un boîtier a un nombre pair de broches numérotées de 1 à n et des ports nommés `P[A-Z][0-7]` ;
  - un scénario exige un `firmware` HEX ou ELF ; la trame d’état porte toujours `pc`, `symbol` et `registers`.
- **Une seule horloge.** Le temps est compté en cycles de `clockHz()` ([ADR 0002](0002-modele-temporel.md)).
- **L’application ne lance aucun compilateur.** La personne ou l’agent compile dans le terminal, puis charge le
  binaire. Le mode SaaS n’a ni terminal ni compilateur, et son isolation repose sur le fait que le firmware est
  interprété, jamais exécuté nativement ([ADR 0012](0012-double-nature-et-mode-saas.md), décision 8).
- **Un projet est un dossier**, sans manifeste : rien ne dit ce qu’il vise.

## Décision

### 1. `core::Device` et la facette `core::Processor`

`core::Mcu` est scindé.

| Interface | Contenu | Qui s’en sert |
| --- | --- | --- |
| `core::Device` | `name`, `architecture`, `clockHz`, `chipJson`, `reset`, `run`, `schedule`, `cancel`, `cycles`, `pins`, `serialPorts`, demande d’arrêt | `Circuit`, `Simulation`, `testing::Bench`, `scenario`, `instruments`, `WebBridge` |
| `core::Processor` | `load(ProgramImage)`, `step`, `programCounter`, `registers`, `namedRegisters`, `readMemory`, `debugger`, `symbolAt` | Vue Debug, points d’arrêt, chargement d’un firmware |

`Device::processor()` rend la facette ou un pointeur nul. `Mcu` reste le nom d’une puce qui a les deux : l’existant
n’est pas renommé. Comme dans l’ADR 0001, ces interfaces virtuelles ne sont traversées qu’à gros grain.

Cette couture sert aussi les familles RISC-V et ARM : elles implémentent `Processor` sans rien devoir à l’AVR.

### 2. Un FPGA exécute une netlist interprétée

Ce qu’on charge dans un FPGA est une **netlist Yosys au format JSON** (`write_json` après une synthèse générique :
cellules mot à mot comme `$add` et `$mux`, bascules `$dff`, mémoires `$mem_v2`). C’est l’équivalent du fichier HEX.

Le moteur `arch/fpga` :

- valide la netlist et rend une erreur localisée par un pointeur JSON, comme les autres chargeurs ;
- la compile en une forme évaluable sans compilateur C++ : ordre topologique de la logique combinatoire, table des
  bascules par domaine d’horloge ;
- n’évalue que sur les fronts d’horloge et les changements d’entrée, par des événements de l’ordonnanceur existant :
  un design à l’arrêt ne coûte rien, dans l’esprit de l’ADR 0002 ;
- simule à deux états, la haute impédance n’existant qu’aux broches (#345) ; les valeurs initiales viennent de la
  netlist ;
- expose ses signaux internes (nom hiérarchique, largeur) à la capture des instruments ;
- ne connaît aucun fabricant : les primitives d’une famille sont des cellules nommées qu’elle fournit.

Conséquences recherchées : mêmes entrées, mêmes résultats ; un design se téléverse en mode SaaS comme un firmware,
sans rien exécuter nativement ; un banc de test reste reproductible.

**Base de temps.** `clockHz()` d’un FPGA est une base de temps entière, celle de la description de la puce (54 MHz).
Le circuit et les instruments datent en cycles de cette base. Les horloges que le design fabrique, avec l’oscillateur
interne et les PLL, n’y ont en général pas de période entière : elles ont leur propre temps, un sous-multiple exact du
cycle calculé au chargement à partir de leurs rapports (#344). Trois autres voies ont été écartées : arrondir les
périodes (deux horloges de rapport simple se décaleraient peu à peu), élever la base de temps de toute la puce (le
circuit, les scénarios et les instruments en changeraient à chaque design) et refuser ces primitives. C’est la pratique
des simulateurs du domaine, dont le pas de temps est plus fin que toute horloge ; ce qui franchit une broche est vu au
cycle près.

### 3. Descriptions par famille

Le champ `architecture` d’une description choisit son schéma, sa validation et sa fabrique, par une table.

| `architecture` | Schéma | Dossier | Fabrique |
| --- | --- | --- | --- |
| `avr` | `schemas/mcu.schema.json` | `mcus/` | `avr::Device` |
| `fpga` | `schemas/fpga.schema.json` | `fpgas/` | `fpga::Device` |

Une description de FPGA donne : la famille (`gowin`), le boîtier, les broches et leurs banques, les tensions, les
ressources (LUT, bascules, mémoires par blocs, PLL) et les horloges disponibles. Les descriptions embarquées sont
découvertes à la configuration, comme les circuits et les composants.

Le boîtier se généralise : forme (`dual`, `quad`, `grid`), broches nommées librement, broches d’alimentation, groupes
de courant (port ou banque). La tension d’alimentation vient de la puce, et de la banque pour un FPGA.

### 4. Les cibles Gowin

- `fpgas/gw1nsr-4c.json` (Tang Nano 4K, QFN48) et `fpgas/gw1nr-9.json` (Tang Nano 9K, QFN88).
- Primitives modélisées : `OSC`/`OSCZ` et `rPLL`/`PLLVR` (rapports et phases exacts, verrouillage, plages de
  fonctionnement ; sans gigue), `IBUF`, `OBUF`, `IOBUF` et `TBUF`. Les BSRAM instanciées à la main restent à faire.
- Cartes `boards/tang-nano-4k` et `boards/tang-nano-9k` au format de l’[ADR 0013](0013-editeur-de-circuit.md) :
  LED, boutons et quartz 27 MHz sont des composants soudés sur la carte.
- **Limite annoncée** : le Cortex-M3 en dur du GW1NSR-4C (`EMCU`) n’est pas émulé tant qu’il n’existe pas de famille
  ARM. La Tang Nano 4K est traitée comme un FPGA seul, et l’interface le dit.

### 5. Le manifeste de projet

`siliconforge.json`, validé par `schemas/project.schema.json` :

```json
{
  "formatVersion": 1,
  "environment": "fpga",
  "board": "tang-nano-4k",
  "sources": ["rtl/top.v"],
  "top": "top",
  "build": [
    "yosys -q -p \"read_verilog rtl/top.v; synth -top top; write_json build/top.json\""
  ],
  "design": "build/top.json",
  "constraints": "tang-nano-4k.cst"
}
```

Le manifeste nomme aussi les contraintes qui placent le design (`constraints`), ajoutées à la réalisation (#306) :
une netliste ne se charge pas sans elles. Le guide est [PROJECT.md](../PROJECT.md).

Sans manifeste, le projet est un projet de microcontrôleur, comme aujourd’hui. Un scénario de banc nomme `firmware`
ou `design` ; la session enregistre l’un ou l’autre.

### 6. Langages

| Langage | Chemin | Statut |
| --- | --- | --- |
| Verilog, SystemVerilog | Lu par Yosys | Chemin nominal, sans dépendance de plus |
| VHDL | GHDL, qui l’écrit en Verilog (`ghdl synth`), puis Yosys | Pris en charge, par les mêmes commandes sur les trois systèmes. Le greffon `ghdl-yosys-plugin`, retenu d’abord, n’est distribué pour Windows par personne et est dit expérimental par ses auteurs. Qualifié sous Linux et sous Windows : un design à mémoire, table, entités à générique et automate rejoue la trace de référence d’Icarus Verilog, et la chaîne va jusqu’au bitstream (`docs/FPGA.md`, « En VHDL »). Pas essayé sous macOS |
| Amaranth, SpinalHDL, Chisel… | Génèrent du Verilog | Une commande du manifeste, sans prise en charge dédiée |

Le moteur ne lit que la netlist : un langage de plus ne le touche pas.

### 7. Qui construit

L’application n’embarque toujours aucun compilateur.

- Elle découvre la chaîne installée (OSS CAD Suite, qui existe pour Linux, macOS et Windows) et dit ce qui manque.
- `sf.build` lance les commandes du manifeste dans le dossier du projet, relit leurs messages en diagnostics de code
  `{file, line, column, severity, message}`, puis charge l’artefact. C’est une capacité du poste de travail, non
  enregistrée en mode SaaS (ADR 0012, décision 2).
- L’agent a les outils MCP `build` et `load_design`. Le terminal reste un chemin équivalent.
- Le rapport de synthèse (LUT, bascules, mémoires) est comparé aux ressources de la puce : un design qui n’y tient
  pas est signalé, même si le moteur saurait le simuler.

### 8. Qualification

Sur le modèle de l’[ADR 0006](0006-qualification-coeur.md) : un corpus de designs (compteurs, machines à états, UART,
mémoires, multiplieurs) est simulé par le moteur et par un simulateur de référence, et comparé cycle par cycle.
Chaque type de cellule de Yosys a son test. Ce que le moteur ne simule pas est écrit dans `docs/qualification/`.

### 9. Carte réelle et outils industriels

- Placement-routage et bitstream par nextpnr-himbaechel et `gowin_pack` ; la fréquence maximale est relue du rapport.
- Programmation par openFPGALoader, de la même manière sur les trois systèmes.
- Export d’un projet Gowin EDA (sources, contraintes `.cst` et `.sdc`) et des chronogrammes en VCD.
- Les contraintes de broches sont générées depuis le circuit : la broche où la personne a branché sa LED est celle
  du fichier `.cst`.

## Conséquences

- L’ADR 0001 est précisé : ajouter une famille demande aussi une entrée dans la table des descriptions, ce que le
  socle rend possible sans toucher aux autres.
- Les cibles AVR ne changent pas de comportement ; leurs tests et leurs mesures servent de garde-fou au socle.
- Un circuit garde une seule puce. Un FPGA et un microcontrôleur sur le même circuit demanderaient plusieurs puces et
  plusieurs bases de temps : hors de cet ADR.
- La vitesse d’un design simulé dépend de sa taille : elle est affichée, comme pour un microcontrôleur, et non promise
  en temps réel.
- Une chaîne externe entre dans le parcours nominal du poste de travail. Son absence doit se dire en une phrase, avec
  ce qu’il faut installer.

## Alternatives écartées

- **Co-simulation avec GHDL, NVC ou Verilator.** Couvre tout le langage, bancs de test compris, mais demande un
  simulateur installé à l’exécution, complique la reproductibilité et l’échange aux broches, et n’a pas sa place en
  mode SaaS. Reste possible plus tard pour les bancs de test non synthétisables.
- **CXXRTL.** Rapide, mais produit du C++ à compiler puis à exécuter nativement : contraire à l’isolation de
  l’ADR 0012 et à l’absence de compilateur à l’exécution.
- **Simuler la netlist après placement (LUT et bascules de la puce).** Fidèle au matériel, mais bien plus lent et lié
  à un fabricant. La netlist générique suffit à ce que voit le circuit ; le placement-routage reste nécessaire pour la
  carte réelle, où il a sa place.
- **Le MAX 10 en première cible.** Voir le contexte. Il reste accessible plus tard : le moteur est indépendant du
  fabricant, et un export de projet Quartus rejoindrait l’outil industriel.
- **Un format de netlist propre à SiliconForge.** Rien à y gagner : celui de Yosys est documenté et produit par tous
  les chemins retenus.

## Questions ouvertes

- Le greffon GHDL est-il fourni par OSS CAD Suite sous Windows ? Constat du 2026-12-29 sur la distribution du
  2026-12-28 : non, ni GHDL ni son greffon n’y sont (`docs/FPGA.md`). Le VHDL n’est donc pas homogène entre les
  systèmes avec cette seule distribution. Réglé (#299) : une version publiée par GHDL la complète sous Windows, trouvée
  dans le `PATH` ou par `SILICONFORGE_GHDL`, et le design passe par `ghdl synth` au lieu du greffon. Le dialogue qui
  démarre un design en VHDL prévient quand GHDL n’est pas sur le poste et dit où le trouver.
- Les états X et Z. Décidé pour Z (#345) : la haute impédance existe aux ports du sommet, où est une broche. Un tampon
  à trois états y pilote ou relâche la broche, et le design relit le niveau de la broche ; l’intérieur du design
  reste à deux états. Restent ouverts : les bus trois états internes, et X pour montrer un registre non initialisé.
- L’`EMCU` de la Tang Nano 4K, quand une famille ARM existera.
