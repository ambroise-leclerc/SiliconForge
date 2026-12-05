// A rainbow on eight WS2812B LEDs (circuits/ws2812-rainbow.json), the subject of scenarios/ws2812-rainbow.json: the bits
// are timed by counted cycles on D6, a zero high for 6 cycles (0.375 us), a one for 14 (0.875 us) at 16 MHz, and the
// colours go round by one step every 50 ms. The order on the wire is green, red, blue. Built with WHITE (ws2812_white),
// every LED stays at full white: what the supply of the strip has to give.
#include <avr/io.h>
#include <stdint.h>
#include <util/delay.h>

#define LEDS 8
#define DIN  PORTD6

// Sends the eight bits of `value`, most significant first, with interrupts masked by construction (none are enabled).
static void sendByte(uint8_t value) {
    for (uint8_t i = 0; i < 8; ++i) {
        __asm__ volatile(
            "sbi %[port], %[bit]\n\t"
            "nop\n\tnop\n\tnop\n\t"
            "sbrs %[value], 7\n\t"
            "cbi %[port], %[bit]\n\t"   // A zero ends its pulse here
            "nop\n\tnop\n\tnop\n\tnop\n\tnop\n\tnop\n\t"
            "sbrc %[value], 7\n\t"
            "cbi %[port], %[bit]\n\t"   // A one ends its pulse here
            "lsl %[value]\n\t"
            : [value] "+r"(value)
            : [port] "I"(_SFR_IO_ADDR(PORTD)), [bit] "I"(DIN));
    }
}

static void sendPixel(uint8_t red, uint8_t green, uint8_t blue) {
    sendByte(green);
    sendByte(red);
    sendByte(blue);
}

// A colour of the wheel at `position` (0 to 191), at a modest brightness (peak 48 of 255).
static void wheel(uint8_t position, uint8_t* red, uint8_t* green, uint8_t* blue) {
    const uint8_t third = position / 64u, step = (uint8_t)((position % 64u) * 48u / 63u);
    switch (third) {
    case 0:  *red = (uint8_t)(48u - step); *green = step;                *blue = 0; break;
    case 1:  *red = 0;                     *green = (uint8_t)(48u - step); *blue = step; break;
    default: *red = step;                  *green = 0;                *blue = (uint8_t)(48u - step); break;
    }
}

int main(void) {
    DDRD |= _BV(DDD6);
#ifdef WHITE
    DDRD |= _BV(DDD7);  // High: a test powers a strip from this pin, to see it overloaded
    PORTD |= _BV(PORTD7);
#endif
    for (uint8_t offset = 0;; offset = (uint8_t)((offset + 4u) % 192u)) {
        for (uint8_t led = 0; led < LEDS; ++led) {
            uint8_t red, green, blue;
#ifdef WHITE
            (void)offset;
            (void)wheel;
            red = green = blue = 255;
#else
            wheel((uint8_t)((offset + led * 24u) % 192u), &red, &green, &blue);
#endif
            sendPixel(red, green, blue);
        }
        _delay_us(80);  // Latch: more than 50 us low
        _delay_ms(50);
    }
}
