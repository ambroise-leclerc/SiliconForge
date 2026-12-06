// A code lock (circuits/keypad-lock.json), the subject of scenarios/keypad-lock.json: the rows of a 4x4 keypad on D4-D7, its
// columns on D8-D11 with the pull-ups of the chip, the LED of D13. A row at a time is driven low, the others left floating
// so that two keys never join two outputs. A key counts once read twice 10 ms apart. The code is 1234: the fourth key
// lights the LED when the four are right and says "open" on the serial port at 9600 baud, else "wrong"; * starts again and
// puts the LED out.
#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

#define BAUD 9600
#include <util/setbaud.h>

static const char layout[4][4] = {{'1', '2', '3', 'A'}, {'4', '5', '6', 'B'}, {'7', '8', '9', 'C'}, {'*', '0', '#', 'D'}};

static char scan(void) {
    for (uint8_t row = 0; row < 4; ++row) {
        DDRD = (uint8_t)((DDRD & 0x0F) | (0x10u << row));  // Low: its PORTD bit is 0
        _delay_us(5);
        const uint8_t columns = (uint8_t)(~PINB & 0x0F);
        DDRD &= 0x0F;
        for (uint8_t column = 0; column < 4; ++column)
            if (columns & (1u << column))
                return layout[row][column];
    }
    return 0;
}

static void say(const char* text) {
    while (*text) {
        loop_until_bit_is_set(UCSR0A, UDRE0);
        UDR0 = *text++;
    }
}

int main(void) {
    UBRR0  = UBRR_VALUE;
    UCSR0A = USE_2X ? _BV(U2X0) : 0;
    UCSR0B = _BV(TXEN0);
    DDRB  = _BV(DDB5);
    PORTB = 0x0F;  // Pull-ups of the columns
    char    previous = 0, held = 0;
    uint8_t count = 0, wrong = 0;
    for (;;) {
        const char key = scan();
        if (key == previous && key != held) {  // Stable over 10 ms
            held = key;
            if (key == '*') {
                count = wrong = 0;
                PORTB &= (uint8_t)~_BV(PORTB5);
            } else if (key) {
                wrong |= key != "1234"[count];
                if (++count == 4) {
                    if (wrong)
                        PORTB &= (uint8_t)~_BV(PORTB5);
                    else
                        PORTB |= _BV(PORTB5);
                    say(wrong ? "wrong\r\n" : "open\r\n");
                    count = wrong = 0;
                }
            }
        }
        previous = key;
        _delay_ms(10);
    }
}
