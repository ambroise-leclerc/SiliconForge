// A thermometer (circuits/lm75-demo.json), the subject of scenarios/lm75.json: an LM75 at 0x48 on the hardware TWI at
// 100 kHz (SDA A4, SCL A5, pulled up by 4.7 kohm) is read twice a second and the temperature goes to the
// serial port as "T=23.5" lines at 9600 baud, "T=ERR" when the sensor does not acknowledge. A second sensor at 0x49 (A0
// high), when there is one, gets its own "T1=" line.
#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

#define BAUD 9600
#include <util/setbaud.h>

#define ADDRESS 0x48

static void put(char c) {
    loop_until_bit_is_set(UCSR0A, UDRE0);
    UDR0 = c;
}
static void text(const char* s) {
    while (*s)
        put(*s++);
}

/// One step of the TWI: what `control` asks for, then its status.
static uint8_t twi(uint8_t control) {
    TWCR = (uint8_t)(control | _BV(TWINT) | _BV(TWEN));
    loop_until_bit_is_set(TWCR, TWINT);
    return TWSR & 0xF8;
}

static uint8_t send(uint8_t byte) {
    TWDR = byte;
    return twi(0);
}

/// The temperature register in half degrees; 0 when the sensor does not answer.
static uint8_t readTemperature(uint8_t address, int16_t* halves) {
    uint8_t ok = 0;
    twi(_BV(TWSTA));
    if (send((uint8_t)(address << 1)) == 0x18 && send(0) == 0x28) {
        twi(_BV(TWSTA));
        if (send((uint8_t)(address << 1 | 1)) == 0x40) {
            twi(_BV(TWEA));
            const uint8_t high = TWDR;
            twi(0);
            const uint8_t low = TWDR;
            *halves           = (int16_t)((int16_t)(high << 8 | low) >> 7);  // Nine bits, 0.5 degree each
            ok                = 1;
        }
    }
    TWCR = _BV(TWINT) | _BV(TWSTO) | _BV(TWEN);
    loop_until_bit_is_clear(TWCR, TWSTO);
    return ok;
}

static void print(int16_t halves) {
    if (halves < 0) {
        put('-');
        halves = (int16_t)-halves;
    }
    const int16_t whole = halves / 2;
    if (whole >= 100)
        put((char)('0' + whole / 100));
    if (whole >= 10)
        put((char)('0' + whole / 10 % 10));
    put((char)('0' + whole % 10));
    put('.');
    put((halves & 1) ? '5' : '0');
    text("\r\n");
}

int main(void) {
    UBRR0  = UBRR_VALUE;
    UCSR0A = USE_2X ? _BV(U2X0) : 0;
    UCSR0B = _BV(TXEN0);
    TWBR = 72;                           // 100 kHz
    for (;;) {
        int16_t halves;
        text("T=");
        if (!readTemperature(ADDRESS, &halves))
            text("ERR\r\n");
        else
            print(halves);
        if (readTemperature(ADDRESS + 1, &halves)) {
            text("T1=");
            print(halves);
        }
        _delay_ms(500);
    }
}
