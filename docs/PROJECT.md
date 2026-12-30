# Projet : le manifeste `siliconforge.json`

Un projet est un dossier. Son **manifeste**, `siliconforge.json` à la racine, dit ce que le projet vise (un
microcontrôleur ou un FPGA, sur une puce ou sur une carte), où sont ses sources, comment il se construit et ce qui se
charge ([ADR 0014](adr/0014-cibles-programmables-et-fpga.md), décision 5). Le schéma
[`schemas/project.schema.json`](../schemas/project.schema.json) fait foi.

Un projet **sans manifeste** reste un projet de microcontrôleur, comme avant qu’il y ait des manifestes.

## Un design pour une Tang Nano 4K

```json
{
  "formatVersion": 1,
  "environment": "fpga",
  "board": "tang-nano-4k",
  "sources": ["rtl/top.v"],
  "top": "top",
  "build": [
    "yosys -q -p \"read_verilog rtl/top.v; hierarchy -check -top top; proc; opt; memory -nomap; opt; write_json build/top.json\""
  ],
  "design": "build/top.json",
  "constraints": "tang-nano-4k.cst"
}
```

## Un firmware pour un ATmega328P

```json
{
  "formatVersion": 1,
  "environment": "mcu",
  "chip": "atmega328p",
  "sources": ["src/blink.c"],
  "build": ["make"],
  "firmware": "build/blink.hex"
}
```

## Les champs

| Champ | Rôle |
| --- | --- |
| `formatVersion` | `1`. Une autre version est refusée |
| `environment` | `mcu` ou `fpga` |
| `chip` | La puce du catalogue (`atmega328p`, `gw1nsr-4c`). Facultatif quand `board` ne porte qu’une puce |
| `board` | La carte qui porte la puce (`tang-nano-4k`, `mega2560`) |
| `sources` | Les fichiers sources, depuis le dossier du projet |
| `top` | Le module sommet d’un design |
| `build` | Les commandes qui construisent le projet, dans l’ordre, lancées depuis son dossier |
| `program` | Les commandes qui mettent ce qui a été construit dans la vraie puce (voir « Programmer la carte ») |
| `firmware` | Ce qu’un projet de microcontrôleur charge : un fichier Intel HEX ou ELF |
| `design`, `constraints` | Ce qu’un projet FPGA charge : la netliste écrite par Yosys et les contraintes qui la placent. Les deux, ou aucun |
| `usage` | Ce que le design prend de la puce : le rapport que Yosys écrit avec `stat -json` après la synthèse pour la puce. Lu après une construction (voir « Ce que le design prend de la puce ») |
| `timing` | Ce que le placement-routage dit du design : le rapport que nextpnr écrit avec `--report`. Lu après une construction (voir « Jusqu’au bitstream ») |

Seuls `formatVersion` et `environment` sont requis.

## Ce qui est vérifié

`project::parse` et `project::read` (`include/siliconforge/scenario/Project.hpp`) refusent un manifeste avec l’endroit
de ce qui ne va pas, en pointeur JSON :

- ce qui n’est pas du JSON, une autre version, un champ inconnu ou mal formé (`/top`) ;
- une puce ou une carte absente du catalogue (`/chip`, `/board`), une carte qui ne porte pas la puce nommée ;
- un environnement qui n’est pas celui de la puce (`atmega328p is a microcontroller…`) ;
- un firmware pour un FPGA, un design pour un microcontrôleur, une netliste sans ses contraintes ;
- un fichier hors du dossier : un chemin est relatif, avec des barres obliques, sans `..` (`/sources/1`) ;
- un manifeste de plus de 256 Kio, qui n’est pas lu ;
- un manifeste qui est un lien : il n’est pas suivi, car il mènerait hors du dossier du projet.

## Dans la fenêtre

`sf.project()` rend `{"file", "manifest", "problem"}` pour le dossier de travail (et, sur le poste de travail, `root` : le chemin de ce dossier) :

- `manifest` est ce que le projet dit de lui-même, avec la puce que sa carte porte ; `declared` vaut `false` pour un
  projet sans fichier ;
- quand le fichier ne va pas, `manifest` est `null` et `problem` dit où et pourquoi (`{"path", "message"}`).

Le fichier est relu à chaque appel : l’éditeur, l’agent ou le terminal peuvent l’avoir changé.

