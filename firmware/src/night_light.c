// A night light (circuits/night-light.json), the subject of scenarios/night-light.json: the photoresistor and 10 kohm divide
// the supply into A0; the LED of D13 lights below 150 counts and goes out above 220, so that it does not flicker between.
#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

int main(void) {
    DDRB |= _BV(DDB5);
    ADMUX  = _BV(REFS0);                                        // AVcc, channel 0
    ADCSRA = _BV(ADEN) | _BV(ADPS2) | _BV(ADPS1) | _BV(ADPS0);  // Clock / 128
    for (;;) {
        ADCSRA |= _BV(ADSC);
        loop_until_bit_is_clear(ADCSRA, ADSC);
        const uint16_t light = ADC;
        if (light < 150)
            PORTB |= _BV(PORTB5);
        else if (light > 220)
            PORTB &= (uint8_t)~_BV(PORTB5);
        _delay_ms(10);
    }
}
