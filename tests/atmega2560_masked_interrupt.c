/*
	atmega2560_masked_interrupt.c

	Test for interrupt flags that are raised while their interrupt is
	masked.  On the chip the flag stays set and the interrupt runs as
	soon as it is enabled (datasheet, "Reset and Interrupt Handling").
 */

#include <stdio.h>
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/sleep.h>

#include "avr_mcu_section.h"
AVR_MCU(F_CPU, "atmega2560");

static int uart_putchar(char c, FILE *stream)
{
	if (c == '\n')
		uart_putchar('\r', stream);
	loop_until_bit_is_set(UCSR0A, UDRE0);
	UDR0 = c;
	return 0;
}

static FILE mystdout = FDEV_SETUP_STREAM(uart_putchar, NULL,
                                         _FDEV_SETUP_WRITE);

volatile uint8_t timer_count, int4_count;

ISR(TIMER0_COMPA_vect)
{
	++timer_count;
	TIMSK0 = 0;				// one interrupt per test step
}

ISR(INT4_vect)
{
	++int4_count;
}

int main()
{
	stdout = &mystdout;
	sei();

	/* 1: timer compare flag raised while OCIE0A is off. */

	TCCR0A = (1 << WGM01);			// CTC
	OCR0A = 0x20;
	TCCR0B = (1 << CS00);			// clk/1
	while (!(TIFR0 & (1 << OCF0A)))
		;
	TCCR0B = 0;				// stop, no new match
	putchar(timer_count ? 'x' : '-');	// masked: must not run
	TIMSK0 = (1 << OCIE0A);			// flag set: runs now
	__asm__ __volatile__ ("nop");
	putchar(timer_count == 1 ? 'T' : 'x');
	putchar(TIFR0 & (1 << OCF0A) ? 'x' : '-'); // cleared by the call

	/* 2: same, but the interrupt was enabled when the flag came up
	 *    and masked again while I was clear.
	 */

	TIFR0 = (1 << OCF0A);
	TCNT0 = 0;
	cli();
	TIMSK0 = (1 << OCIE0A);
	TCCR0B = (1 << CS00);
	while (!(TIFR0 & (1 << OCF0A)))
		;
	TCCR0B = 0;
	TIMSK0 = 0;
	sei();
	__asm__ __volatile__ ("nop");
	putchar(timer_count == 1 ? '-' : 'x');	// masked: must not run
	TIMSK0 = (1 << OCIE0A);
	__asm__ __volatile__ ("nop");
	putchar(timer_count == 2 ? 'T' : 'x');

	/* 3: INT4 edge while INT4 is masked in EIMSK. */

	EICRB = (1 << ISC41) | (1 << ISC40);	// rising edge
	EIFR = (1 << INTF4);
	DDRE = (1 << PE4);
	PORTE = (1 << PE4);			// rising edge, masked
	__asm__ __volatile__ ("nop");
	putchar(int4_count ? 'x' : '-');
	putchar(EIFR & (1 << INTF4) ? 'F' : 'x'); // flag kept
	EIMSK = (1 << INT4);			// runs now
	__asm__ __volatile__ ("nop");
	putchar(int4_count == 1 ? 'I' : 'x');
	putchar(EIFR & (1 << INTF4) ? 'x' : '-');

	/* 4: a flag cleared by software while masked must not run. */

	EIMSK = 0;
	PORTE = 0;
	PORTE = (1 << PE4);			// edge, masked
	EIFR = (1 << INTF4);			// cleared: forget it
	EIMSK = (1 << INT4);
	__asm__ __volatile__ ("nop");
	putchar(int4_count == 1 ? '-' : 'x');

	putchar('\n');
	cli();
	sleep_mode();				// ends the simulation
	return 0;
}
