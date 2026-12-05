// A debounced button (circuits/button-debounce.json), the subject of scenarios/button-debounce.json: the button on D2 has
// its pull-up and capacitor outside; the compare-match interrupt of Timer0 looks at the pin every millisecond (the external
// interrupts of the chip are not emulated) and counts a press once the pin has held low for 5 ms. Each press is reported as
// "count 1" on the serial port at 9600 baud, and toggles the LED of D13.
#include <avr/interrupt.h>
#include <avr/io.h>
#include <stdint.h>

#define BAUD 9600
#include <util/setbaud.h>

static volatile uint8_t presses;

ISR(TIMER0_COMPA_vect) {
    static uint8_t held, down;  // `held` counts the milliseconds the pin has disagreed with `down`
    const uint8_t  low = !(PIND & _BV(PIND2));
    if (low == down) {
        held = 0;
    } else if (++held >= 5) {  // A release must last as a press must, before the next one counts
        held = 0;
        down = low;
        if (down) {
            ++presses;
            PINB = _BV(PINB5);
        }
    }
}

static void put(char c) {
    loop_until_bit_is_set(UCSR0A, UDRE0);
    UDR0 = c;
}

int main(void) {
    UBRR0  = UBRR_VALUE;
    UCSR0A = USE_2X ? _BV(U2X0) : 0;
    UCSR0B = _BV(TXEN0);
    DDRB |= _BV(DDB5);
    OCR0A  = 249;                    // 16 MHz / 64 / 250 = 1 kHz
    TCCR0A = _BV(WGM01);             // CTC
    TCCR0B = _BV(CS01) | _BV(CS00);  // Clock / 64
    TIMSK0 = _BV(OCIE0A);
    sei();
    uint8_t reported = 0;
    for (;;) {
        if (presses != reported) {
            ++reported;
            for (const char* text = "count "; *text; ++text)
                put(*text);
            if (reported >= 100)
                put((char)('0' + reported / 100));
            if (reported >= 10)
                put((char)('0' + reported / 10 % 10));
            put((char)('0' + reported % 10));
            put('\r');
            put('\n');
        }
    }
}
