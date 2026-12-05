// A PWM turned into a voltage (circuits/pwm-dac.json), the subject of scenarios/pwm-dac.json: Timer0 gives a Fast PWM on
// D6, an RC filter (10 kohm, 10 uF) smooths it, the ADC reads it on A0. The duty cycle goes 10, 50, 90 %, a second each, and
// each is reported once settled as "D=10 A=0104" (the ADC count) on the serial port at 9600 baud.
#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

#define BAUD 9600
#include <util/setbaud.h>

static void put(char c) {
    loop_until_bit_is_set(UCSR0A, UDRE0);
    UDR0 = c;
}

static void number(uint16_t value, uint16_t scale) {
    for (; scale; scale /= 10)
        put((char)('0' + value / scale % 10));
}

static uint16_t readA0(void) {
    ADCSRA |= _BV(ADSC);
    loop_until_bit_is_clear(ADCSRA, ADSC);
    return ADC;
}

int main(void) {
    UBRR0  = UBRR_VALUE;
    UCSR0A = USE_2X ? _BV(U2X0) : 0;
    UCSR0B = _BV(TXEN0);
    ADMUX  = _BV(REFS0);                                        // AVcc, channel 0
    ADCSRA = _BV(ADEN) | _BV(ADPS2) | _BV(ADPS1) | _BV(ADPS0);  // Clock / 128
    DDRD |= _BV(DDD6);
    TCCR0A = _BV(COM0A1) | _BV(WGM01) | _BV(WGM00);  // Fast PWM, non-inverting
    TCCR0B = _BV(CS01);                              // Clock / 8: 7.8 kHz

    static const uint8_t percent[] = {10, 50, 90};
    static const uint8_t compare[] = {25, 127, 229};  // (OCR0A + 1) / 256
    for (uint8_t step = 0;; step = (uint8_t)((step + 1) % 3)) {
        OCR0A = compare[step];
        _delay_ms(900);  // Nine time constants of the filter
        const uint16_t value = readA0();
        put('D');
        put('=');
        number(percent[step], 10);
        put(' ');
        put('A');
        put('=');
        number(value, 1000);
        put('\r');
        put('\n');
        _delay_ms(100);
    }
}
