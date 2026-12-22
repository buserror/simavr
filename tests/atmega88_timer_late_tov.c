/*
	atmega88_timer_late_tov.c

	A compare match due in the first cycles of a timer period must not be
	lost when the overflow is processed after a multi-cycle instruction.

	Timer 1 runs at clk/1 in normal mode with OCR1A = 0, so OCF1A is due
	one cycle after every TOV1. The main loop polls the flags with
	interrupts off and spends most of its time in 3-cycle LPM
	instructions, so the overflow is often handled 2 cycles late.
	Every period must give one TOV1 and one OCF1A.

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
	uint8_t ovf = 0, comp = 0;

	stdout = &mystdout;
	cli();

	OCR1A = 0;
	TCCR1A = 0;
	TIFR1 = (1 << TOV1) | (1 << OCF1A);
	TCCR1B = (1 << CS10);			// clk/1, normal mode
	// the first match is due before the first overflow: drop it
	loop_until_bit_is_set(TIFR1, OCF1A);
	TIFR1 = (1 << OCF1A);

	while (ovf < 32) {
		uint8_t f = TIFR1 & ((1 << TOV1) | (1 << OCF1A));
		TIFR1 = f;
		if (f & (1 << TOV1))
			ovf++;
		if (f & (1 << OCF1A))
			comp++;
		__asm__ __volatile__(
			"lpm\n lpm\n lpm\n lpm\n lpm\n lpm\n lpm\n lpm\n"
			::: "r0");
	}
	// OCF1A of the last period is due one cycle after its TOV1
	__asm__ __volatile__("nop\n nop\n nop\n nop\n");
	if (TIFR1 & (1 << OCF1A))
		comp++;

	printf("ovf %d comp %d\n", ovf, comp);
	cli();
	sleep_cpu();
}
