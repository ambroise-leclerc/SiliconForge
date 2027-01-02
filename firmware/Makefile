# Test firmware for the emulated AVR targets (ATmega328P unless a target says otherwise).
#   make            builds every firmware and the test variants into $(BUILD) (default build/; CMake uses its own)
#   make prebuilt   also refreshes the binaries committed in prebuilt/, used by the integration tests
BUILD  ?= build
MCU    ?= atmega328p
F_CPU  ?= 16000000UL
CC     := avr-gcc
OBJCOPY:= avr-objcopy
# Recursive: a firmware for another chip sets MCU and F_CPU for its own target below.
# The debug information of the ELF files names the sources from here, not by their path on the machine that compiles.
CFLAGS  = -mmcu=$(MCU) -DF_CPU=$(F_CPU) -Os -g -std=gnu11 -Wall -Wextra -Werror \
          '-fdebug-prefix-map=$(CURDIR)=.'

FIRMWARE := blink uart_echo timer0_isr pwm demo counter buttons pwm_setpoint rgb_fade buzzer_melody tft_spi tft_parallel lcd1602 lcd1602_i2c \
            shift_register_chase servo_sweep ws2812_rainbow ws2812_white thermostat \
            pwm_dac transistor_switch button_debounce night_light lm75_read encoder keypad input_probe attiny424_tca atmega2560_far blink_mega
# Variants are built for the tests only and are not committed: blink with a 250 ms half-period (2 Hz).
VARIANTS := blink_250ms
ELF := $(FIRMWARE:%=$(BUILD)/%.elf)
HEX := $(FIRMWARE:%=$(BUILD)/%.hex)

all: $(ELF) $(HEX) $(VARIANTS:%=$(BUILD)/%.hex) $(BUILD)/atmega2560_startup.elf $(BUILD)/attiny424_rodata.elf

# The acceptance firmware of the other targets (#98). The ATtiny424 runs at its reset clock, 20 MHz / 6; the far routine
# of the ATmega2560 is linked beyond the first 128 KiB of Flash.
$(BUILD)/attiny424_tca.elf: MCU := attiny424
$(BUILD)/attiny424_tca.elf: F_CPU := 3333333UL
$(BUILD)/atmega2560_far.elf: MCU := atmega2560
$(BUILD)/blink_mega.elf: MCU := atmega2560
$(BUILD)/atmega2560_far.elf: src/atmega2560_far.c | $(BUILD)
	$(CC) $(CFLAGS) -Wl,--section-start=.fartext=0x30000 -o $@ $<

$(BUILD)/atmega2560_startup.elf: src/atmega2560_startup.c | $(BUILD)
	$(CC) $(filter-out -mmcu=%,$(CFLAGS)) -mmcu=atmega2560 -o $@ $<

# Uses only common AVR instructions. The test linker script supplies the ATtiny424 memory layout.
$(BUILD)/attiny424_rodata.elf: src/attiny424_rodata.S src/attiny424_rodata.ld | $(BUILD)
	$(CC) -mmcu=avr5 -nostdlib -Wl,-T,src/attiny424_rodata.ld -o $@ $<

$(BUILD)/%.elf: src/%.c | $(BUILD)
	$(CC) $(CFLAGS) -o $@ $<

$(BUILD)/blink_250ms.elf: src/blink.c | $(BUILD)
	$(CC) $(CFLAGS) -DBLINK_HALF_PERIOD_MS=250 -o $@ $<

$(BUILD)/ws2812_white.elf: src/ws2812_rainbow.c | $(BUILD)
	$(CC) $(CFLAGS) -DWHITE -o $@ $<

$(BUILD)/%.hex: $(BUILD)/%.elf
	$(OBJCOPY) -O ihex -R .eeprom $< $@

$(BUILD):
	mkdir -p $@

prebuilt: all
	cp $(HEX) prebuilt/
	cp $(BUILD)/blink.elf prebuilt/

clean:
	rm -rf $(BUILD)

# The firmware whose binaries are committed in prebuilt/ (not the test variants), one per line, for the CI.
list:
	@printf '%s\n' $(FIRMWARE)

.PHONY: all prebuilt clean list
