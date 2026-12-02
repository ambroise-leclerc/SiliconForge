// Toggles the LED "L" of an Arduino Mega 2560 style board (D13 = PB7) every 500 ms (1 Hz) with busy-wait delays (#130).
#include <avr/io.h>
#include <util/delay.h>

int main(void) {
    DDRB |= _BV(DDB7);
    for (;;) {
        PINB = _BV(PINB7);  // Writing a one to PINx toggles PORTx
        _delay_ms(500);
    }
}
