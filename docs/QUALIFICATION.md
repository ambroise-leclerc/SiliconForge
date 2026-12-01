# Qualification du cœur CPU

La qualification répond à une question : **le firmware se comporte-t-il comme sur la vraie puce ?** Elle met en
œuvre l'[ADR 0006](adr/0006-qualification-coeur.md) avec quatre sources de vérité indépendantes de l'émulateur,
exécutées par CTest et consolidées dans une matrice publiée dans [`docs/qualification/`](qualification/README.md).

| Source | Outil | Ce qui est comparé | Référence |
| --- | --- | --- | --- |
| Décodage | `tests/unit/OpcodeClassTests.cpp` | Classe de chacun des 65 536 opcodes | Désassembleur de binutils (`avr-objdump`) |
| Différentiel | `siliconforge_differential` | Registres, SREG, SP, PC, SRAM et cycles après chaque instruction | simavr, épinglé par CPM |
| Cycles | `siliconforge_qualification cycles` | Chaque cas de la table `timing` | Description de la puce et *AVR Instruction Set Manual* |
| Programmes | `siliconforge_qualification program` | Verdict de programmes C compilés en `-O0`, `-O2`, `-Os` | Valeurs calculées sur l'hôte, libgcc, avr-libc |

## Lancer la qualification

```sh
cmake --build build --target qualification   # tests depuis un état propre, puis docs/qualification/
ctest --test-dir build -L qualification       # les seuls tests de qualification (une seconde environ)
```

La cible `qualification` efface la couverture précédente, lance `ctest -L fast`, puis réécrit dans
`docs/qualification/` la matrice de chaque puce intégrée. L’ATmega328P doit être qualifié ; l’ATtiny424 et
l’ATmega2560 sont publiés à leur niveau (`--require none`). La CI exécute les mêmes tests à chaque PR et publie la matrice en artefact (`qualification`) ;
le workflow *Release assets* la joint à chaque release avec l'animation du README. La copie de `docs/qualification/`
est mise à jour en même temps que la release.

Le différentiel et les programmes compilés demandent la chaîne AVR (`gcc-avr`, `avr-libc`) : sans elle, CTest les
saute et la matrice indique les colonnes non mesurées.

## Décodage et couverture

`avr::classify(opcode)` (`include/siliconforge/arch/avr/Opcodes.hpp`) range chaque opcode parmi les **instructions**,
avec leur mnémonique de la table `timing`, la plus petite variante de cœur qui les possède (AVR, AVRe, AVRe+) et leurs
alias d'assembleur (`lsl`, `clr`, `breq`…), ou parmi les **opcodes réservés**. Parmi ces derniers, 212 sont des instructions
de cœurs non émulés (ELPM, EIJMP, DES, XCH…) et 1 554 n'existent sur aucun AVR. Les tests vérifient que :

- chaque instruction a son entrée dans la table `timing`, et chaque entrée au moins un opcode ;
- chaque opcode réservé arrête l'exécution sur `StopReason::InvalidOpcode`, PC sur l'instruction fautive ;
- `avr-objdump` donne la même lecture des 65 536 opcodes, alias et instructions d'autres cœurs compris.

La **couverture** compte les opcodes exécutés. `avr::OpcodeCoverage::start()` bascule la boucle d'émulation sur une
seconde instance qui enregistre chaque opcode : la boucle habituelle ne paie rien. CTest pose
`SILICONFORGE_OPCODE_COVERAGE` pour la suite de tests (`coverage/tests`) et pour les outils de qualification
(`coverage/qualification`), et chaque processus y écrit son relevé. La matrice distingue ainsi ce que les tests
écrits à la main exercent de ce que la qualification ajoute.

## Tests différentiels contre simavr

`siliconforge_differential` génère des programmes aléatoires reproductibles par leur graine : instructions de calcul,
accès indirects par X, Y, Z (dont des adresses du fichier de registres), LDS/STS, PUSH/POP appariés, branchements,
sauts conditionnels d'un ou deux mots, RJMP, CALL, IJMP, RET, RETI, IN/OUT sur SREG, SP et les GPIOR, LPM. Les sauts vont
toujours vers l'avant : chaque programme se termine. Registres, SREG et SRAM partent du même état aléatoire sur les deux
simulateurs.

