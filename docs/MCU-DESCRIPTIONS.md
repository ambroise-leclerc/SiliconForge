# Descriptions de MCU — format 1

Les profils `mcus/atmega328p.json`, `mcus/attiny424.json` et
`mcus/atmega2560.json` sont embarqués par CMake avec `schemas/mcu.schema.json`.
Le chargeur utilise nlohmann/json et le validateur JSON Schema Draft 7 (pboettch).
Le schéma et la validation C++ vérifient les références entre registres,
vecteurs, GPIO et périphériques.

| Cible | Flash | SRAM | EEPROM | Brochage |
|---|---:|---:|---:|---|
| ATmega328P | 32 Kio | 2 Kio | 1 Kio | PDIP28 |
| ATtiny424 | 4 Kio | 512 octets | 128 octets | SOIC14 |
| ATmega2560 | 256 Kio | 8 Kio | 4 Kio | TQFP100 |

Le banc choisit la cible avec `chip.mcu` dans le circuit. Si ce champ est absent,
il utilise l’ATmega328P. Le chargement valide tous les segments du firmware avant
l’installation et signale le premier octet hors de la plage du segment concerné.
Deux images de `tests/data` vérifient cette frontière sur l’ATtiny424 : `attiny424-flash-last-byte.hex` saute du
vecteur de reset à sa dernière instruction, un `BREAK` qui occupe les octets 0x0FFE et 0x0FFF, et s’y arrête ;
`attiny424-flash-overflow.hex` ajoute un octet à 0x1000 et elle est refusée au lancement comme par le banc
(`Flash address 0x1000 is outside ATtiny424 memory`).