Le dossier de travail d’une session du service (voir [SAAS](SAAS.md)) est garni avec un manifeste : un projet de
microcontrôleur sur un ATmega328P, avec les sources des exemples et le firmware de son scénario.

## Démarrer un design depuis la fenêtre

Dans un dossier de projet **sans manifeste**, quand la puce de la fenêtre est un FPGA, la section Build de l’onglet
Bench propose de démarrer un design pour une carte (#384). **Start a design…** montre les fichiers qui seront créés,
puis les crée :

| Fichier | Contenu |
| --- | --- |
| `rtl/blink.v` | Le clignotant de `designs/blink` : l’horloge de 27 MHz divisée par un compteur de 24 bits |
| `tang-nano-4k.cst` ou `tang-nano-9k.cst` | Les contraintes de la carte : horloge, LED, touche |
| `.gitignore` | `build/`, où la construction écrit |
| `siliconforge.json` | Le manifeste, avec les quatre commandes de la chaîne ouverte jusqu’au bitstream (voir « Jusqu’au bitstream »), la commande qui programme la carte, la netliste à charger et les deux rapports |

- **En Verilog ou en VHDL.** Le langage se choisit à côté de la carte. En VHDL le source est `rtl/blink.vhd`, et les
  deux premières commandes passent par GHDL (`yosys -m ghdl -p "ghdl --std=08 rtl/blink.vhd -e blink; …"`). Elles ont
  été lancées jusqu’au bitstream, pour les deux cartes, avec l’OSS CAD Suite pour Linux du 2026-12-28. Le dialogue
  prévient quand GHDL n’est pas sur le poste : la distribution Windows ne l’a pas, et la construction y échoue à la
  première commande tant qu’il n’est pas installé à part.
- **Aucun fichier existant n’est remplacé** : un fichier déjà là est gardé tel quel, et la section dit lesquels ont
  été créés et lesquels ont été gardés (le design n’est alors pas tout à fait celui qui était montré). Un projet
  qui a déjà un manifeste ne se démarre pas.
- Le projet créé se construit tel quel avec l’OSS CAD Suite ; sans elle, Build échoue à la première commande et la
  section dit que Yosys manque.
- Cartes proposées : Tang Nano 4K et Tang Nano 9K. Celle qui porte la puce de la fenêtre est proposée d’abord et
  suit cette puce, jusqu’à ce que la personne en choisisse une. Ce que la chaîne
  ouverte appelle leur puce est dans `apps/siliconforge/Starter.hpp`.
- Le service ne le propose pas : il ne construit pas.

![Le dialogue qui montre les fichiers d’un design démarré pour une Tang Nano 4K](images/start-design.png)

![Le même dialogue pour un design en VHDL, sur un poste où GHDL n’est pas installé](images/start-design-vhdl.png)

Côté pont : `sf.project.templates()` rend `[{board, name, chip, files, languages: {verilog, vhdl}}]`, et
`sf.project.start(board)`, ou `sf.project.start({"board", "language"})` pour le VHDL, rend `{board, language, created,
kept}` ou refuse avec `siliconforge.projectExists`.

## Construire le projet

`sf.build({"approve": [commandes]})` lance les commandes de `build` dans le dossier du projet, puis charge ce que le
manifeste nomme (#346). Seul le poste de travail a cette fonction : le service ne lance aucune commande.

**Les commandes sont approuvées avant d’être lancées.** Un manifeste arrive avec le projet : celui d’un projet cloné
nomme des commandes que son auteur a choisies. L’appelant rend donc, en guise d’accord, les commandes mêmes qu’on lui
a montrées :

1. `sf.build({})` ne lance rien et rend `{"status": "approval", "commands": [...]}` ;
2. la page montre ces commandes ; avec l’accord de la personne, elle rappelle `sf.build({"approve": [...]})` ;
3. si le manifeste a changé entre-temps, ce qui est approuvé n’est plus ce qu’il nomme : la réponse est de nouveau
   `approval`, avec les commandes d’à présent.

Une fois les commandes lancées, la réponse est :

```json
{"status": "built", "manifest": {"…": "le manifeste lu pour lancer ces commandes, comme sf.project le rend"}, "steps": [{"command": "…", "exitCode": 0, "timedOut": false, "stopped": false, "seconds": 1.2, "output": "…", "truncated": false}],
 "diagnostics": [{"file": "rtl/top.v", "path": "rtl/top.v", "line": 12, "column": 0, "severity": "error", "message": "syntax error, unexpected ';'"}],
 "toolchain": {"ready": true, "suite": null}, "usage": null, "timing": null, "loaded": {"design": "build/top.json", "constraints": "tang-nano-4k.cst"}, "problem": null}
```

| `status` | Sens |
| --- | --- |
| `built` | Toutes les commandes ont réussi ; `loaded` dit ce qui a été chargé, `null` si le manifeste ne nomme rien à charger |
| `failed` | Une commande a échoué ou dépassé son temps : les suivantes n’ont pas été lancées, rien n’est chargé |
| `stopped` | La construction a été arrêtée (`sf.build.stop`) : la commande en cours a été terminée, avec ce qu’elle avait lancé ; les suivantes n’ont pas été lancées, rien n’est chargé |
| `notLoaded` | Les commandes ont réussi mais le chargement non : `problem` dit pourquoi (une autre puce dans la fenêtre, un fichier absent, un design qui ne convient pas) |

- Les commandes sont lues par l’interpréteur du système (`cmd` sous Windows, `sh` ailleurs), l’une après l’autre,
  avec l’environnement de la chaîne trouvée (voir « Outils » dans [FPGA](FPGA.md)) : une suite non activée, désignée
  par `SILICONFORGE_OSS_CAD_SUITE`, y est trouvée par le nom de ses programmes.
- Les dossiers de ce que le manifeste dit écrit (`design`, `firmware`, `usage`, `timing`) sont créés avant les commandes : un
  outil ne crée pas le dossier de sa sortie, et aucune commande qui le ferait n’est lue de la même façon par `cmd` et
  par `sh`. Une commande qui crée elle-même ce dossier doit tenir quand il existe (`mkdir -p`, `if not exist`) : un
  `mkdir build` nu échoue, comme il échouerait de toute façon à la deuxième construction.
- Chaque commande a dix minutes et un mébioctet de sortie gardée ; au-delà elle est arrêtée, ou sa sortie coupée
  (`truncated`).
- **Arrêter.** `sf.build.stop()` demande à la construction de la fenêtre de s’arrêter et rend aussitôt
  `{"stopping": true}`, ou `false` quand la fenêtre n’a pas de construction en attente ou en cours. La commande en
  cours est terminée avec tout ce qu’elle a lancé, son étape dit `"stopped": true`, et `sf.build` répond
  `stopped` ; une construction qui attendait son tour derrière une autre ne lance rien. Dans la fenêtre, le bouton
  **Build** devient **Stop** tant que la construction est demandée. Une construction lancée par l’agent n’est pas
  arrêtée par ce bouton : elle s’arrête quand son client abandonne l’appel ou que la fenêtre se ferme.
- **Diagnostics.** Les messages qui nomment un endroit d’un source sont relevés : `fichier:ligne: ERROR: …` et
  `Warning: …` de Yosys, `fichier:ligne: error: …` et `syntax error` d’Icarus Verilog, `fichier:ligne:colonne:` de
  GHDL. Un message sans endroit (`ERROR: Module … is not part of the design`) a un fichier vide et la ligne 0.
  `file` est ce que l’outil a écrit ; `path` est le même fichier nommé depuis le dossier du projet, comme l’éditeur
  le nomme, ou `null` quand il est hors du projet (une bibliothèque de l’outil).
- Le chargement se fait dans la puce de la fenêtre si c’est celle du projet ; sinon rien n’est chargé, et la réponse
  le dit.
- Refusé d’emblée : un manifeste faux (`siliconforge.invalidProject`), un projet sans manifeste ou sans commande
  (`siliconforge.nothingToBuild`).

### Dans la fenêtre

Pour un design (un projet FPGA, ou un projet auquel la section propose d’en démarrer un), la section dit d’abord
**quels outils de la chaîne sont sur le poste** (#391) : ceux qui sont trouvés, avec la version de Yosys, et ceux qui
manquent. Sans Yosys, elle dit que les commandes qui s’en servent échoueront et comment y remédier (installer l’OSS
CAD Suite, ou la désigner par `SILICONFORGE_OSS_CAD_SUITE`) ; un manifeste dont les commandes n’utilisent pas la
chaîne ouverte n’est pas concerné. C’est relu à **Refresh** et après chaque construction.

L’onglet Bench a une section **Build** quand le manifeste du projet nomme des commandes (ou quand il est faux : la
section dit alors où et pourquoi, et n’offre rien à lancer). Le service ne l’a pas.

- **Build** lance la construction. La première fois, et chaque fois que les commandes ont changé, un dialogue les
  montre telles qu’elles seront lancées ; rien ne tourne sans « Run ». L’accord est gardé par projet (par le chemin de
  son dossier), avec les préférences de la fenêtre : un autre projet redemande, même avec les mêmes commandes.
- Le résultat dit si le projet est construit, et ce qui a été chargé ou pourquoi rien ne l’a été. Si le manifeste
  change ensuite, le résultat reste affiché et dit qu’il est celui du manifeste d’avant, même si le manifeste ne nomme
  plus de commande.
- **Messages** : les erreurs et avertissements relevés. Celui qui nomme un fichier l’ouvre dans l’onglet Sources, à
  sa ligne.
- **Commands** : la sortie de chaque commande, repliée quand elle a réussi, ouverte quand elle a échoué.
- Le manifeste est relu quand il est enregistré dans l’onglet Sources, quand l’onglet Bench est montré et quand on
  revient à la fenêtre : un projet qui gagne des commandes gagne sa section sans être rouvert. **Refresh** le relit à
  la demande, et Build avant de lancer.

![Le dialogue qui montre les commandes d’un projet avant de les lancer](images/build-approval.png)

![La section Build après une construction qui échoue : l’erreur relevée, et la sortie de la commande en échec](images/build.png)

`siliconForge.build` donne ces gestes à une spec : `refresh()`, `build()`, `project`, `result`, `approval` (le
dialogue), `forget()` (oublie l’accord du projet).

## Ce que le design prend de la puce

La netliste que SiliconForge exécute est celle de la synthèse générique : elle ne dit pas ce que le design prendra de
la puce. Une seconde commande le dit, en synthétisant pour la puce et en écrivant le rapport de Yosys :

```json
{
  "build": [
    "yosys -q -p \"read_verilog rtl/top.v; hierarchy -check -top top; proc; opt; memory -nomap; opt; write_json build/top.json\"",
    "yosys -q -p \"read_verilog rtl/top.v; synth_gowin -top top; tee -q -o build/usage.json stat -json\""
  ],
  "design": "build/top.json",
  "constraints": "tang-nano-4k.cst",
  "usage": "build/usage.json"
}
```

Après une construction réussie, `sf.build` lit ce rapport et rend `usage` :

```json
{"file": "build/usage.json", "written": true, "problem": null,
 "cells": {"ALU": 24, "DFFR": 24, "GND": 1, "IBUF": 2, "LUT1": 2, "OBUF": 1, "VCC": 1},
 "resources": [{"name": "luts", "used": 26, "available": 4608, "over": false},
               {"name": "registers", "used": 24, "available": 3456, "over": false},
               {"name": "blockRams", "used": 0, "available": 10, "over": false},
               {"name": "plls", "used": 0, "available": 2, "over": false}]}
```

- `cells` : les cellules du design entier, par type, telles que Yosys les compte.
- `resources` : pour une puce Gowin, ce que ces cellules prennent de chaque ressource que la description de la puce
  compte (`resources` dans `fpgas/*.json`). Une table (`LUT1` à `LUT4`) et un additionneur (`ALU`) comptent pour un
  LUT ; une bascule ou un verrou (`DFF…`, `DL…`) pour un registre ; une mémoire en bloc (`SP`, `SDPB`, `DPB`, `pROM`
  et leurs variantes) pour un bloc ; `rPLL` et `PLLVR` pour une PLL. `over` dit qu’il en faut plus que la puce n’en a.
- **C’est une estimation d’avant placement.** Les multiplexeurs de tranche (`MUX2_LUT5`…) et la mémoire distribuée
  (`RAM16S…`) sont listés dans `cells` et ne sont pas comptés comme LUT ; le placement-routage dit ce qu’un
  bitstream prend vraiment (voir « Jusqu’au bitstream »).
- Un rapport absent, illisible ou qui n’en est pas un ne défait pas la construction : `problem` dit pourquoi, et
  `cells` vaut `null`. Après une construction en échec, il n’est lu que si cette construction l’a écrit.
- Sans puce dans le manifeste, ou pour une famille dont les cellules ne sont pas connues, `resources` est vide.

La section Build de la fenêtre montre ces ressources avec ce que la puce en a, signale celle qui ne tient pas, et
donne les cellules par type sur demande.

![La section Build après une construction : ce que le clignotant prend d’un GW1NSR-4C](images/build-usage.png)

(La commande de ce projet de test n’écrit pas ses rapports : la section dit qu’ils viennent d’une construction
précédente.)

## Jusqu’au bitstream : placement-routage

La chaîne ouverte va jusqu’au fichier qu’on programme dans la puce : après la synthèse pour la puce, nextpnr place et
route le design, et `gowin_pack` écrit le bitstream. nextpnr écrit aussi un rapport (`--report`) : la fréquence que
chaque horloge atteint, et ce que le design placé prend de la puce. Le manifeste le nomme (`timing`).

Pour une Tang Nano 4K :

```json
{
  "formatVersion": 1,
  "environment": "fpga",
  "board": "tang-nano-4k",
  "sources": ["rtl/top.v"],
  "top": "top",
  "build": [
    "yosys -q -p \"read_verilog rtl/top.v; hierarchy -check -top top; proc; opt; memory -nomap; opt; write_json build/top.json\"",
    "yosys -q -p \"read_verilog rtl/top.v; synth_gowin -top top -json build/synth.json; tee -q -o build/usage.json stat -json\"",
    "nextpnr-himbaechel -q --json build/synth.json --write build/pnr.json --device GW1NSR-LV4CQN48PC6/I5 --vopt family=GW1NS-4 --vopt cst=tang-nano-4k.cst --freq 27 --report build/timing.json",
    "gowin_pack -d GW1NS-4 -o build/top.fs build/pnr.json"
  ],
  "design": "build/top.json",
  "constraints": "tang-nano-4k.cst",
  "usage": "build/usage.json",
  "timing": "build/timing.json"
}
```

Pour une Tang Nano 9K, les deux dernières commandes nomment sa puce :

```text
nextpnr-himbaechel -q --json build/synth.json --write build/pnr.json --device GW1NR-LV9QN88PC6/I5 --vopt family=GW1N-9C --vopt cst=tang-nano-9k.cst --freq 27 --report build/timing.json
gowin_pack -d GW1N-9C -o build/top.fs build/pnr.json
```

- La première commande écrit ce que SiliconForge exécute ; les trois autres vont au bitstream `build/top.fs`.
  `--freq` est la fréquence demandée, en MHz : les 27 MHz du quartz de la carte.
- Après une construction réussie, `sf.build` rend `timing` :

  ```json
  {"file": "build/timing.json", "written": true, "problem": null,
   "clocks": [{"name": "clk_IBUF_I_O", "achieved": 198.57, "constraint": 27.0, "met": true}],
   "placed": [{"name": "ALU", "used": 26, "available": 3456, "over": false},
              {"name": "DFF", "used": 24, "available": 3456, "over": false},
              {"name": "IOB", "used": 3, "available": 39, "over": false}]}
  ```

  `clocks` : chaque horloge par le nom de son fil après placement, la fréquence qu’elle atteint et celle demandée,
  en MHz ; `met` est faux quand elle ne l’atteint pas, et `constraint` vaut `null` quand rien n’a été demandé.
  `placed` : les sortes de cellules dont le design placé prend au moins une, avec ce que la puce en a.
- La section Build montre ces fréquences, signale une horloge qui ne tient pas la sienne, et donne l’occupation sur
  demande ; son en-tête replié dit l’horloge la plus proche de sa limite.
- Un rapport absent ou qui n’en est pas un ne défait pas la construction : `problem` dit pourquoi.
- **`written`** dit si cette construction a écrit le rapport (`usage` comme `timing`). Après une construction réussie,
  un rapport que les commandes ont laissé tel qu’il était est lu quand même (une construction qui ne refait que ce qui
  a changé le laisse valable) avec `written` à `false` : la section dit alors qu’il vient d’une construction
  précédente, et l’en-tête replié ne le reprend pas.
- **Une horloge qui ne tient pas sa fréquence fait échouer la construction** : nextpnr sort en erreur (son message,
  `ERROR: Max frequency for clock … (FAIL at …)`, est relevé), après avoir écrit son rapport. Ce rapport est lu quand
  même, parce que cette construction l’a écrit : la section dit quelle horloge ne tient pas, et de combien. Un rapport
  laissé par une construction précédente, resté tel qu’il était, n’est pas lu après un échec. « Tel qu’il était » se
  juge à sa date et à sa taille : un rapport réécrit avec exactement les mêmes (une copie qui garde la date de sa
  source) n’est pas lu non plus ; le message de l’outil, lui, est toujours relevé. Pour obtenir le bitstream malgré tout,
  `--timing-allow-fail` fait de l’erreur un avertissement.
- **Le rapport de nextpnr nomme les sources par leur chemin sur la machine** (dans ses chemins critiques, que
  SiliconForge ne lit pas) : comme le reste de `build/`, il ne se commite pas.
- Programmer la carte (`openFPGALoader -b tangnano4k build/top.fs`) n’est pas lancé par SiliconForge ni vérifié ici :
  il faut une carte branchée.

Ces commandes ont été lancées avec l’OSS CAD Suite du 2026-12-28 (Yosys 0.72, nextpnr-himbaechel, Apicula) sur le
clignotant de `designs/blink`, pour les deux cartes.

Un test le refait sur un poste qui a la chaîne : il démarre un design pour chaque carte, le construit comme le fait
le bouton Build, et vérifie la netliste chargée, les deux rapports et le bitstream. Il est sauté là où la chaîne
manque (aucune machine de la CI ne l’a) :

```sh
SILICONFORGE_OSS_CAD_SUITE=/chemin/vers/oss-cad-suite build/tests/siliconforge_bridge_tests "[toolchain]"
```

## Programmer la carte

Le manifeste dit aussi comment ce qui a été construit va dans la vraie puce (#301) : `program`, une liste de
commandes comme `build`. Un design démarré depuis la fenêtre a la sienne :

```json
"program": ["openFPGALoader -b tangnano4k build/blink.fs"]
```

- Quand le manifeste en nomme, la section Build a un bouton **Program**. Les commandes sont montrées d’abord et ne sont
  lancées qu’avec votre accord, demandé à part de celui de la construction : accepter de construire n’est pas accepter
  d’écrire dans une puce. L’accord est gardé par projet, et redemandé quand les commandes changent.
- Elles tournent dans le dossier du projet, avec l’environnement de la chaîne trouvée (`openFPGALoader` est un
  programme de l’OSS CAD Suite), une par une ; la première qui échoue arrête les suivantes. Ce que chacune a écrit
  est montré sous « Board », avec le verdict : `programmed`, `failed` ou `stopped`.
- **Stop** arrête la commande en cours, comme pour une construction. Une construction et une programmation ne
  tournent jamais ensemble.
- Rien ne change dans l’émulation : la puce de la fenêtre n’est pas celle de la carte.
- `openFPGALoader -b tangnano4k` écrit dans la mémoire vive de la puce : le design tient jusqu’à la coupure de
  l’alimentation. `-f` l’écrit dans sa mémoire flash, d’où elle démarre.

![La section Build après la programmation : le verdict et ce que la commande a écrit](images/build-program.png)

**Ce qui n’a pas été vérifié** : la programmation d’une vraie carte. Aucune n’était branchée sur le poste où cela a
été écrit. Ce qui l’a été : le nom des cartes pour openFPGALoader 1.2.0 (`tangnano4k`, `tangnano9k`, par son
`--list-boards`), et ce qu’il répond sans carte (« unable to open ftdi device »), que la section montre tel quel.

Côté pont : `sf.program({"approve": [commandes]})` rend `{"status": "approval", "commands"}` tant que les commandes
approuvées ne sont pas celles du manifeste, puis `{status, manifest, steps, toolchain}`. `sf.build.stop()` l’arrête.
Refus : `siliconforge.nothingToBuild` quand le manifeste n’en nomme aucune. Le service ne le propose pas, et l’agent
n’a pas d’outil pour programmer la carte.

## Vers Gowin EDA, les outils du fabricant

Un projet FPGA pour une Tang Nano 4K ou 9K s’écrit aussi comme un projet pour Gowin EDA (#301) : dans la section Build,
**Export for Gowin EDA…** montre ce qui sera écrit, puis l’écrit à la racine du projet. La section est là pour cela
même quand le manifeste ne nomme aucune commande : un projet qu’on ne construit qu’avec les outils du fabricant.

![Le dialogue qui montre le projet écrit pour Gowin EDA : le fichier de projet, les contraintes de temps, la puce et l’horloge](images/build-gowin.png)

| Fichier | Contenu |
| --- | --- |
| `<nom>.gprj` | Le fichier de projet : la puce de la carte et la liste des fichiers, là où ils sont. `<nom>` est le `top` du manifeste, à défaut le nom du dossier |
| `<nom>.sdc` | Les contraintes de temps : un `create_clock` par horloge de la carte de référence de la puce, pour le port que les contraintes de broches (`constraints`, ou un `.cst` des `sources`) placent sur sa broche. Pas écrit quand les `sources` nomment déjà un `.sdc` |

- Le fichier de projet nomme les `sources` et les `constraints` du manifeste sans les copier : la chaîne ouverte et
  Gowin EDA construisent depuis les mêmes fichiers. Les contraintes de broches (`.cst`) sont déjà au format de Gowin.
- Une source dont Gowin EDA ne connaît pas le genre (un générateur, une note) est laissée de côté, et le dialogue le dit.
  Les genres : `.v`, `.sv`, `.vh`, `.svh` (Verilog ; un `.sv` est listé `file.verilog`, comme dans les projets publics
  construits avec Gowin EDA), `.vhd`, `.vhdl` (VHDL), `.cst`, `.sdc`.
- **Le brochage est vérifié contre la puce** : une contrainte qui place un port sur une broche que la puce n’a pas est
  dite dans le dialogue, avec sa ligne.
- Réécrit, un fichier qui dit déjà la même chose n’est pas touché. Un fichier qui est là avec un autre texte, que vous
  avez peut-être écrit, est remplacé : le dialogue le dit avant (« replaces the file that is there »), et son bouton
  devient **Replace**.
- Le module sommet (`top`) n’est pas écrit dans le projet : Gowin EDA le garde avec quatre-vingts autres réglages
  (`impl/project_process_config.json`, `"TopModule"`), un fichier qui n’a pas pu être essayé dans l’outil. Le dialogue
  dit lequel choisir ; Gowin EDA le trouve seul quand les sources n’en tiennent qu’un.

Le format est celui des projets que Sipeed publie pour ces cartes
([TangNano-4K-example](https://github.com/sipeed/TangNano-4K-example),
[TangNano-9K-example](https://github.com/sipeed/TangNano-9K-example)), lus le 2026-12-30 : un test compare ce qui est
écrit, caractère pour caractère, au projet `led` de la Tang Nano 9K. **Ce qui n’a pas été vérifié** : l’ouverture
dans Gowin EDA, qui n’est pas installé sur le poste où cela a été écrit.

Côté pont : `sf.project.gowin()` rend `{project: {path, text, state, version}, timing: {…} | null, device: {series,
partNumber, device}, files, top, left, clocks: [{port, hz, pin}], problems: [{file, line, message}]}` sans rien écrire (`state` :
`new`, `same` ou `replaces` ; `version` : celle du fichier qui est là, `null` sinon).
`sf.project.gowin.write({project, timing, left, problems})` reçoit ce qui a été montré et l’écrit, puis rend
`{written, unchanged, project, left, problems}` ; si le manifeste, un de ces fichiers ou ce qui en était dit a changé
depuis, il refuse avec
`siliconforge.fileChanged` et n’écrit rien. Autres refus : `siliconforge.notExportable` (pas un projet FPGA, ou une
carte sans puce connue de Gowin EDA ici), `siliconforge.invalidProject`. Le service ne le propose pas.

## Ce que le manifeste ne fait pas encore

- L’existence des fichiers nommés n’est vérifiée qu’au chargement : un projet se décrit avant d’être construit.
- Un design ne se démarre que pour une carte, avec un seul modèle (le clignotant, en Verilog ou en VHDL).
