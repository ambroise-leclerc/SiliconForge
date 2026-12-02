// A servo whose angle follows a potentiometer (circuits/servo-sweep.json), the subject of scenarios/servo-sweep.json: A0 is
// read by the ADC and D9 carries a pulse of 1000 to 2000 us every 20 ms (45 to 135 degrees). The pulse is timed by cycle
// counted loops: _delay_loop_2 takes four cycles per count, 0.25 us at 16 MHz.
#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

static uint16_t readPot(void) {
    ADMUX  = _BV(REFS0);  // AVcc reference, channel A0
    ADCSRA = _BV(ADEN) | _BV(ADPS2) | _BV(ADPS1) | _BV(ADPS0) | _BV(ADSC);
    loop_until_bit_is_clear(ADCSRA, ADSC);
    return ADC;
}

int main(void) {
    DDRB |= _BV(DDB1);  // D9
    for (;;) {
        // The count is computed and stored before the pin rises (a volatile keeps the compiler from doing the division after it).
        volatile uint16_t ticks = (uint16_t)((1000u + (uint32_t)readPot() * 1000u / 1023u) * 4u);
        PORTB |= _BV(PORTB1);
        _delay_loop_2(ticks);
        PORTB &= (uint8_t)~_BV(PORTB1);
        _delay_ms(18);  // About 19 ms of period: inside the 5 to 30 ms a servo accepts
    }
}
