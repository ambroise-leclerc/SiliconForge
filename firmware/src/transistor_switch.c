// A pin that switches a load too big for it (circuits/transistor-switch.json), the subject of
// scenarios/transistor-switch.json: D5 drives the base of an NPN transistor, 500 ms on, 500 ms off.
#include <avr/io.h>
#include <util/delay.h>

int main(void) {
    DDRD |= _BV(DDD5);
    for (;;) {
        PORTD |= _BV(PORTD5);
        _delay_ms(500);
        PORTD &= (uint8_t)~_BV(PORTD5);
        _delay_ms(500);
    }
}
