// ATtiny424 acceptance firmware (#98), at the reset clock of 3.33 MHz (20 MHz / 6). The TCA0 overflow interrupt toggles
// PA7 through PORTA.OUTTGL every millisecond (a 500 Hz square wave) and clears its flag, as AVRxt interrupts require.
// USART0 sends on PB2 (TXD) at 115200 bauds: "ATtiny424 ready", then "TCA0 <n>" every 100 overflows.
#include <avr/interrupt.h>
#include <avr/io.h>
#include <stdint.h>

#define BAUD_RATE 115200UL

static volatile uint16_t overflows;

ISR(TCA0_OVF_vect) {
    PORTA.OUTTGL = PIN7_bm;
    ++overflows;
    TCA0.SINGLE.INTFLAGS = TCA_SINGLE_OVF_bm;
}

static void put(char c) {
    while (!(USART0.STATUS & USART_DREIF_bm)) {}
    USART0.TXDATAL = (uint8_t)c;
}

static void print(const char* text) {
    while (*text)
        put(*text++);
}

static void printNumber(uint16_t value) {
    char digits[6];
    uint8_t count = 0;
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (count)
        put(digits[--count]);
}

int main(void) {
    PORTA.DIRSET = PIN7_bm;
    PORTB.DIRSET = PIN2_bm;  // TXD of USART0: the transmitter overrides the level, not the direction.
    USART0.BAUD  = (uint16_t)((64UL * F_CPU + 8UL * BAUD_RATE) / (16UL * BAUD_RATE));
    USART0.CTRLB = USART_TXEN_bm;

    TCA0.SINGLE.PER     = (uint16_t)(F_CPU / 1000UL - 1);  // One millisecond at the peripheral clock.
    TCA0.SINGLE.INTCTRL = TCA_SINGLE_OVF_bm;
    TCA0.SINGLE.CTRLA   = TCA_SINGLE_CLKSEL_DIV1_gc | TCA_SINGLE_ENABLE_bm;
    sei();

    print("ATtiny424 ready\r\n");
    uint16_t reported = 0;
    for (;;) {
        cli();
        const uint16_t now = overflows;
        sei();
        if ((uint16_t)(now - reported) >= 100) {
            reported += 100;
            print("TCA0 ");
            printNumber(reported);
            print("\r\n");
        }
    }
}
