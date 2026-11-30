# Qualification du cœur : ATtiny424

<!-- Généré par `cmake --build build --target qualification` (ADR 0006). Ne pas modifier à la main. -->

**Niveau : partiellement qualifié.** 0 instructions sur 82 qualifiées, dont 0 avec une exception documentée ; 0 programmes compilés sur 0 réussis ; 5 périphériques émulés sur 33 décrits.

## Sources de vérité

- **Décodage** : les 65 536 opcodes sont classés, 63641 instructions et 1895 réservés (341 sont des instructions d'autres cœurs : EIJMP, ELPM, DES…). Un opcode réservé arrête l'exécution (`InvalidOpcode`). La classification est recoupée avec le désassembleur de binutils (`avr-objdump`).
- **Différentiel** : non exécuté (simavr demande avr-libc et un hôte Unix).
- **Cycles** : contrôle de cohérence avec le profil. Validation des timings avec le manuel AVRxt en attente.
- **Programmes compilés** : 0 variantes (`firmware/qualification/`, `-O0`, `-O2`, `-Os`) rendant leur verdict sur les octets réservés 0xFC à 0xFF.
- **Couverture des tests** : 40 instructions sur 82 exécutées par la suite de tests unitaires et d'intégration ; la colonne *Opcodes* compte les encodages distincts exercés par les tests, puis par l'ensemble de la qualification.

## Matrice

✅ vérifié · ⚠️ exception documentée · ❌ en défaut · — non mesuré

| Instruction | Décodage | Sémantique | Flags | Cycles | Différentiel | Opcodes (tests / qualification) |
| --- | --- | --- | --- | --- | --- | --- |
| `adc` | ✅ 1024 opcodes, AVR (alias : rol) | —  | —  | —  | —  | 5 / 5 sur 1024 |
| `add` | ✅ 1024 opcodes, AVR (alias : lsl) | —  | —  | —  | —  | 1 / 1 sur 1024 |
| `adiw` | ✅ 256 opcodes, AVR | —  | —  | —  | —  | 2 / 2 sur 256 |
| `and` | ✅ 1024 opcodes, AVR (alias : tst) | —  | —  | —  | —  | 0 / 0 sur 1024 |
| `andi` | ✅ 4096 opcodes, AVR (alias : cbr) | —  | —  | —  | —  | 0 / 0 sur 4096 |
| `asr` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `bclr` | ✅ 8 opcodes, AVR (alias : clc, clh, cli, cln, cls, clt, clv, clz) | —  | —  | —  | —  | 1 / 1 sur 8 |
| `bld` | ✅ 256 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 256 |
| `brbc` | ✅ 1024 opcodes, AVR (alias : brcc, brge, brhc, brid, brne, brpl, brtc, brvc) | —  | —  | —  | —  | 4 / 4 sur 1024 |
| `brbs` | ✅ 1024 opcodes, AVR (alias : brcs, breq, brhs, brie, brlt, brmi, brts, brvs) | —  | —  | —  | —  | 2 / 2 sur 1024 |
| `break` | ✅ 1 opcode, AVRe | —  | —  | —  | —  | 1 / 1 sur 1 |
| `bset` | ✅ 8 opcodes, AVR (alias : sec, seh, sei, sen, ses, set, sev, sez) | —  | —  | —  | —  | 1 / 1 sur 8 |
| `bst` | ✅ 256 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 256 |
| `cbi` | ✅ 256 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 256 |
| `com` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 2 / 2 sur 32 |
| `cp` | ✅ 1024 opcodes, AVR | —  | —  | —  | —  | 1 / 1 sur 1024 |
| `cpc` | ✅ 1024 opcodes, AVR | —  | —  | —  | —  | 3 / 3 sur 1024 |
| `cpi` | ✅ 4096 opcodes, AVR | —  | —  | —  | —  | 3 / 3 sur 4096 |
| `cpse` | ✅ 1024 opcodes, AVR | —  | —  | —  | —  | 2 / 2 sur 1024 |
| `dec` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 1 / 1 sur 32 |
| `eor` | ✅ 1024 opcodes, AVR (alias : clr) | —  | —  | —  | —  | 1 / 1 sur 1024 |
| `fmul` | ✅ 64 opcodes, AVRe+ | —  | —  | —  | —  | 0 / 0 sur 64 |
| `fmuls` | ✅ 64 opcodes, AVRe+ | —  | —  | —  | —  | 0 / 0 sur 64 |
| `fmulsu` | ✅ 64 opcodes, AVRe+ | —  | —  | —  | —  | 0 / 0 sur 64 |
| `icall` | ✅ 1 opcode, AVR | —  | —  | —  | —  | 0 / 0 sur 1 |
| `ijmp` | ✅ 1 opcode, AVR | —  | —  | —  | —  | 0 / 0 sur 1 |
| `in` | ✅ 2048 opcodes, AVR | —  | —  | —  | —  | 3 / 3 sur 2048 |
| `inc` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 2 / 2 sur 32 |
| `ld -x` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `ld -y` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `ld -z` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `ld x` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `ld x+` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `ld y+` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `ld z+` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 1 / 1 sur 32 |
| `ldd y` | ✅ 2048 opcodes, AVR (alias : ld y) | —  | —  | —  | —  | 0 / 0 sur 2048 |
| `ldd z` | ✅ 2048 opcodes, AVR (alias : ld z) | —  | —  | —  | —  | 1 / 1 sur 2048 |
| `ldi` | ✅ 4096 opcodes, AVR (alias : ser) | —  | —  | —  | —  | 25 / 25 sur 4096 |
| `lds` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 2 / 2 sur 32 |
| `lpm` | ✅ 33 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 33 |
| `lpm z+` | ✅ 32 opcodes, AVRe | —  | —  | —  | —  | 0 / 0 sur 32 |
| `lsr` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `mov` | ✅ 1024 opcodes, AVR | —  | —  | —  | —  | 8 / 8 sur 1024 |
| `movw` | ✅ 256 opcodes, AVRe | —  | —  | —  | —  | 5 / 5 sur 256 |
| `mul` | ✅ 1024 opcodes, AVRe+ | —  | —  | —  | —  | 0 / 0 sur 1024 |
| `muls` | ✅ 256 opcodes, AVRe+ | —  | —  | —  | —  | 0 / 0 sur 256 |
| `mulsu` | ✅ 64 opcodes, AVRe+ | —  | —  | —  | —  | 0 / 0 sur 64 |
| `neg` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `nop` | ✅ 1 opcode, AVR | —  | —  | —  | —  | 1 / 1 sur 1 |
| `or` | ✅ 1024 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 1024 |
| `ori` | ✅ 4096 opcodes, AVR (alias : sbr) | —  | —  | —  | —  | 0 / 0 sur 4096 |
| `out` | ✅ 2048 opcodes, AVR | —  | —  | —  | —  | 5 / 5 sur 2048 |
| `pop` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 2 / 2 sur 32 |
| `push` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 2 / 2 sur 32 |
| `rcall` | ✅ 4096 opcodes, AVR | —  | —  | —  | —  | 6 / 6 sur 4096 |
| `ret` | ✅ 1 opcode, AVR | —  | —  | —  | —  | 1 / 1 sur 1 |
| `reti` | ✅ 1 opcode, AVR | —  | —  | —  | —  | 1 / 1 sur 1 |
| `rjmp` | ✅ 4096 opcodes, AVR | —  | —  | —  | —  | 12 / 12 sur 4096 |
| `ror` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `sbc` | ✅ 1024 opcodes, AVR | —  | —  | —  | —  | 2 / 2 sur 1024 |
| `sbci` | ✅ 4096 opcodes, AVR | —  | —  | —  | —  | 1 / 1 sur 4096 |
| `sbi` | ✅ 256 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 256 |
| `sbic` | ✅ 256 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 256 |
| `sbis` | ✅ 256 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 256 |
| `sbiw` | ✅ 256 opcodes, AVR | —  | —  | —  | —  | 1 / 1 sur 256 |
| `sbrc` | ✅ 256 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 256 |
| `sbrs` | ✅ 256 opcodes, AVR | —  | —  | —  | —  | 1 / 1 sur 256 |
| `sleep` | ✅ 1 opcode, AVR | —  | —  | —  | —  | 0 / 0 sur 1 |
| `st -x` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `st -y` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `st -z` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `st x` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `st x+` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 1 / 1 sur 32 |
| `st y+` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `st z+` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `std y` | ✅ 2048 opcodes, AVR (alias : st y) | —  | —  | —  | —  | 0 / 0 sur 2048 |
| `std z` | ✅ 2048 opcodes, AVR (alias : st z) | —  | —  | —  | —  | 1 / 1 sur 2048 |
| `sts` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 2 / 2 sur 32 |
| `sub` | ✅ 1024 opcodes, AVR | —  | —  | —  | —  | 4 / 4 sur 1024 |
| `subi` | ✅ 4096 opcodes, AVR | —  | —  | —  | —  | 4 / 4 sur 4096 |
| `swap` | ✅ 32 opcodes, AVR | —  | —  | —  | —  | 0 / 0 sur 32 |
| `wdr` | ✅ 1 opcode, AVR | —  | —  | —  | —  | 0 / 0 sur 1 |

## Programmes compilés

| Programme | -O0 | -O2 | -Os |
| --- | --- | --- | --- |

## Périphériques

Les périphériques de la description, émulés par une fabrique de l'architecture ou réduits à leurs registres ([format des descriptions](../MCU-DESCRIPTIONS.md)). Leurs tests sont listés dans le [guide de la qualification](../QUALIFICATION.md#périphériques-par-cible).

| Périphérique | Modèle | État | Limites documentées |
| --- | --- | --- | --- |
| AC0 | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| ADC0 | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| BOD | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| CCL | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| CLKCTRL | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| CPU | `avr.unmodeled` | ⚠️ en partie dans le cœur | CPU_SPH, CPU_SPL, CPU_SREG : registres du cœur du CPU ; les autres sont de stockage simple. |
| CPUINT | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| CRCSCAN | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| EVSYS | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| FUSE | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| GPIO | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| LOCKBIT | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| NVMCTRL | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| PORTA | `avr.port` | ✅ émulé | Interruptions de broche (ISC, INTFLAGS), inversion (INVEN) et PORTCTRL non modélisés : registres de stockage. |
| PORTB | `avr.port` | ✅ émulé | Interruptions de broche (ISC, INTFLAGS), inversion (INVEN) et PORTCTRL non modélisés : registres de stockage. |
| PORTC | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| PORTMUX | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| RSTCTRL | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| RTC | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| SIGROW | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| SLPCTRL | `avr.unmodeled` | ⚠️ en partie dans le cœur | SLPCTRL_CTRLA : registres du cœur du CPU ; les autres sont de stockage simple. |
| SPI0 | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| SYSCFG | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| TCA0 | `avr.tca` | ✅ émulé | Mode partagé (SPLITM), entrées d'événements, ALUPD et sorties en mode NORMAL non modélisés ; horloge du périphérique égale à celle du CPU. |
| TCB0 | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| TCB1 | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| TWI0 | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| USART0 | `avr.usartxt` | ✅ émulé | Mode asynchrone seulement : synchrone, SPI hôte, RS-485, IrDA, détection de début de trame et bauds automatiques non modélisés ; horloge du périphérique égale à celle du CPU. |
| USART1 | `avr.usartxt` | ✅ émulé | Mode asynchrone seulement : synchrone, SPI hôte, RS-485, IrDA, détection de début de trame et bauds automatiques non modélisés ; horloge du périphérique égale à celle du CPU. |
| USERROW | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| VPORTC | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| VREF | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| WDT | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |

## Exceptions

- **`call` et `jmp` absents** : comme sur la puce, ils ne font pas partie du jeu d'instructions ; leur opcode arrête l'exécution (`InvalidOpcode`) avant de changer l'état. Les vecteurs et les appels passent par `rjmp` et `rcall`.
- **`spm` absent** : sans registre de contrôle de l'auto-programmation dans la description, l'opcode arrête l'exécution (`InvalidOpcode`).
- **Horloge fixe** : CLKCTRL n'est pas émulé ; le CPU et ses périphériques tournent à 3,33 MHz (`clockHz`). Un firmware qui change le prescaler doit changer `clockHz` en conséquence.
- **Contrôleur d'interruptions** : CPUINT n'est pas émulé. Seule sa règle de niveau 0 s'applique : I n'est pas effacé à l'entrée du vecteur et une seule interruption est servie jusqu'au `reti`. Il n'y a ni niveau 1 ni priorité tournante.
- **Cycles provisoires** : la table `timing` est contrôlée pour sa cohérence avec le profil, pas encore avec la colonne de ce cœur dans l'*AVR Instruction Set Manual*.
- **Pas de différentiel** : la campagne contre simavr n'a pas été exécutée pour cette puce. Ses instructions sont exercées par les tests unitaires et par son firmware de recette ([périphériques par cible](../QUALIFICATION.md#périphériques-par-cible)).
- **Pas de programme compilé** : les programmes de `firmware/qualification/` n'ont pas été compilés pour cette puce.

Les encodages que le manuel déclare indéfinis (`LD r26, X+`, `ST X+, r26`…) sont exécutés de façon déterministe mais ne sont pas comparés.