Après chaque instruction, registres, SREG, SP, PC, SRAM, GPIOR et cycles sont comparés. Une divergence est **réduite**
automatiquement (delta debugging) au plus petit programme qui la montre encore, puis affichée désassemblée :

```text
Divergence on st -y, r11 (st -y/semantics), program 56:
  r28: 0x4e here, 0x1c on simavr
    0000: e1cd  ldi r28, 0x1d
    0002: e0d0  ldi r29, 0x00
    0004: 92ba  st -y, r11
```

Les écarts imputables à simavr sont listés dans `knownReferenceDivergences` (`tests/qualification/Differential.cpp`)
avec leur justification et la condition exacte qui les délimite. Ils sont comptés, simavr est réaligné sur
SiliconForge et la comparaison continue. Aujourd'hui, un seul écart est connu : simavr met à jour le pointeur après
l'accès, ce qui fausse `LD -X` et `ST X`/`ST -X` (et Y, Z) quand l'adresse est le registre pointeur lui-même.

```sh
build/tests/qualification/siliconforge_differential --seed 1 --programs 2000          # CTest, ~0,2 s
build/tests/qualification/siliconforge_differential --seed 7 --programs 1000000       # campagne longue, ~1 min
```

SLEEP, BREAK, WDR et SPM sont exclus des programmes aléatoires (raisons dans la matrice) et couverts par les tests
unitaires. simavr est sous GPL v3 : il n'est lié qu'à `siliconforge_differential`, exécutable de test jamais installé
ni distribué, et l'option `-DSILICONFORGE_DIFFERENTIAL_TESTS=OFF` le retire.

## Cycles

Pour chaque entrée de la table `timing` de la description et pour chacun de ses cas (`taken`, `skipOneWord`,
`skipTwoWords`, `sram`), un scénario prépare l'état puis mesure l'instruction : branchement pris ou non, saut d'une NOP
ou d'un LDS, accès en SRAM ou à un registre d’E/S d’usage général, pile déplacée pour PUSH/POP. Les adresses
viennent du profil de la cible. Un point de surveillance vérifie l’adresse effectivement utilisée. La mesure
doit égaler la description, qui doit égaler le manuel (table embarquée dans `tests/qualification/Cycles.cpp`). Une
entrée sans scénario est une erreur. `pc3Bytes` est signalé non applicable sur un PC de 16 bits.

Sur l’ATtiny424, le test `CycleConsistency-attiny424` compare les mesures au profil provisoire.
Le rapport indique `mode: consistency`. La matrice laisse les cycles non qualifiés en attendant
la vérification des timings contre la colonne AVRxt du manuel.

Chacun des 63 770 opcodes d'instruction est en outre exécuté une fois depuis l'état de reset, et ses cycles doivent
être l'une des valeurs de son entrée. Les exceptions sont documentées dans la matrice : SPM, dont le manuel ne donne pas
de durée, et `SBI EECR, EERE`, qui arrête le CPU 4 cycles pendant la lecture de l'EEPROM, comme la datasheet.

## Programmes compilés

`firmware/qualification/*.c` est compilé par CMake à trois niveaux d'optimisation (`-O0`, `-O2`, `-Os`) ; chaque
variante est un test CTest. Les binaires ne sont pas versionnés.

