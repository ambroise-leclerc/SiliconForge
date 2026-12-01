# Qualification du cœur : ATmega2560

<!-- Généré par `cmake --build build --target qualification` (ADR 0006). Ne pas modifier à la main. -->

**Niveau : partiellement qualifié.** 0 instructions sur 88 qualifiées, dont 0 avec une exception documentée ; 0 programmes compilés sur 0 réussis ; 19 périphériques émulés sur 31 décrits.

## Sources de vérité

- **Décodage** : les 65 536 opcodes sont classés, 63837 instructions et 1699 réservés (145 sont des instructions d'autres cœurs : EIJMP, ELPM, DES…). Un opcode réservé arrête l'exécution (`InvalidOpcode`). La classification est recoupée avec le désassembleur de binutils (`avr-objdump`).
- **Différentiel** : non exécuté (simavr demande avr-libc et un hôte Unix).
- **Cycles** : 122 scénarios, un par cas de la table `timing` (branchement pris, saut d'un ou deux mots, accès SRAM ou registres), comparés à la description et à l'*AVR Instruction Set Manual (DS40002198B), colonne AVRe+* ; chacun des 63837 opcodes exécuté une fois depuis l'état de reset.
- **Programmes compilés** : 0 variantes (`firmware/qualification/`, `-O0`, `-O2`, `-Os`) rendant leur verdict sur les octets réservés 0xFC à 0xFF.
- **Couverture des tests** : 48 instructions sur 88 exécutées par la suite de tests unitaires et d'intégration ; la colonne *Opcodes* compte les encodages distincts exercés par les tests, puis par l'ensemble de la qualification.

## Matrice

✅ vérifié · ⚠️ exception documentée · ❌ en défaut · — non mesuré

| Instruction | Décodage | Sémantique | Flags | Cycles | Différentiel | Opcodes (tests / qualification) |
| --- | --- | --- | --- | --- | --- | --- |
| `adc` | ✅ 1024 opcodes, AVR (alias : rol) | —  | —  | ✅ 1 | —  | 3 / 3 sur 1024 |
| `add` | ✅ 1024 opcodes, AVR (alias : lsl) | —  | —  | ✅ 1 | —  | 5 / 5 sur 1024 |
| `adiw` | ✅ 256 opcodes, AVR | —  | —  | ✅ 2 | —  | 1 / 1 sur 256 |
| `and` | ✅ 1024 opcodes, AVR (alias : tst) | —  | —  | ✅ 1 | —  | 0 / 0 sur 1024 |
| `andi` | ✅ 4096 opcodes, AVR (alias : cbr) | —  | —  | ✅ 1 | —  | 1 / 1 sur 4096 |
| `asr` | ✅ 32 opcodes, AVR | —  | —  | ✅ 1 | —  | 0 / 0 sur 32 |
| `bclr` | ✅ 8 opcodes, AVR (alias : clc, clh, cli, cln, cls, clt, clv, clz) | —  | —  | ✅ 1 | —  | 1 / 1 sur 8 |
| `bld` | ✅ 256 opcodes, AVR | —  | —  | ✅ 1 | —  | 0 / 0 sur 256 |
| `brbc` | ✅ 1024 opcodes, AVR (alias : brcc, brge, brhc, brid, brne, brpl, brtc, brvc) | —  | —  | ✅ 1 / 2 | —  | 9 / 9 sur 1024 |
| `brbs` | ✅ 1024 opcodes, AVR (alias : brcs, breq, brhs, brie, brlt, brmi, brts, brvs) | —  | —  | ✅ 1 / 2 | —  | 3 / 3 sur 1024 |
| `break` | ✅ 1 opcode, AVRe | —  | —  | ✅ 1 | —  | 1 / 1 sur 1 |
| `bset` | ✅ 8 opcodes, AVR (alias : sec, seh, sei, sen, ses, set, sev, sez) | —  | —  | ✅ 1 | —  | 1 / 1 sur 8 |
| `bst` | ✅ 256 opcodes, AVR | —  | —  | ✅ 1 | —  | 0 / 0 sur 256 |
| `call` | ✅ 64 opcodes, AVR | —  | —  | ✅ 5 | —  | 2 / 2 sur 64 |
| `cbi` | ✅ 256 opcodes, AVR | —  | —  | ✅ 2 | —  | 0 / 0 sur 256 |
| `com` | ✅ 32 opcodes, AVR | —  | —  | ✅ 1 | —  | 0 / 0 sur 32 |
| `cp` | ✅ 1024 opcodes, AVR | —  | —  | ✅ 1 | —  | 5 / 5 sur 1024 |
| `cpc` | ✅ 1024 opcodes, AVR | —  | —  | ✅ 1 | —  | 7 / 7 sur 1024 |
| `cpi` | ✅ 4096 opcodes, AVR | —  | —  | ✅ 1 | —  | 5 / 5 sur 4096 |
| `cpse` | ✅ 1024 opcodes, AVR | —  | —  | ✅ 1 / 2 / 3 | —  | 1 / 1 sur 1024 |
| `dec` | ✅ 32 opcodes, AVR | —  | —  | ✅ 1 | —  | 1 / 1 sur 32 |
| `eicall` | ✅ 1 opcode, AVRe+ | —  | —  | ✅ 4 | —  | 1 / 1 sur 1 |
| `eijmp` | ✅ 1 opcode, AVRe+ | —  | —  | ✅ 2 | —  | 1 / 1 sur 1 |
| `elpm` | ✅ 65 opcodes, AVRe+ | —  | —  | ✅ 3 | —  | 5 / 5 sur 65 |
| `eor` | ✅ 1024 opcodes, AVR (alias : clr) | —  | —  | ✅ 1 | —  | 4 / 4 sur 1024 |
| `fmul` | ✅ 64 opcodes, AVRe+ | —  | —  | ✅ 2 | —  | 0 / 0 sur 64 |
| `fmuls` | ✅ 64 opcodes, AVRe+ | —  | —  | ✅ 2 | —  | 0 / 0 sur 64 |
| `fmulsu` | ✅ 64 opcodes, AVRe+ | —  | —  | ✅ 2 | —  | 0 / 0 sur 64 |
| `icall` | ✅ 1 opcode, AVR | —  | —  | ✅ 4 | —  | 0 / 0 sur 1 |
| `ijmp` | ✅ 1 opcode, AVR | —  | —  | ✅ 2 | —  | 0 / 0 sur 1 |
| `in` | ✅ 2048 opcodes, AVR | —  | —  | ✅ 1 | —  | 18 / 18 sur 2048 |
| `inc` | ✅ 32 opcodes, AVR | —  | —  | ✅ 1 | —  | 0 / 0 sur 32 |
| `jmp` | ✅ 64 opcodes, AVR | —  | —  | ✅ 3 | —  | 1 / 1 sur 64 |
| `ld -x` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 0 / 0 sur 32 |
| `ld -y` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 0 / 0 sur 32 |
| `ld -z` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 0 / 0 sur 32 |
| `ld x` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 1 / 1 sur 32 |
| `ld x+` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 0 / 0 sur 32 |
| `ld y+` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 0 / 0 sur 32 |
| `ld z+` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 1 / 1 sur 32 |
| `ldd y` | ✅ 2048 opcodes, AVR (alias : ld y) | —  | —  | ✅ 2 / 2 | —  | 2 / 2 sur 2048 |
| `ldd z` | ✅ 2048 opcodes, AVR (alias : ld z) | —  | —  | ✅ 2 / 2 | —  | 2 / 2 sur 2048 |
| `ldi` | ✅ 4096 opcodes, AVR (alias : ser) | —  | —  | ✅ 1 | —  | 55 / 55 sur 4096 |
| `lds` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 6 / 6 sur 32 |
| `lpm` | ✅ 33 opcodes, AVR | —  | —  | ✅ 3 | —  | 0 / 0 sur 33 |
| `lpm z+` | ✅ 32 opcodes, AVRe | —  | —  | ✅ 3 | —  | 0 / 0 sur 32 |
| `lsr` | ✅ 32 opcodes, AVR | —  | —  | ✅ 1 | —  | 1 / 1 sur 32 |
| `mov` | ✅ 1024 opcodes, AVR | —  | —  | ✅ 1 | —  | 0 / 0 sur 1024 |
| `movw` | ✅ 256 opcodes, AVRe | —  | —  | ✅ 1 | —  | 18 / 18 sur 256 |
| `mul` | ✅ 1024 opcodes, AVRe+ | —  | —  | ✅ 2 | —  | 5 / 5 sur 1024 |
| `muls` | ✅ 256 opcodes, AVRe+ | —  | —  | ✅ 2 | —  | 0 / 0 sur 256 |
| `mulsu` | ✅ 64 opcodes, AVRe+ | —  | —  | ✅ 2 | —  | 0 / 0 sur 64 |
| `neg` | ✅ 32 opcodes, AVR | —  | —  | ✅ 1 | —  | 0 / 0 sur 32 |
| `nop` | ✅ 1 opcode, AVR | —  | —  | ✅ 1 | —  | 0 / 0 sur 1 |
| `or` | ✅ 1024 opcodes, AVR | —  | —  | ✅ 1 | —  | 0 / 0 sur 1024 |
| `ori` | ✅ 4096 opcodes, AVR (alias : sbr) | —  | —  | ✅ 1 | —  | 0 / 0 sur 4096 |
| `out` | ✅ 2048 opcodes, AVR | —  | —  | ✅ 1 | —  | 10 / 10 sur 2048 |
| `pop` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 9 / 9 sur 32 |
| `push` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 9 / 9 sur 32 |
| `rcall` | ✅ 4096 opcodes, AVR | —  | —  | ✅ 4 | —  | 0 / 0 sur 4096 |
| `ret` | ✅ 1 opcode, AVR | —  | —  | ✅ 5 | —  | 1 / 1 sur 1 |
| `reti` | ✅ 1 opcode, AVR | —  | —  | ✅ 5 | —  | 1 / 1 sur 1 |
| `rjmp` | ✅ 4096 opcodes, AVR | —  | —  | ✅ 2 | —  | 10 / 10 sur 4096 |
| `ror` | ✅ 32 opcodes, AVR | —  | —  | ✅ 1 | —  | 3 / 3 sur 32 |
| `sbc` | ✅ 1024 opcodes, AVR | —  | —  | ✅ 1 | —  | 1 / 1 sur 1024 |
| `sbci` | ✅ 4096 opcodes, AVR | —  | —  | ✅ 1 | —  | 2 / 2 sur 4096 |
| `sbi` | ✅ 256 opcodes, AVR | —  | —  | ✅ 2 | —  | 1 / 1 sur 256 |
| `sbic` | ✅ 256 opcodes, AVR | —  | —  | ✅ 1 / 2 / 3 | —  | 0 / 0 sur 256 |
| `sbis` | ✅ 256 opcodes, AVR | —  | —  | ✅ 1 / 2 / 3 | —  | 0 / 0 sur 256 |
| `sbiw` | ✅ 256 opcodes, AVR | —  | —  | ✅ 2 | —  | 2 / 2 sur 256 |
| `sbrc` | ✅ 256 opcodes, AVR | —  | —  | ✅ 1 / 2 / 3 | —  | 0 / 0 sur 256 |
| `sbrs` | ✅ 256 opcodes, AVR | —  | —  | ✅ 1 / 2 / 3 | —  | 2 / 2 sur 256 |
| `sleep` | ✅ 1 opcode, AVR | —  | —  | ✅ 1 | —  | 0 / 0 sur 1 |
| `spm` | ✅ 1 opcode, AVRe | —  | —  | ⚠️ 1 | —  | 1 / 1 sur 1 |
| `st -x` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 0 / 0 sur 32 |
| `st -y` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 0 / 0 sur 32 |
| `st -z` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 0 / 0 sur 32 |
| `st x` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 0 / 0 sur 32 |
| `st x+` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 2 / 2 sur 32 |
| `st y+` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 0 / 0 sur 32 |
| `st z+` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 0 / 0 sur 32 |
| `std y` | ✅ 2048 opcodes, AVR (alias : st y) | —  | —  | ✅ 2 / 2 | —  | 4 / 4 sur 2048 |
| `std z` | ✅ 2048 opcodes, AVR (alias : st z) | —  | —  | ✅ 2 / 2 | —  | 0 / 0 sur 2048 |
| `sts` | ✅ 32 opcodes, AVR | —  | —  | ✅ 2 / 2 | —  | 5 / 5 sur 32 |
| `sub` | ✅ 1024 opcodes, AVR | —  | —  | ✅ 1 | —  | 1 / 1 sur 1024 |
| `subi` | ✅ 4096 opcodes, AVR | —  | —  | ✅ 1 | —  | 3 / 3 sur 4096 |
| `swap` | ✅ 32 opcodes, AVR | —  | —  | ✅ 1 | —  | 0 / 0 sur 32 |
| `wdr` | ✅ 1 opcode, AVR | —  | —  | ✅ 1 | —  | 0 / 0 sur 1 |

## Programmes compilés

| Programme | -O0 | -O2 | -Os |
| --- | --- | --- | --- |

## Périphériques

Les périphériques de la description, émulés par une fabrique de l'architecture ou réduits à leurs registres ([format des descriptions](../MCU-DESCRIPTIONS.md)). Leurs tests sont listés dans le [guide de la qualification](../QUALIFICATION.md#périphériques-par-cible).

| Périphérique | Modèle | État | Limites documentées |
| --- | --- | --- | --- |
| PORTA | `avr.gpio` | ✅ émulé |  |
| PORTB | `avr.gpio` | ✅ émulé |  |
| PORTC | `avr.gpio` | ✅ émulé |  |
| PORTD | `avr.gpio` | ✅ émulé |  |
| PORTE | `avr.gpio` | ✅ émulé |  |
| PORTF | `avr.gpio` | ✅ émulé |  |
| PORTG | `avr.gpio` | ✅ émulé |  |
| PORTH | `avr.gpio` | ✅ émulé |  |
| PORTJ | `avr.gpio` | ✅ émulé |  |
| PORTK | `avr.gpio` | ✅ émulé |  |
| PORTL | `avr.gpio` | ✅ émulé |  |
| TIMER0 | `avr.timer8` | ✅ émulé | Horloge externe (CSn = 6 et 7) non modélisée. |
| USART0 | `avr.usart` | ✅ émulé | Mode asynchrone seulement : modes synchrone et SPI maître non modélisés. |
| USART1 | `avr.usart` | ✅ émulé | Mode asynchrone seulement : modes synchrone et SPI maître non modélisés. |
| USART2 | `avr.usart` | ✅ émulé | Mode asynchrone seulement : modes synchrone et SPI maître non modélisés. |
| USART3 | `avr.usart` | ✅ émulé | Mode asynchrone seulement : modes synchrone et SPI maître non modélisés. |
| SPI | `avr.spi` | ✅ émulé | Maître seulement (#64). |
| TWI | `avr.twi` | ✅ émulé | Maître seulement. |
| EEPROM | `avr.eeprom` | ✅ émulé |  |
| AC | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| TC2 | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| WDT | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| TC5 | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| TC4 | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| TC3 | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| TC1 | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| JTAG | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| EXINT | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| ADC | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| FUSE | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |
| LOCKBIT | `avr.unmodeled` | ⚠️ registres seuls | Registres de stockage simple : le firmware relit ce qu'il écrit, sans autre effet. |

## Exceptions

- **Cycles de `spm`** : le manuel ne donne pas de nombre de cycles : le CPU est arrêté pendant l'effacement ou l'écriture de la page, quelques ms que l'émulateur ne modélise pas. La description compte l'instruction elle-même, 1 cycle.
- **`sbi 0x1f, 0`** : 4 cycles de plus. SBI active EERE et ajoute les cycles de lecture du périphérique `avr.eeprom`.
- **Pas de différentiel** : la campagne contre simavr n'a pas été exécutée pour cette puce. Ses instructions sont exercées par les tests unitaires et par son firmware de recette ([périphériques par cible](../QUALIFICATION.md#périphériques-par-cible)).
- **Pas de programme compilé** : les programmes de `firmware/qualification/` n'ont pas été compilés pour cette puce.

Les encodages que le manuel déclare indéfinis (`LD r26, X+`, `ST X+, r26`…) sont exécutés de façon déterministe mais ne sont pas comparés.
