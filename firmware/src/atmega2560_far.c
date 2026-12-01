// ATmega2560 acceptance firmware (#98), at 16 MHz. farChecksum() is linked at 0x30000, beyond the first 128 KiB of Flash
// (Makefile: --section-start=.fartext=0x30000): CALL and RET carry a three-byte return address there, and so do the
// Timer0 overflow interrupts that occur while it runs (RETI). The interrupt toggles PE4 (pin 6, D2 of the Arduino Mega)
// every 1.024 ms and counts the overflows that interrupted the far routine.
// USART0 (TXD0, PE1) reports the far call, USART1 (TXD1, PD3) the interrupts, both at 115200 bauds.
#include <avr/interrupt.h>
#include <avr/io.h>
#include <stdint.h>

#define BAUD_RATE 115200UL
#define UBRR_VALUE ((F_CPU + 4UL * BAUD_RATE) / (8UL * BAUD_RATE) - 1)  // Double speed (U2X).

static volatile uint8_t  inFarCode;
static volatile uint16_t farInterrupts;
static volatile uint16_t overflows;

ISR(TIMER0_OVF_vect) {
    PINE = _BV(PE4);  // Writing a one to PINE4 toggles PE4.
    ++overflows;
    if (inFarCode)
        ++farInterrupts;
}

// Long enough (about 5 ms) to be interrupted several times. noinline: a real CALL reaches it.
__attribute__((section(".fartext"), noinline)) uint16_t farChecksum(uint16_t rounds) {
    inFarCode       = 1;
    uint16_t sum    = 0;
    volatile uint16_t step = 7;
    for (uint16_t i = 0; i < rounds; ++i)
        sum = (uint16_t)(sum * 31 + step + i);
    inFarCode = 0;
    return sum;
}

static uint16_t nearChecksum(uint16_t rounds) {
    uint16_t sum = 0;
    for (uint16_t i = 0; i < rounds; ++i)
        sum = (uint16_t)(sum * 31 + 7 + i);
    return sum;
}

static void put(volatile uint8_t* status, volatile uint8_t* data, char c) {
    while (!(*status & _BV(UDRE0))) {}
    *data = (uint8_t)c;
}

static void print(volatile uint8_t* status, volatile uint8_t* data, const char* text) {
    while (*text)
        put(status, data, *text++);
}

static void printHex(volatile uint8_t* status, volatile uint8_t* data, uint32_t value, uint8_t digits) {
    while (digits--)
        put(status, data, "0123456789abcdef"[(value >> (4 * digits)) & 0x0F]);
}

#define PRINT0(text) print(&UCSR0A, &UDR0, text)
#define PRINT1(text) print(&UCSR1A, &UDR1, text)

int main(void) {
    DDRE |= _BV(PE4);
    UBRR0  = UBRR_VALUE;
    UCSR0A = _BV(U2X0);
    UCSR0B = _BV(TXEN0);
    UBRR1  = UBRR_VALUE;
    UCSR1A = _BV(U2X1);
    UCSR1B = _BV(TXEN1);

    TCCR0B = _BV(CS01) | _BV(CS00);  // clk/64: an overflow every 1.024 ms.
    TIMSK0 = _BV(TOIE0);
    sei();

    PRINT0("USART0: ATmega2560 ready\r\n");
    PRINT1("USART1: ATmega2560 ready\r\n");

    const uint16_t rounds = 4000;
    const uint16_t far    = farChecksum(rounds);
    PRINT0(far == nearChecksum(rounds) ? "USART0: far call at 0x" : "USART0: far call FAILED at 0x");
    // A function pointer would be the 16-bit address of a trampoline: the linker gives the byte address of the routine.
    uint32_t address;
    __asm__("ldi %A0, lo8(farChecksum)\n\tldi %B0, hi8(farChecksum)\n\tldi %C0, hlo8(farChecksum)\n\tldi %D0, 0" : "=d"(address));
    printHex(&UCSR0A, &UDR0, address, 5);
    PRINT0(" returned\r\n");

    cli();
    const uint16_t interrupted = farInterrupts;
    sei();
    PRINT1(interrupted ? "USART1: far code interrupted 0x" : "USART1: far code never interrupted 0x");
    printHex(&UCSR1A, &UDR1, interrupted, 4);
    PRINT1(" times\r\n");

    for (;;) {}
}