| Programme | Ce qu'il vérifie |
| --- | --- |
| `arith` | Addition, soustraction, multiplication, division, modulo, décalages et comparaisons sur 8, 16, 32 et 64 bits, signés ou non (2 034 vérifications, valeurs calculées sur l'hôte) |
| `float` | Flottants logiciels : opérations correctement arrondies au bit près, débordements, NaN, conversions, `sqrtf`, `sinf`, `expf`, `powf`, `strtod` |
| `setjmp` | `setjmp`/`longjmp` depuis 20 niveaux d'appel : valeur de retour, pile, variables `volatile`, SREG |
| `interrupts` | Interruptions imbriquées (comparaison et débordement du Timer0) : ordre, profondeur, registres préservés |
| `stack` | Récursion profonde (Ackermann, récursion mutuelle), grands cadres, arguments variadiques, pointeurs de fonction |
| `libc` | `snprintf`, `sscanf`, `strtol`, `qsort`, `memmove`, `strstr`, accès à la mémoire programme, `ltoa` |

### Convention de verdict

Un programme inclut [`qualification.h`](../firmware/qualification/qualification.h), appelle `check(condition)` pour
chaque vérification puis `finish()`, qui écrit le verdict dans quatre octets d'E/S étendues que l'ATmega328P laisse
réservés et exécute `BREAK` :

| Adresse | Contenu |
| --- | --- |
| `0xFF` | Verdict : `0x01` réussi, `0x02` échoué, `0x00` tant que le programme tourne |
| `0xFE` | Numéro de la première vérification en échec, `0` si aucune |
| `0xFC`–`0xFD` | Nombre de vérifications (octet bas, puis haut) |

`siliconforge_qualification program fichier.hex` lance le programme (200 millions de cycles au plus) et réussit si
l'émulation s'arrête sur `BREAK` avec le verdict `0x01`. `OPAQUE(x)` cache une valeur à l'optimiseur pour que le calcul
ait lieu sur le cœur émulé et non à la compilation.

### Ajouter un programme, ou un test d'avr-libc

Déposez `firmware/qualification/nom.c`, reconfigurez CMake : trois tests `Qualification-Program-nom-O0/O2/Os`
apparaissent. Un test de la suite d'avr-libc (`tests/simulate/` de ses sources) s'adapte en remplaçant son `exit()` de
fin par `finish()` et ses `abort()` par `check(0)` ; il peut alors rejoindre le répertoire tel quel.

## Lire la matrice

[`docs/qualification/atmega328p.md`](qualification/atmega328p.md) donne une ligne par entrée de la table `timing` et une
colonne par source, avec un état par case (vérifié, exception documentée, en défaut, non mesuré). La puce est
**qualifiée** quand chaque ligne est vérifiée ou couverte par une exception documentée, et que tous les programmes
réussissent. La même matrice existe au format JSON (`atmega328p.matrix.json`) pour les outils.

Pour produire une matrice ciblée, lancez `siliconforge_qualification matrix --mcu atmega2560 --results build/qualification`.
Le générateur vérifie le champ `mcu` des rapports et lit la couverture dans les sous-répertoires
`builtin/<cible>`. La couverture des profils chargés depuis JSON et des cœurs autonomes est enregistrée
dans le répertoire parent, hors des matrices des profils intégrés. Relancez les tests pour actualiser
les anciennes mesures dépourvues d’identifiant.

Chaque page publie aussi les **périphériques** de la description : émulés par une fabrique, réduits à leurs
registres de stockage (`avr.unmodeled`), ou en partie dans le cœur (SP, SREG, contrôle du sommeil). Chaque fabrique
y affiche ses limites. Le résumé `README.md` compte les périphériques émulés de chaque puce.

## Périphériques par cible

Les périphériques ne passent pas par le différentiel, qui porte sur le cœur. Ils sont vérifiés par les tests
unitaires de chaque fabrique et par un firmware de recette compilé pour la cible, exécuté par un test d’intégration et
par un scénario de banc. Le circuit du scénario choisit la puce (`chip.mcu`) et une mesure vérifie le signal sur la
broche attendue.

| Cible | Tests unitaires | Firmware de recette | Scénario |
| --- | --- | --- | --- |
| ATmega328P | `GpioTests`, `Timer0Tests`, `UsartTests`, `SpiTests`, `TwiTests`, `EepromAdcTests` | `firmware/src/*.c` (`FirmwareTests`) | `scenarios/pwm-setpoint.json`, `lcd1602*.json`, `tft-*.json` |
| ATtiny424 | `AvrXtPeripheralTests` : PORT/VPORT, TCA0 (TEMP, tampons, PWM simple et double pente, FRQ), USART (BAUD fractionnaire, CLK2X, réception) ; `AvrInterruptTests` (niveau 0 de CPUINT) | `attiny424_tca.c` : TCA0 bascule PA7 par PORT.OUTTGL, l’USART0 compte | `scenarios/attiny424-tca.json` : transitions de PA7 à 1 ms d’intervalle, 500 Hz et 50 %, messages de l’USART0 |
| ATmega2560 | `GpioTests` (port G), `DescriptionTests` (mémoires, ELPM, PC de 3 octets) | `atmega2560_far.c` : routine à 0x30000 appelée et interrompue, messages distincts sur USART0 et USART1 | `scenarios/atmega2560-far.json` : SP restauré après les retours à trois octets, les deux USART, 488 Hz sur PE4 |

Le test d’intégration de l’ATmega2560 arrête l’exécution à l’entrée de la routine et du vecteur de Timer0. Il lit sur
la pile les trois octets de l’adresse de retour, puis vérifie que RET et RETI y reviennent. Les deux cibles gardent des
exceptions documentées. Les cycles de l’ATtiny424 sont seulement cohérents avec son profil provisoire. Aucun programme
de qualification n’est compilé pour ces cibles, et le différentiel simavr ne couvre que l’ATmega328P.

### Recette des cibles ATtiny424 et ATmega2560

Les sources des firmwares de recette sont dans `firmware/src/` (`attiny424_tca.c`, `atmega2560_far.c`). Leurs commandes
de compilation sont dans `firmware/Makefile`, qui fixe `MCU` et `F_CPU` par cible. Les circuits sont dans `circuits/`,
les scénarios dans `scenarios/`, et les deux images de la frontière de Flash de l'ATtiny424 dans `tests/data/`.
L'exécution suivante reproduit la recette depuis un clone, avec la chaîne AVR installée :

```sh
make -C firmware -B -n build/attiny424_tca.hex build/atmega2560_far.hex   # les commandes avr-gcc, sans les lancer
cmake -S . -B build && cmake --build build                               # compile les firmwares dans build/firmware, puis SiliconForge
ctest --test-dir build -L acceptance --output-on-failure                  # les deux nouvelles cibles
cmake --build build --target qualification                               # l'ATmega328P doit rester qualifié
```

Le test `TargetsAcceptance` exécute les scénarios d'intégration marqués `[acceptance]` dans `FirmwareTests`, puis les
deux scénarios de banc. Aucun ne doit être sauté. Comme les tests d'intégration, les scénarios chargent les firmwares
compilés depuis les sources (`build/firmware`), et ceux de `firmware/prebuilt/` seulement sans chaîne AVR. Il écrit ce qu'il a observé dans
`build/tests/TargetsAcceptance/observations.md` : étapes, mesures et sortie de chaque port série. Les mêmes
scénarios se lancent un par un avec `siliconforge bench run scenarios/attiny424-tca.json`.

| Cible | Observation attendue | Vérifiée par |
| --- | --- | --- |
| ATtiny424 | Le vecteur `TCA0_OVF` est atteint, et chaque interruption bascule PA7 une fois par `PORTA.OUTTGL` | `FirmwareTests` (point d'arrêt sur le vecteur) |
| ATtiny424 | PA7 change d'état toutes les millisecondes : 500 Hz, 50 % ; USART0 émet `ATtiny424 ready` puis `TCA0 100` | `attiny424-tca.json` |
| ATtiny424 | Une image dont le dernier octet est à 0x0FFF s'exécute jusqu'à son `BREAK` ; un octet à 0x1000 est refusé | `FirmwareTests`, `McuCliTests`, `BenchCliTests` |
| ATmega2560 | `farChecksum()` à 0x30000 est appelée, interrompue par Timer0, et RETI puis RET reviennent au point attendu avec SP restauré | `FirmwareTests` (points d'arrêt sur les adresses de retour) |
| ATmega2560 | Le firmware mesure SP : 3 octets de moins dans le code lointain, la même valeur après RET et après chaque RETI | `atmega2560-far.json` (`SP restored…`, `SP kept`) |
| ATmega2560 | USART0 et USART1 émettent chacun leurs messages ; 488,28 Hz sur PE4 | `atmega2560-far.json` |
| ATmega328P | La qualification existante : **qualifié, avec exceptions documentées** | cible `qualification` (sortie 1 sinon) |

La CI exécute les mêmes tests (`ctest -L fast`, dont `TargetsAcceptance`) et la même matrice à chaque PR.

La page de chaque cible dans [`docs/qualification/`](qualification/README.md) publie la couverture de ses
instructions (décodage, cycles, opcodes exercés par les tests), l'état de chacun de ses périphériques et ses
exceptions. La section *Exceptions* liste aussi les limites de la puce entière, déduites de sa description et des
sources de vérité absentes : `call`, `jmp` et `spm` absents de l'ATtiny424, horloge fixe sans CLKCTRL, CPUINT réduit à
son niveau 0, cycles provisoires, différentiel et programmes compilés non exécutés pour la puce.

Le même cadre servira aux futures architectures : pour ARM et RISC-V, la référence différentielle sera un autre
simulateur (QEMU, Spike) et les suites de conformité s'y brancheront.
