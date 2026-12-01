// Three PWM channels on an RGB LED (circuits/rgb-fade.json), the subject of scenarios/rgb-fade.json: green on D5 (OC0B) and
// blue on D6 (OC0A) from the hardware PWM of Timer0, red on D3 by a software PWM stepped by the overflow of the same timer
// (the ATmega328P of the emulator has Timer0 as its only timer with outputs). The three follow a triangle wave of 512 steps,
// 120 degrees apart, so that the colour goes round.
#include <avr/interrupt.h>
#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

#ifndef FADE_STEP_MS
#define FADE_STEP_MS 12
#endif

static volatile uint8_t red64;  // The duty of the software channel, in 64ths

// 0 to 255 and back over 512 steps.
static uint8_t wave(uint16_t position, uint16_t phase) {
    const uint16_t p = (position + phase) % 512u;
    return p < 256u ? (uint8_t)p : (uint8_t)(511u - p);
}

ISR(TIMER0_OVF_vect) {  // Every 256 * 8 cycles: 128 us, a software period of 64 of them, 8.2 ms
    static uint8_t phase;
    phase = (uint8_t)((phase + 1u) & 63u);
    if (phase < red64)
        PORTD |= _BV(PORTD3);
    else
        PORTD &= (uint8_t)~_BV(PORTD3);
}

int main(void) {
    DDRD |= _BV(DDD3) | _BV(DDD5) | _BV(DDD6);
    TCCR0A = _BV(COM0A1) | _BV(COM0B1) | _BV(WGM01) | _BV(WGM00);  // Fast PWM on OC0A (D6) and OC0B (D5)
    TCCR0B = _BV(CS01);                                             // Clock / 8
    TIMSK0 = _BV(TOIE0);
    sei();
    for (uint16_t position = 0;; position = (position + 1u) % 512u) {
        red64 = (uint8_t)(wave(position, 0) >> 2);
        OCR0B = wave(position, 171);  // Green
        OCR0A = wave(position, 341);  // Blue
        _delay_ms(FADE_STEP_MS);
    }
}