Les cartes des deux nouveaux profils proviennent des fichiers ATDF des packs
Microchip ATtiny_DFP 3.4.278 et ATmega_DFP 3.6.299. Le champ facultatif `cpu.absoluteJump` désactive les opcodes `JMP` et `CALL`
quand il vaut `false`. Le cœur rend `SPM` disponible lorsque `cpu.spmcsr`
référence un registre de contrôle. L’ATtiny424 exclut ces trois instructions.
Le profil ATmega2560 déclare `cpu.rampz` et le timing `elpm`, utilisés au démarrage
par la copie des données initialisées de la Flash vers la SRAM. Le profil ATtiny424 retient
les noms des vecteurs et registres TCA0 du mode normal aux adresses partagées.
Sur l’ATtiny424, PORTA et PORTB (`avr.port`), TCA0 (`avr.tca`), USART0 et USART1
(`avr.usartxt`) sont émulés. L’horloge reste celle du reset, 20 MHz / 6 = 3,33 MHz (`clockHz`). CLKCTRL n’est pas
émulé : un firmware qui change le prescaler doit modifier `clockHz` en conséquence.
Les flags d’interruption de ces périphériques ne s’effacent pas à l’entrée du vecteur : le firmware écrit un 1 dans
INTFLAGS ou STATUS, comme sur la puce. CPUINT n’est pas émulé : il n’y a pas de niveau 1 ni de priorité tournante.
Sa règle de niveau 0 s’applique : I n’est pas effacé à l’entrée et une seule interruption est servie jusqu’au RETI.
`avr.unmodeled` répertorie les périphériques dont les registres sont disponibles
en stockage simple. La [matrice de chaque cible](qualification/README.md) publie l’état de chaque périphérique et
les limites de son émulation. L’alias Flash de l’ATtiny424 à `mappedStart` est accessible en lecture dans
l’espace de données. Le profil documente aussi l’adresse de l’alias EEPROM. Le profil utilise des timings provisoires
issus du modèle AVR existant. [Packs Microchip](https://packs.download.microchip.com/)

## Charger une puce

```sh
siliconforge --mcu-file ma-puce.json firmware.hex
siliconforge --mcu-path ./mes-puces --help
siliconforge --mcu-path ./mes-puces --mcu atmega168 firmware.hex
```

`--mcu-path` peut être répété. Les fichiers `.json` sont lus dans l'ordre alphabétique.
Les descriptions invalides et les noms en double sont signalés ; le catalogue conserve
le contenu validé au démarrage. `--help` découvre les puces quel que soit l'ordre des
options. Les noms du catalogue sont insensibles à la casse. Si `--mcu-file` et
`--mcu` sont fournis ensemble, le fichier est prioritaire et un avertissement le
signale. Les erreurs de chargement du firmware sont affichées sans terminer
brutalement le processus (diagnostic CLI ou erreur retournée au navigateur).

Dans l'interface, choisir une puce dans la liste, utiliser **Load MCU…**, ou déposer un
fichier JSON. Le remplacement met la simulation en pause et efface le firmware ainsi que les points
d'arrêt du débogueur ; charger
ensuite le firmware de la nouvelle puce. Une erreur laisse la puce courante intacte et
s'affiche avec son JSON Pointer, par exemple `/peripherals/6/vector`. La liste suit
l'identifiant de catalogue `state.mcuId`, indépendamment du nom affiché. Un fichier
chargé directement a un identifiant nul et apparaît comme entrée temporaire « (loaded) »,
même s'il reprend le nom d'une puce intégrée ; il n'est pas ajouté au catalogue de démarrage.
Le sélecteur n'est modifié que si sa valeur ou son étiquette change.

Le serveur n'authentifie pas les commandes de simulation, dont `sf.loadMcu`.
Avec `--address` sur une adresse accessible au réseau, les clients pouvant joindre
le serveur peuvent remplacer la puce et charger du firmware. L'adresse par défaut
`127.0.0.1` réserve l'accès à la machine locale.

Le flux série conserve le contrat historique octet par octet : chaque octet devient
un caractère U+00XX (Latin-1), échappé en ASCII dans les trames JSON. Le navigateur
peut retrouver les octets avec `charCodeAt` ; il ne décode pas automatiquement l'UTF-8.
Ce contrat conserve tous les octets, y compris aux frontières des trames de 16 Kio.
Le remplacement des séquences UTF-8 invalides concerne les noms, symboles et chemins.
La raison d'arrêt est capturée sous le même verrou que la puce.

En C++ :

```cpp
#include <siliconforge/mcu/Registry.hpp>
auto result = siliconforge::mcu::load("ma-puce.json");
if (!result) {
    // result.error().path : JSON Pointer ; result.error().message : diagnostic
} else {
    auto mcu = std::move(*result);
}
```

`mcu::loadJson(text)` accepte le contenu d'un fichier ; `mcu::validate(json)` valide
sans construire de puce. `mcu::create("atmega328p")` et la façade C++ `Atmega328p`
utilisent la description intégrée, sans dupliquer ses paramètres dans du code C++.

## Champs et unités

Toutes les adresses sont des **adresses d'octets**, dans l'espace indiqué. Les valeurs
numériques sont décimales (JSON ne permet pas `0x…`). Les cycles sont des cycles du CPU,
sauf `conversionCycles` et `firstConversionCycles`, exprimés en cycles d'horloge ADC.
Les champs se lisent ainsi (extraits annotés en JavaScript, retirer les commentaires
pour obtenir du JSON) :

```js
{
  "formatVersion": 1,              // version de l'interface de données
  "name": "ATmega328P",
  "architecture": "avr",
  "core": "avr:AVRe+",             // variante ; les timings sont explicites
  "clockHz": 16000000,
  "supplyVoltage": 5.0,
  "inputThresholds": {"low": 0.3, "high": 0.6}, // facultatif : VIL et VIH en fraction de Vcc
  "memories": {
    "flash": {"start": 0, "size": 32768, "pageSize": 128},
    "sram": {"start": 256, "size": 2048},
    "eeprom": {"start": 0, "size": 1024, "pageSize": 4},
    "registers": {"start": 0, "size": 32},
    "io": {"start": 32, "size": 224}
  },
  "timing": {
    "nop": {"cycles": 1},
    "brbc": {"cycles": 1, "taken": 2},
    "cpse": {"cycles": 1, "skipOneWord": 2, "skipTwoWords": 3},
    "lds": {"cycles": 2, "sram": 2}, // SRAM : adresse au-delà de la zone I/O
    "call": {"cycles": 4, "pc3Bytes": 5}
    // Toutes les instructions décodées doivent être présentes, formes LD/ST comprises.
  },
  "registers": {
    "ADCSRA": {"address": 122, "reset": 0, "bits": {"ADEN": 128, "ADSC": 64}}
    // bits = masques, y compris champs multibits ; registres de 16 bits divisés en L/H.
  },
  "vectors": {"RESET": 0, "ADC": 21}, // numéros de slots, non adresses d'octets
  "peripherals": [
    {
      "type": "avr.adc", "name": "ADC",
      "registers": {"control": "ADCSRA", "mux": "ADMUX", "low": "ADCL", "high": "ADCH"},
      "vector": "ADC",
      "prescalers": [2, 2, 4, 8, 16, 32, 64, 128],
      "conversionCycles": 13,
      "firstConversionCycles": 25,
      "modelFirstConversion": false, // compatibilité historique ; true active les 25 cycles
      "channels": ["PC0", "PC1", "PC2", "PC3", "PC4", "PC5"],
      "bandgapChannel": 14, "bandgapVoltage": 1.1
    }
  ]
}
```

Le fichier complet valide est `mcus/atmega328p.json`, à utiliser comme point de départ.
`cpu` contient les registres du cœur, `pcBytes` (2 ou 3), `vectorWords`, les cycles d'entrée
en interruption et de réveil. Les 65 536 opcodes sont décodés une fois par processus en indices `u16` ;
chaque puce configure ensuite son petit tableau de handlers et de timings. Aucune recherche
de mnémonique ou de JSON n'a lieu dans la boucle d'exécution.

Les fabriques AVR enregistrées sont :

| Type | Paramètres principaux |
| --- | --- |
| `avr.gpio` | PIN/DDR/PORT, MCUCR, broches dans l'ordre des bits et masque facultatif `implementedMask` |
| `avr.timer8` | registres, trois vecteurs, huit prescalers, deux sorties GPIO |
| `avr.usart` | registres, trois vecteurs, GPIO RX/TX, diviseurs normal/U2X, profondeur FIFO |
| `avr.adc` | registres, vecteur, canaux, prescalers, durées de conversion |
| `avr.spi` | registres SPCR/SPSR/SPDR, vecteur de fin de transfert, GPIO MOSI/MISO/SCK et SS (facultatif : une broche SS en entrée à l’état bas fait perdre le mode maître, MSTR s’efface et SPIF se lève) ; maître seulement (#64) |
| `avr.twi` | registres TWBR/TWSR/TWAR/TWDR/TWCR, vecteur TWI, GPIO SDA et SCL ; maître seulement : START, START répété, STOP, émission et réception avec les codes d’état de la fiche technique, lignes à drain ouvert, perte d’arbitrage, TWWC |
| `avr.eeprom` | registres, vecteur, `writeTimeNs`, `readCycles` |
| `avr.port` | AVRxt : VPORT (`dir`, `out`, `in`) et le bloc PORT qui le reflète (`portDir`, `portOut`, `portIn`, registres SET/CLR/TGL), `pinControls` (PINnCTRL, tirage par PULLUPEN), broches et `implementedMask` facultatif. Écrire un 1 dans IN bascule OUT. Les interruptions de broche et INVEN ne sont pas émulés |
| `avr.tca` | AVRxt : TCA en mode 16 bits, registres de contrôle, INTCTRL/INTFLAGS, TEMP, CNT, PER, CMPn et leurs tampons (octets `L` puis `H` consécutifs), quatre vecteurs, trois sorties WO0 à WO2. Modes NORMAL, FRQ, SINGLESLOPE et doubles pentes, sens DIR, commandes UPDATE, RESTART et RESET. Le mode partagé et les événements ne sont pas émulés |
| `avr.usartxt` | AVRxt : RXDATA, TXDATA, STATUS, CTRLA à C, BAUD (fractionnaire : un bit dure S × BAUD / 64 cycles), trois vecteurs, GPIO RX/TX, profondeur FIFO. Asynchrone seulement ; l’émetteur impose le niveau de TXD, pas sa direction |

Un type inconnu est refusé explicitement. Les registres des fonctions qui ne sont pas
encore émulées restent des registres de stockage et ne sont pas déclarés comme instances
de périphériques. La sémantique des bits AVR reste en C++ ; leurs noms/masques documentent
le registre. Les adresses et valeurs de reset viennent du JSON.

`package` décrit le boîtier (numérotation consécutive et paire), les broches physiques,
`port` (ou `null` pour l'alimentation), les `functions`, l'étiquette de carte `label` et
les `labels` de présentation avec leurs `slotKinds`. Une étiquette `TXD:serial` choisit
la couleur « serial ». `sf.chip()` sert ces données aux vues Pinout et Breadboard.
`led`, facultatif, nomme la LED que portent les cartes de la puce : `{"port": "PB5", "name": "L"}` pour
l'ATmega328P. La fenêtre en fait un témoin, qui porte ce nom et l'étiquette de carte de la broche ; une puce qui
n'en nomme pas n'a pas de témoin.
Le champ `breadboard` des premières descriptions est encore accepté par le schéma mais n'est plus lu : le
circuit autour de la puce a son propre format ([guide](CIRCUITS.md)). Une puce sans circuit affiche son
brochage et une plaque nue aux broches interactives.

## Ajouter une puce AVR depuis un ATDF

Le convertisseur `atdf2json` est compilé avec le projet dans `build/tools/` ; il ne demande ni Python ni autre
interpréteur ([bilan](PYTHON-STUDY.md)).

```sh
build/tools/atdf2json ATmega168.atdf --package PDIP28 -o squelette.json
# Compléter les champs manquants puis valider en chargeant la description.
```

Sans `--base`, les champs absents de l'ATDF sont laissés vides ou à `null` : le résultat
est un **squelette à compléter**, pas une puce supposée fonctionnelle. L'ATDF fournit
les mémoires, registres, masques de bits, vecteurs et fonctions/brochage ; il ne fournit
pas la table de cycles, les connexions aux fabriques d'émulation, l'horloge choisie,
les étiquettes Arduino, le circuit ni toujours les resets.

Pour conserver ces compléments manuels en réimportant les données du constructeur :

```sh
build/tools/atdf2json ATmega328P.atdf --package PDIP28 \
  --base mcus/atmega328p.json -o reimporte.json
```

La description livrée a été vérifiée avec `atdf/ATmega328P.atdf` du pack
`Microchip.ATmega_DFP.3.1.264.atpack`, disponible sur
[le dépôt officiel des packs Microchip](https://packs.download.microchip.com/).
Cette commande reproduit son contenu. Les références d'instances sont résolues vers
les groupes de registres du module, les offsets d'instance sont ajoutés, et les registres
multioctets sont divisés en octets (`UBRR0L/H`, `ADCL/H`, `SPL/H`). Les resets absents de
l'ATDF sont conservés depuis la base. Les numéros physiques et fonctions sont toujours
réimportés ; les couleurs et étiquettes de carte sont conservées pour la même broche.

Pour dériver un ATmega168 du modèle livré : changer `name`, réduire les tailles flash,
SRAM et EEPROM, et adapter `SPH.reset` au nouveau sommet de SRAM (4 pour 1 Kio).
Les tests exécutent `blink.hex` sur cette variante sans nouveau C++.

## Familles de puces

Le champ `architecture` d’une description choisit sa **famille** (ADR 0014, #303) : qui la valide, contre quel
schéma, et qui construit sa puce. Une table les tient (`mcu::Family`, `include/siliconforge/mcu/Description.hpp`) :

| `architecture` | Schéma | Descriptions embarquées | Ce que la famille construit |
|---|---|---|---|
| `avr` | `schemas/mcu.schema.json` | `mcus/*.json` | Un microcontrôleur (`Mcu` : une puce avec un processeur) |
| `fpga` | `schemas/fpga.schema.json` | `fpgas/*.json` | Une puce sans processeur, qu’un design configure ([FPGA](FPGA.md)) |

- `mcu::validate` et `mcu::loadDevice` passent par la famille que la description nomme ; une architecture qu’aucune
  famille ne porte est refusée à `/architecture`. Une description sans `architecture` est vérifiée comme une AVR, dont
  le schéma l’exige.
- `mcu::loadJson` rend un `Mcu` : il refuse, à `/architecture`, une description dont la famille construit une puce
  sans processeur. `mcu::loadDevice` rend un `core::Device` de n’importe quelle famille.
- `mcu::addFamily({architecture, validate, make})` en ajoute une ; `mcu::families()` les liste. Les tests s’en
  servent pour une famille factice (`tests/unit/DeviceTests.cpp`).
- Les descriptions embarquées sont découvertes à la configuration : un fichier ajouté dans `mcus/` ou `fpgas/` est
  une puce du catalogue, sans autre déclaration.

Ce qui n’est pas fait : une carte de `boards/` ne porte qu’une puce embarquée (#303).

## Limites du modèle

Le schéma décrit les paramètres des sémantiques actuellement implémentées : les noms
AVRe/AVRxm/AVRxt sélectionnent une table de timings, sans ajouter les instructions
spécifiques de ces variantes. Le cœur possède encore les pointeurs de données AVR
16 bits et une flash de 128 Kio maximum. Changer le JSON ne suffit pas à émuler un
nouveau type de périphérique ou une instruction absente du décodeur.

## Contrats et compatibilité

`cpu.spmcsr` et `cpu.smcr` sont facultatifs. Les omettre désactive respectivement
l'auto-programmation SPM et le contrôleur de sommeil (adresse sentinelle zéro du cœur).
Un champ présent doit toujours référencer un registre déclaré ; `null` et les références
inconnues ne sont pas acceptés.

Deux différences intentionnelles avec l'ancien modèle sont couvertes par des tests :
effacer ADEN annule une conversion ADC en cours, efface ADSC et rétablit le délai de
première conversion au prochain démarrage ; un segment de firmware dépassant la mémoire
de la puce provoque `std::out_of_range`, avant toute modification du firmware courant,
au lieu d'être tronqué ou replié par le masque de flash.

Les constantes publiques historiques de `Atmega328p` sont conservées pour compatibilité
avec les consommateurs C++ ; un test vérifie leur accord avec le JSON embarqué. Elles
ne paramètrent pas le modèle. `mcu::addPath` s'utilise uniquement à l'initialisation,
avant tout accès concurrent au catalogue.

Le chargeur AVR accepte uniquement les segments `Program` et `Eeprom`. Un segment
`Data`, même situé dans la SRAM valide, est rejeté par `std::invalid_argument` avant
modification du firmware courant : il ne sert pas à préinitialiser la SRAM. Les images
ELF doivent donc porter leurs données d'initialisation dans la flash (adresse physique),
comme les exécutables AVR usuels dont le code de démarrage initialise la SRAM.

Les registres du cœur déclarés dans `cpu`, y compris les contrôles facultatifs SPMCSR
et SMCR, sont réservés : un périphérique ne peut pas les remapper. L'indice du bandgap
ADC doit être supérieur ou égal au nombre de canaux externes afin de rester accessible.

Les consommateurs C++ de `builtinDescription()` ou du contenu JSON doivent inclure
`<nlohmann/json.hpp>` explicitement. Les en-têtes publics MCU ne fournissent que les
déclarations anticipées JSON ; un test de compilation vérifie cette indépendance.
Un `AvrCore` construit directement doit recevoir `setTiming()` avant `run()` ou `step()`
(sinon `std::logic_error`). `Device` effectue ce chargement lors de sa construction.

`available()` retourne les identifiants de catalogue en minuscules, utilisés par les
options CLI et la liste de sélection de l'IHM. `Mcu::name()` conserve la casse du JSON
et sert au nom affiché dans l'en-tête de l'IHM. Cette distinction est testée.

La table de 65 536 indices `u16` occupe 128 Kio, partagés par tous les cœurs. Le petit
catalogue partagé distingue 87 handlers (notamment LPM implicite et explicite, de même
mnémonique). Chaque puce conserve 87 paires handler/timing, soit 1 392 octets sur la
plateforme 64 bits mesurée. Les accès JSON sont calculés une fois par mnémonique lors
de `setTiming()`, puis réutilisés pour les handlers partageant ce mnémonique.
L’ancienne API de diagnostic `instructionTable()` est conservée ; sa table de pointeurs
de 512 Kio n’est initialisée que si un consommateur la demande et n’est pas utilisée
par la boucle d’émulation. Les
mesures de vitesse restent propres au firmware et au cache de la machine ; elles ne
garantissent pas l'absence de régression pour tous les ensembles d'instructions actifs.

Mesure historique de l’ancienne table privée de 1 Mio : sur un cœur avec 512 Kio de L2, en Release GCC 16.1, affinité CPU fixe,
huit exécutions dans l'ordre avant/après/après/avant répété, 30 secondes simulées de
`blink` par exécution : médianes de 164,75 MHz avant et 154,8 MHz après, soit **−6,0 %**.
Le temps CPU (démarrage compris) donne également environ −5,9 %. Ce résultat dépasse
l'objectif de ±3 % de l'ADR ; la mesure initiale de +0,2 % ne permet donc pas de conclure
à une absence générale de régression. L'écart n'est pas attribué au seul cache L2.
Les échantillons et les empreintes des exécutables sont conservés dans
[le relevé du benchmark](benchmarks/mcu-json-l2-512k.json).

## Flash prédécodée

Depuis #13, chaque cœur décode sa flash une fois, avec les cycles de sa description : un emplacement par mot de flash
réunit le handler, le timing compacté et l'opcode (16 octets). La boucle d'émulation fait une seule lecture par
instruction, au lieu de la lecture de l'opcode, puis de son indice, puis de l'entrée handler/timing. Le décodage est
refait par `setTiming()`, par chaque chargement (`loadFlash`, `eraseFlash`, sur la seule zone écrite) et par chaque
effacement ou écriture de page SPM ; un test exécute du code réécrit par SPM. Le coût mémoire est de 256 Kio pour les
16 Ki mots de l'ATmega328P. La table partagée des 65 536 indices ne sert plus qu'au décodage.

Deux autres changements accompagnent la mesure : `Debugger::takeStopRequest()` lit l'indicateur avant de tenter
l'échange atomique, qui n'a lieu que lorsqu'un arrêt est demandé, et l'enregistrement de la couverture des opcodes
(qualification, ADR 0006) passe par une seconde instance de la boucle, choisie une fois par appel de `run()`.

Même protocole que ci-dessous (24 blocs équilibrés, graine 1729, 5 s d'échauffement puis 30 s simulées de `blink` par
exécution, CPU 3, GCC 16.1 Release, hôte partagé) :

| Variante | n | Médiane MHz | Écart-type MHz | Minimum–maximum MHz |
| --- | ---: | ---: | ---: | ---: |
| Moteur initial (avant l'épique #3) | 24 | 160,85 | 6,61 | 137,4–165,0 |
| Table compacte (`develop` avant #13) | 24 | 149,35 | 11,25 | 111,8–157,0 |
| Flash prédécodée | 24 | 186,95 | 6,93 | 168,1–194,1 |

Flash prédécodée / moteur initial : **+16,2 %** en rapport des médianes [+13,4 ; +20,6] %, **+17,4 %** en médiane des
écarts par bloc [+13,5 ; +20,5] %. Par rapport à la table compacte : +25,2 % [+18,9 ; +29,1] %. Les intervalles
excluent zéro et l'objectif « aucun coût mesurable, ±3 % » est tenu avec de la marge : les cycles viennent du JSON et
l'émulation est plus rapide qu'avant l'épique. Les compteurs matériels restent inaccessibles sur l'hôte
(`perf_event_paranoid=4`). Les échantillons sont dans [le relevé](benchmarks/mcu-predecoded-24blocks.json) ; des
compilations ont occupé d'autres cœurs pendant les blocs 19 à 23.

## Mesures de la table compacte

Le premier relevé alterné ne contient que quatre exécutions par variante : médianes
165,7 / 159,85 / 156,85 MHz (moteur initial / table privée de 1 Mio / compacte), soit
−5,34 % pour compacte/initial. Il est conservé comme mesure exploratoire dans
[le relevé initial](benchmarks/mcu-compact.json) ; sa dispersion ne permet pas de
classer les deux nouvelles tables.

Une nouvelle session utilise **24 blocs**, chacun exécutant les trois binaires. Les
six ordres possibles sont équilibrés et mélangés par groupes de six blocs (graine
1729). Chaque binaire reçoit un échauffement de 5 secondes simulées, puis chaque
exécution mesure 30 secondes simulées de `blink`, sur CPU 0 (L2 512 Kio), GCC 16.1
Release. Les 72 échantillons sont conservés, y compris les plus lents. Aucun build
ne tourne pendant la mesure. L'hôte reste partagé ; fréquence et charge extérieure
ne sont pas contrôlées.

| Variante | n | Médiane MHz | Écart-type MHz | Minimum–maximum MHz |
| --- | ---: | ---: | ---: | ---: |
| Moteur initial | 24 | 162,95 | 5,34 | 150,5–167,7 |
| Table privée 1 Mio | 24 | 159,50 | 4,57 | 145,6–162,6 |
| Table compacte | 24 | 156,40 | 5,27 | 139,3–159,3 |

Le rapport des médianes compacte/initial donne **−4,02 %**, avec un intervalle
bootstrap exploratoire à 95 % de [−5,85 ; −1,64] %. Un autre estimateur, la médiane
des écarts relatifs calculés dans chaque bloc, donne **−5,02 %** [−5,73 ; −3,22] %.
Ces estimateurs distincts sont fournis avec leurs propres intervalles dans
[le relevé complet](benchmarks/mcu-dispatch-24blocks.json). Ils ne démontrent pas
le respect de l'objectif ±3 % ; la [flash prédécodée](#flash-prédécodée) l'a ensuite atteint.

Pour compacte/table privée, le rapport des médianes vaut −1,94 % [−3,06 ; +0,51] % ;
la médiane des écarts par bloc vaut −1,41 % [−2,65 ; +0,21] %. Les deux intervalles
contiennent zéro : **le classement entre ces deux variantes n'est pas établi**.
Les intervalles rééchantillonnent 10 000 fois les blocs de cette seule session ;
ils ne remplacent pas des répétitions indépendantes sur plusieurs sessions ou
machines et peuvent sous-estimer la dérive et l'autocorrélation.

### Diagnostic du dispatch et compteurs matériels

`perf stat` a été tenté sur chacun des trois exécutables pour `cycles`,
`instructions`, `branches`, `branch-misses`, `L1-dcache-loads` et
`L1-dcache-load-misses` en espace utilisateur. Les trois essais ont été refusés
par l'hôte (`perf_event_paranoid=4`), y compris hors du bac à sable. Les refus bruts
figurent dans le relevé ; **IPC, instructions retirées et taux de défauts n'ont pas
été mesurés**. La configuration du noyau n'a pas été modifiée.

Les [extraits de désassemblage](benchmarks/dispatch-snippets.txt) montrent une
lecture de pointeur indexée par opcode dans le moteur initial ; la table compacte
ajoute la lecture dépendante de l'indice avant celle de l'entrée handler/timing.
La grande table charge aussi le timing ; les handlers configurables effectuent
des extractions de champs pour les coûts mémoire et les skips. La chaîne de
dépendances et ce travail supplémentaire sont des causes possibles. Le code
statique ne permet pas de quantifier leur contribution, ni de conclure à une
cause liée au cache. L'attribution demande encore les compteurs matériels sur
une machine qui en autorise l'accès.

Le protocole et les tentatives `perf stat` sont reproductibles sous Linux avec
les trois binaires Release conservés (empreintes SHA-256 dans le relevé) :

```sh
build/tests/siliconforge_compare_dispatch \
  --baseline /path/to/initial --large /path/to/large --compact /path/to/compact \
  --firmware firmware/prebuilt/blink.hex --output /tmp/dispatch.json \
  --cpu 0 --blocks 24 --seconds 30 --seed 1729 --perf --perf-repeats 20
```

L'outil (`tests/bench/CompareDispatch.cpp`, compilé sous Linux) mesure le débit
annoncé par la boucle d'émulation et conserve également les temps CPU et muraux du
processus (démarrage compris). `--perf` collecte les événements ci-dessus, ou leur
diagnostic d'échec ; il ne change aucune permission. Il remplace un script Python :
statistiques et format du relevé sont les mêmes, mais une même graine ne donne plus
le même ordre des blocs ni les mêmes tirages bootstrap que ce script.
Les variantes d'architecture de dispatch suggérées restent des expériences futures.

### Temps de construction

Sur trois séries de 100 opérations après échauffement, la création d'une puce passe
de 5 538 à 463 µs et `setTiming()` de 4 833 à 21 µs (environ ×12 et ×231).
Le benchmark manuel est disponible sans alourdir la construction normale :

```sh
cmake --build build --target siliconforge_mcu_bench
build/tests/siliconforge_mcu_bench
```

Les échantillons sont dans [le relevé de comparaison](benchmarks/mcu-compact.json).
L'inspection de la mémoire des timings passe par un ami réservé aux tests et au
benchmark, sans accesseur public `timingTableBytes()`. Les 463 µs de création
incluent le parsing et la configuration ; un cache du JSON intégré reste une piste
ultérieure, sans gain mesuré ici.

## Limite des timings avec PC sur trois octets

`pc3Bytes` remplace uniquement `cycles` lorsque `cpu.pcBytes` vaut 3. Les champs
`taken`, `skipOneWord`, `skipTwoWords` et `sram`, lorsqu'ils sont présents, conservent
leur valeur JSON ; ils ne possèdent pas de variante spécifique au PC sur trois octets.
Les cas absents héritent du coût de base sélectionné. Un futur MCU nécessitant des
variantes de ces cas demandera une extension versionnée du format.
