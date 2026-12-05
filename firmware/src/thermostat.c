// A thermostat (circuits/thermostat.json), the subject of scenarios/thermostat.json: a DS18B20 on D4 (1-Wire, 4.7 kohm
// pull-up) is read every second; the relay module on D5 (active low) heats below 23.5 degrees and stops above 24.5; the
// temperature goes to the serial port as "T=24.3125" lines at 9600 baud, the sixteenths of the scratchpad in full, "T=ERR" when the sensor does not answer or the CRC fails.
#include <avr/io.h>
#include <stdint.h>
#include <util/crc16.h>
#include <util/delay.h>

#define BAUD 9600
#include <util/setbaud.h>

#define DQ    PORTD4
#define RELAY PORTD5

static void uartPut(char c) {
    loop_until_bit_is_set(UCSR0A, UDRE0);
    UDR0 = c;
}
static void uartPuts(const char* text) {
    while (*text)
        uartPut(*text++);
}

static void low(void) {
    DDRD |= _BV(DQ);  // PORTD bit is 0: pull the line low
}
static void release(void) {
    DDRD &= (uint8_t)~_BV(DQ);
}

static uint8_t reset(void) {
    low();
    _delay_us(480);
    release();
    _delay_us(70);
    const uint8_t present = !(PIND & _BV(DQ));
    _delay_us(410);
    return present;
}

static void writeBit(uint8_t bit) {
    low();
    if (bit) {
        _delay_us(6);
        release();
        _delay_us(64);
    } else {
        _delay_us(60);
        release();
        _delay_us(10);
    }
}
static uint8_t readBit(void) {
    low();
    _delay_us(6);
    release();
    _delay_us(9);
    const uint8_t bit = (PIND & _BV(DQ)) ? 1 : 0;
    _delay_us(55);
    return bit;
}
static void writeByte(uint8_t value) {
    for (uint8_t i = 0; i < 8; ++i, value >>= 1)
        writeBit(value & 1u);
}
static uint8_t readByte(void) {
    uint8_t value = 0;
    for (uint8_t i = 0; i < 8; ++i)
        value |= (uint8_t)(readBit() << i);
    return value;
}

// The temperature in sixteenths of a degree, or INT16_MIN when the sensor is silent or the scratchpad is corrupt.
static int16_t measure(void) {
    if (!reset())
        return INT16_MIN;
    writeByte(0xCC);  // Skip ROM
    writeByte(0x44);  // Convert T
    _delay_ms(750);  // The conversion at 12 bits: waited out, the bus left quiet (polling its busy bit would also work)
    if (!reset())
        return INT16_MIN;
    writeByte(0xCC);
    writeByte(0xBE);  // Read scratchpad
    uint8_t data[9], crc = 0;
    for (uint8_t i = 0; i < 9; ++i) {
        data[i] = readByte();
        if (i < 8)
            crc = _crc_ibutton_update(crc, data[i]);
    }
    if (crc != data[8])
        return INT16_MIN;
    return (int16_t)((uint16_t)data[1] << 8 | data[0]);
}

static void print(int16_t sixteenths) {
    uartPuts("T=");
    if (sixteenths < 0) {
        uartPut('-');
        sixteenths = (int16_t)-sixteenths;
    }
    char           digits[6];
    uint8_t        count = 0;
    uint16_t       whole = (uint16_t)sixteenths / 16u;
    do {
        digits[count++] = (char)('0' + whole % 10u);
        whole /= 10u;
    } while (whole);
    while (count)
        uartPut(digits[--count]);
    uartPut('.');
    uint16_t fraction = (uint16_t)(((uint16_t)sixteenths % 16u) * 625u);  // Ten-thousandths of a degree
    for (uint16_t unit = 1000; unit; unit /= 10u) {
        uartPut((char)('0' + fraction / unit));
        fraction %= unit;
    }
    uartPuts("\r\n");
}

int main(void) {
    UBRR0H = UBRRH_VALUE;
    UBRR0L = UBRRL_VALUE;
    UCSR0B = _BV(TXEN0);
    PORTD |= _BV(RELAY);  // Active low: released
    DDRD |= _BV(RELAY);
    uartPuts("thermostat\r\n");
    for (;;) {
        const int16_t t = measure();
        if (t == INT16_MIN) {
            uartPuts("T=ERR\r\n");
        } else {
            print(t);
            if (t < 16 * 23 + 8)       // Below 23.5 degrees: heat
                PORTD &= (uint8_t)~_BV(RELAY);
            else if (t > 16 * 24 + 8)  // Above 24.5: stop
                PORTD |= _BV(RELAY);
        }
        _delay_ms(250);  // With the conversion, about one reading per second
    }
}
