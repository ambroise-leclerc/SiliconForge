# MCU discovery in --help, a description loaded by file and by catalog name, and the JSON path of an invalid one.
# cmake -DAPP=<siliconforge> -DSOURCE=<repository> -DWORK=<scratch directory> -P McuCliTests.cmake
# A CMake script needs nothing beyond the build tools, on every platform (issue #34).
foreach(variable IN ITEMS APP SOURCE WORK)
    if(NOT DEFINED ${variable})
        message(FATAL_ERROR "${variable} is not defined")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
set(chip "${WORK}/atmega168.json")
set(firmware "${SOURCE}/firmware/prebuilt/blink.hex")

# Runs the application; fails unless it exits with `expected`. Leaves its streams in `stdout` and `stderr`.
function(run expected)
    execute_process(COMMAND "${APP}" ${ARGN} TIMEOUT 20
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result STREQUAL "${expected}")
        message(FATAL_ERROR "siliconforge ${ARGN}: exit ${result}, expected ${expected}\n${out}\n${err}")
    endif()
    set(stdout "${out}" PARENT_SCOPE)
    set(stderr "${err}" PARENT_SCOPE)
endfunction()

function(expect_contains text expected what)
    string(FIND "${text}" "${expected}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR "${what} lacks '${expected}':\n${text}")
    endif()
endfunction()

# The ATmega168 derived from the shipped ATmega328P, as docs/MCU-DESCRIPTIONS.md describes it.
file(READ "${SOURCE}/mcus/atmega328p.json" d)
string(JSON d SET "${d}" name "\"ATmega168\"")
string(JSON d SET "${d}" memories flash size 16384)
string(JSON d SET "${d}" memories sram size 1024)
string(JSON d SET "${d}" memories eeprom size 512)
string(JSON d SET "${d}" registers SPH reset 4)
file(WRITE "${chip}" "${d}")

foreach(order IN ITEMS help-first path-first)
    if(order STREQUAL "help-first")
        run(0 --help --mcu-path "${WORK}")
    else()
        run(0 --mcu-path "${WORK}" --help)
    endif()
    expect_contains("${stdout}" "atmega328p attiny424 atmega2560 atmega168" "--help (${order})")
    expect_contains("${stdout}" "--mcu-file" "--help (${order})")
endforeach()

run(0 --mcu-file "${chip}" --headless --speed max --duration 0.1 "${firmware}")
run(0 --mcu-path "${WORK}" --mcu ATMEGA168 --headless --speed max --duration 0.1 "${firmware}")

string(JSON count LENGTH "${d}" peripherals)
math(EXPR last "${count} - 1")
set(adc -1)
foreach(index RANGE ${last})
    string(JSON type GET "${d}" peripherals ${index} type)
    if(type STREQUAL "avr.adc")
        set(adc ${index})
        break()
    endif()
endforeach()
if(adc EQUAL -1)
    message(FATAL_ERROR "The ATmega328P description has no avr.adc peripheral")
endif()
string(JSON d SET "${d}" peripherals ${adc} vector "\"missing\"")
file(WRITE "${chip}" "${d}")
run(1 --mcu-file "${chip}")
expect_contains("${stderr}" "/peripherals/${adc}/vector" "the diagnostic of an invalid description")

file(REMOVE_RECURSE "${WORK}")

# The target chosen at launch (#98): by name, or by the circuit that carries it.
run(0 --headless --mcu attiny424 --duration 0.25 "${SOURCE}/firmware/prebuilt/attiny424_tca.hex")
expect_contains("${stdout}" "ATtiny424 ready" "the ATtiny424 chosen with --mcu")
expect_contains("${stdout}" "TCA0 200" "the TCA0 interrupts of the ATtiny424")
run(0 --headless --circuit atmega2560-demo --duration 0.05 "${SOURCE}/firmware/prebuilt/atmega2560_far.hex")
expect_contains("${stdout}" "USART0: far call at 0x30000 returned" "the ATmega2560 chosen by its circuit")
# The image that ends on the last byte of the ATtiny424 Flash runs until its BREAK, there; one byte more is refused at
# launch (#100).
run(2 --headless --mcu attiny424 --duration 0.001 "${SOURCE}/tests/data/attiny424-flash-last-byte.hex")
expect_contains("${stderr}" "stop: break instruction" "the image that ends on the last byte of the ATtiny424 Flash")
run(1 --headless --mcu attiny424 --duration 0.001 "${SOURCE}/tests/data/attiny424-flash-overflow.hex")
expect_contains("${stderr}" "Flash address 0x1000 is outside ATtiny424 memory" "the launch of an image beyond the ATtiny424 Flash")

# The three targets chosen in a project (#102): a circuit saved in the project names its chip, and opening it again
# selects that chip and its pins, whatever the firmware was built for.
file(MAKE_DIRECTORY "${WORK}/project")
foreach(target IN ITEMS "arduino-demo;uart_echo.hex;ready" "attiny424-demo;attiny424_tca.hex;ATtiny424 ready"
                        "atmega2560-demo;atmega2560_far.hex;USART0: SP restored after a 3-byte return")
    list(GET target 0 circuit)
    list(GET target 1 firmware)
    list(GET target 2 expected)
    file(READ "${SOURCE}/circuits/${circuit}.json" saved)
    file(WRITE "${WORK}/project/${circuit}.json" "${saved}")
    run(0 --headless --circuit "${WORK}/project/${circuit}.json" --duration 0.05 "${SOURCE}/firmware/prebuilt/${firmware}")
    expect_contains("${stdout}" "${expected}" "the target of ${circuit}.json")
endforeach()

# A circuit saved by the editor of the window (#126) runs from the command line.
run(0 --headless --circuit "${SOURCE}/tests/data/saved-blink.json" --duration 0.05 "${SOURCE}/firmware/prebuilt/blink.hex")

# An unknown target is named, with where it comes from and the chips of the catalog.
run(1 --headless --mcu attiny9999 --duration 0.01 "${firmware}")
expect_contains("${stderr}" "Unknown microcontroller 'attiny9999' (available: atmega328p, attiny424, atmega2560)" "--mcu attiny9999")
file(READ "${SOURCE}/circuits/attiny424-demo.json" saved)
string(JSON saved SET "${saved}" chip mcu "\"attiny9999\"")
file(WRITE "${WORK}/project/unknown.json" "${saved}")
run(1 --headless --circuit "${WORK}/project/unknown.json" --duration 0.01 "${firmware}")
expect_contains("${stderr}" "${WORK}/project/unknown.json/chip/mcu: Unknown microcontroller 'attiny9999' (available: atmega328p, attiny424, atmega2560)"
                "a circuit that names an unknown chip")
file(REMOVE_RECURSE "${WORK}")
