// A chaser on a 74HC595 (circuits/shift-register-chase.json), the subject of scenarios/shift-register-chase.json: the
// hardware SPI sends one byte, MSB first, and RCLK copies it to the outputs, so that one lit LED walks from QA to QH and
// back every 100 ms. Wiring: SER on D11 (MOSI), SRCLK on D13 (SCK), RCLK on D10.
#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

#ifndef STEP_MS
#define STEP_MS 100
#endif

static void show(uint8_t pattern) {
    SPDR = pattern;
    loop_until_bit_is_set(SPSR, SPIF);
    PORTB |= _BV(PORTB2);                 // RCLK rising: the register is copied to the outputs
    PORTB &= (uint8_t)~_BV(PORTB2);
}

int main(void) {
    DDRB |= _BV(DDB2) | _BV(DDB3) | _BV(DDB5);
    SPCR = _BV(SPE) | _BV(MSTR) | _BV(SPR0);  // Master, mode 0, MSB first, clock / 16: 1 MHz
    for (;;) {
        for (uint8_t i = 0; i < 8; ++i) {
            show((uint8_t)(1u << i));
            _delay_ms(STEP_MS);
        }
        for (uint8_t i = 6; i > 0; --i) {
            show((uint8_t)(1u << i));
            _delay_ms(STEP_MS);
        }
    }
}
