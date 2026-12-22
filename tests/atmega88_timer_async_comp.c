/*
	atmega88_timer_async_comp.c

	Timer 2 on the simulated 32768 Hz crystal (AS2) in CTC mode with
	OCR2A = 64: one period is 126953.125 CPU cycles at 8 MHz, so simavr
	stretches every eighth period by one cycle. OCR2B = 0 puts OCF2B one
	crystal tick (~1953 cycles) after each OCF2A. The main loop polls the
	flags with interrupts off, mostly in single-cycle NOPs, and clears
	OCF2B once it has been raised: it must not be seen together with the
	OCF2A that starts the period.

	This file is part of simavr.

	simavr is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	simavr is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with simavr.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/sleep.h>
#include <stdio.h>

#include "avr_mcu_section.h"
AVR_MCU(F_CPU, "atmega88");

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

int main(void)
{
	uint8_t periods = 0, early = 0;

	stdout = &mystdout;
	cli();

	ASSR |= (1 << AS2);
	TCCR2A = (1 << WGM21);			// CTC, TOP = OCR2A
	OCR2A = 64;
	OCR2B = 0;
	TIFR2 = (1 << OCF2A) | (1 << OCF2B);
	TCCR2B = (2 << CS20);			// clk/8

	while (periods < 64) {
		uint8_t f = TIFR2 & ((1 << OCF2A) | (1 << OCF2B));
		TIFR2 = f;
		if (f & (1 << OCF2A)) {
			periods++;
			if (f & (1 << OCF2B))
				early++;
		}
		__asm__ __volatile__(
			"nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n"
			"nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n"
			"nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n"
			"nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n");
	}

	printf("periods %d early %d\n", periods, early);
	cli();
	sleep_cpu();
}
