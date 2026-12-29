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
| `firmware` | Ce qu’un projet de microcontrôleur charge : un fichier Intel HEX ou ELF |
| `design`, `constraints` | Ce qu’un projet FPGA charge : la netliste écrite par Yosys et les contraintes qui la placent. Les deux, ou aucun |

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

`sf.project()` rend `{"file", "manifest", "problem"}` pour le dossier de travail :

- `manifest` est ce que le projet dit de lui-même, avec la puce que sa carte porte ; `declared` vaut `false` pour un
  projet sans fichier ;
- quand le fichier ne va pas, `manifest` est `null` et `problem` dit où et pourquoi (`{"path", "message"}`).

Le fichier est relu à chaque appel : l’éditeur, l’agent ou le terminal peuvent l’avoir changé.

Le dossier de travail d’une session du service (voir [SAAS](SAAS.md)) est garni avec un manifeste : un projet de
microcontrôleur sur un ATmega328P, avec les sources des exemples et le firmware de son scénario.

## Ce que le manifeste ne fait pas encore

- **Rien n’est lancé.** Les commandes de `build` sont ce que le projet dit de lui-même ; les lancer depuis la fenêtre
  est la story #346 (`sf.build`).
- **Rien n’est chargé.** La fenêtre ne charge pas encore `firmware` ou `design` d’après le manifeste, et n’affiche
  pas le manifeste ; `sf.project` le donne à la page pour cela.
- L’existence des fichiers nommés n’est pas vérifiée : un projet se décrit avant d’être construit.
