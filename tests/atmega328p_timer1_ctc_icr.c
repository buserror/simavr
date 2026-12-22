/*
	atmega328p_timer1_ctc_icr.c

	Timer1 in CTC with ICR1 as TOP (WGM 12): the counter clears at ICR1,
	reaching TOP sets ICF1 rather than TOV1, OCR1B matches within the period,
	and a new ICR1 written while it runs changes the period.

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

#include "avr_mcu_section.h"
AVR_MCU(F_CPU, "atmega328p");

static volatile uint8_t tops;
static volatile uint8_t matches;
static volatile uint8_t overflows;

ISR(TIMER1_CAPT_vect)
{
	++tops;
}

ISR(TIMER1_COMPB_vect)
{
	++matches;
}

ISR(TIMER1_OVF_vect)
{
	++overflows;
}

int main(void)
{
	// 1000 cycles a period, OCR1B in the middle of it
	ICR1 = 999;
	OCR1B = 500;
	TCCR1A = 0;
	TIMSK1 = (1 << ICIE1) | (1 << OCIE1B) | (1 << TOIE1);
	TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);
	sei();

	while (tops < 10)
		;

	// 2000 cycles a period, written while the counter runs
	ICR1 = 1999;
	tops = 0;
	while (tops < 10)
		;
	cli();

	// The counter never passed TOP, so TOV1 never came
	if (matches == 20 && overflows == 0 && TCNT1 <= 1999)
		sleep_mode();	// with interrupts off: the test ends here

	// Time out on a wrong count
	for (;;)
		;
}
