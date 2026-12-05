// What a firmware reads of a mechanical contact and of an analog sensor, for the tests of the inputs. The contact is on D2
// with the pull-up of the chip: its falling edges are counted twice, as they come (no debounce) and only once the pin has
// held low for 10 ms. 50 ms after the last edge, both counts are sent on the serial port at 9600 baud: "edges 3 1". Every
// 100 ms without an edge, A0 is converted and sent: "adc 512".
#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

#define BAUD 9600
#include <util/setbaud.h>

static void put(char c) {
    loop_until_bit_is_set(UCSR0A, UDRE0);
    UDR0 = c;
}

static void number(uint16_t value) {
    char    text[5];
    uint8_t length = 0;
    do {
        text[length++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    put(' ');
    while (length)
        put(text[--length]);
}

static void line(const char* word) {
    while (*word)
        put(*word++);
}

int main(void) {
    UBRR0  = UBRR_VALUE;
    UCSR0A = USE_2X ? _BV(U2X0) : 0;
    UCSR0B = _BV(TXEN0);
    PORTD  = _BV(PORTD2);
    ADMUX  = _BV(REFS0);                                        // AVcc, channel 0
    ADCSRA = _BV(ADEN) | _BV(ADPS2) | _BV(ADPS1) | _BV(ADPS0);  // Clock / 128
    _delay_us(10);
    uint8_t  low = 0, down = 0, raw = 0, debounced = 0, pending = 0;
    uint16_t held = 0, quiet = 0, idle = 0;  // In samples of 20 us
    for (;;) {
        const uint8_t now = !(PIND & _BV(PIND2));
        if (now != low) {
            low = now;
            if (now)
                ++raw;
            held = quiet = idle = 0;
            pending             = 1;
        }
        if (held < 500 && ++held == 500 && low != down) {  // 10 ms
            down = low;
            if (down)
                ++debounced;
        }
        if (pending && ++quiet == 2500) {  // 50 ms after the last edge
            pending = 0;
            line("edges");
            number(raw);
            number(debounced);
            line("\r\n");
        }
        if (++idle == 5000) {  // 100 ms
            idle = 0;
            ADCSRA |= _BV(ADSC);
            loop_until_bit_is_clear(ADCSRA, ADSC);
            line("adc");
            number(ADC);
            line("\r\n");
        }
        _delay_us(20);
    }
}
