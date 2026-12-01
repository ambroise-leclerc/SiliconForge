// A melody on a passive buzzer (circuits/buzzer-melody.json), the subject of scenarios/buzzer-melody.json: the compare-match
// interrupt of Timer0 (CTC, clock / 256) toggles D9 every `half` ticks of 16 us, so that the pin carries a square wave of
// 62500 / (2 * half) Hz: A4 (440 Hz), C5, E5, A5, then a silence.
#include <avr/interrupt.h>
#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

#ifndef NOTE_MS
#define NOTE_MS 300
#endif

ISR(TIMER0_COMPA_vect) {
    PINB = _BV(PINB1);  // Writing a one to PINx toggles the pin
}

static void tone(uint8_t half) {
    OCR0A  = (uint8_t)(half - 1u);
    TCNT0  = 0;
    TCCR0A = _BV(WGM01);              // CTC
    TCCR0B = _BV(CS02);               // Clock / 256
    TIMSK0 = _BV(OCIE0A);
}

static void silence(void) {
    TIMSK0 = 0;
    TCCR0B = 0;
    PORTB &= (uint8_t)~_BV(PORTB1);
}

int main(void) {
    DDRB |= _BV(DDB1);  // D9
    sei();
    for (;;) {
        tone(71);  // 440.1 Hz
        _delay_ms(NOTE_MS);
        tone(60);  // 520.8 Hz, C5
        _delay_ms(NOTE_MS);
        tone(47);  // 664.9 Hz, E5
        _delay_ms(NOTE_MS);
        tone(36);  // 868.1 Hz, A5
        _delay_ms(NOTE_MS);
        silence();
        _delay_ms(2 * NOTE_MS);
    }
}
