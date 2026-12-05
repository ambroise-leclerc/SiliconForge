// A value scrolled by a rotary encoder and shown on an LCD1602 (circuits/encoder-menu.json), the subject of
// scenarios/encoder-menu.json. The encoder: a A0 (PC0), b A1 (PC1), sw1 A2 (PC2), common and sw2 to the ground, the pull-ups
// of the chip. The compare-match interrupt of Timer0 reads the contacts every 250 us (the external and pin-change
// interrupts of the chip are not emulated) and follows the quadrature: a detent counts once its four transitions are done,
// so that a bounce, which goes back and forth between two states, adds nothing. A press of the knob brings the value back
// to 0. Each new value is written on the LCD (RS D8, R/W D9, E D10, D4-D7 on D4-D7) and on the serial port at 9600 baud.
#include <avr/interrupt.h>
#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

#define BAUD 9600
#include <util/setbaud.h>

#define RS   PB0
#define RW   PB1
#define E    PB2
#define BUS  0xF0u  // PD4-PD7

static void pulse(void) {
    PORTB |= _BV(E);
    _delay_us(1);  // PW_EH: at least 230 ns
    PORTB &= ~_BV(E);
    _delay_us(1);
}

static void writeNibble(uint8_t high) {
    PORTD = (uint8_t)((PORTD & ~BUS) | (high & BUS));
    pulse();
}

static uint8_t readNibble(void) {
    PORTB |= _BV(E);
    _delay_us(1);  // t_DDR: the module drives the bus at most 360 ns after E rises
    const uint8_t value = PIND & BUS;
    PORTB &= ~_BV(E);
    _delay_us(1);
    return value;
}

/// Waits for the busy flag to clear: R/W high, D4-D7 as inputs, two pulses per read of the flag and the address counter.
static void waitReady(void) {
    DDRD &= ~BUS;
    PORTD &= ~BUS;  // No pull-ups: the module drives the bus
    PORTB &= ~_BV(RS);
    PORTB |= _BV(RW);
    uint8_t high;
    do {
        high = readNibble();
        (void)readNibble();
    } while (high & 0x80u);
    PORTB &= ~_BV(RW);
    DDRD |= BUS;
}

static void send(uint8_t value, uint8_t data) {
    waitReady();
    if (data)
        PORTB |= _BV(RS);
    else
        PORTB &= ~_BV(RS);
    writeNibble(value);
    writeNibble((uint8_t)(value << 4));
}

static void command(uint8_t value) {
    send(value, 0);
}

static void print(const char* text) {
    while (*text)
        send((uint8_t)*text++, 1);
}

static volatile int16_t value;

ISR(TIMER0_COMPA_vect) {
    static uint8_t previous;      // Bit 1: a closed, bit 0: b closed
    static int8_t  quarter, push;  // `push` counts the samples the button has been held
    const uint8_t  pins = PINC;
    const uint8_t  now  = (uint8_t)((!(pins & _BV(PINC0)) << 1) | !(pins & _BV(PINC1)));
    // Forwards: 00, 10, 11, 01. Each entry is the quarter of a detent made from `previous` (row) to `now` (column).
    static const int8_t moves[4][4] = {{0, -1, 1, 0}, {1, 0, 0, -1}, {-1, 0, 0, 1}, {0, 1, -1, 0}};
    quarter += moves[previous][now];
    previous = now;
    if (now == 0) {  // At rest on a detent
        if (quarter >= 3)
            ++value;
        else if (quarter <= -3)
            --value;
        quarter = 0;
    }
    if (pins & _BV(PINC2))
        push = 0;
    else if (push < 40 && ++push == 40)  // Held 10 ms
        value = 0;
}

static void put(char c) {
    loop_until_bit_is_set(UCSR0A, UDRE0);
    UDR0 = c;
}

static void show(int16_t number) {
    char     text[7];
    uint8_t  length   = 0;
    uint16_t rest     = (uint16_t)(number < 0 ? -number : number);
    do {
        text[length++] = (char)('0' + rest % 10);
        rest /= 10;
    } while (rest);
    if (number < 0)
        text[length++] = '-';
    for (const char* word = "value "; *word; ++word)
        put(*word);
    command(0xC0);  // Second row
    for (uint8_t i = 0; i < 6; ++i) {  // Six columns, so that a shorter number erases a longer one
        const char c = i < length ? text[length - 1 - i] : ' ';
        send((uint8_t)c, 1);
        if (i < length)
            put(c);
    }
    put('\r');
    put('\n');
}

int main(void) {
    UBRR0  = UBRR_VALUE;
    UCSR0A = USE_2X ? _BV(U2X0) : 0;
    UCSR0B = _BV(TXEN0);
    DDRB   = _BV(RS) | _BV(RW) | _BV(E);
    DDRD   = BUS;
    PORTC  = _BV(PORTC0) | _BV(PORTC1) | _BV(PORTC2);  // Pull-ups of the encoder
    _delay_ms(50);  // Initialisation by instruction (HD44780U datasheet, figure 24)
    writeNibble(0x30);
    _delay_ms(5);
    writeNibble(0x30);
    _delay_us(150);
    writeNibble(0x30);
    _delay_us(50);
    writeNibble(0x20);
    command(0x28);
    command(0x08);
    command(0x01);
    command(0x06);
    command(0x80);
    print("Turn the knob");
    command(0x0C);
    OCR0A  = 62;                     // 16 MHz / 64 / 63: about 4 kHz
    TCCR0A = _BV(WGM01);             // CTC
    TCCR0B = _BV(CS01) | _BV(CS00);  // Clock / 64
    TIMSK0 = _BV(OCIE0A);
    int16_t shown = 0;
    show(shown);
    sei();
    for (;;) {
        cli();
        const int16_t latest = value;
        sei();
        if (latest != shown) {
            shown = latest;
            show(shown);
        }
    }
}
