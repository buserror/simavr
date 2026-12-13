/*
	test_at90s1200_core.c

	Copyright 2026 Marc Ketel <atoomnetmarc@mail1.atoomnet.net>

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

#include "tests.h"
#include "avr_acomp.h"
#include "avr_timer.h"

#define PORTB (32 + 0x18)

/* 'a' on PORTB asks for a falling comparator output */
static void
portb_write(struct avr_t * avr, avr_io_addr_t addr, uint8_t v, void * param)
{
	if (v == 'a')
		avr_raise_irq(avr_io_getirq(avr, AVR_IOCTL_ACOMP_GETIRQ, ACOMP_IRQ_AIN1), 2200);
}

/*
 * Markers of at90s1200_core.S: the stack ("321L"), the 8-bit Z pointer
 * ("Zz"), the wrap above the I/O space ("X"), EEPROM ("E"), timer0 ("T"),
 * its prescaler ("PPPP") and T0 pin ("32"), INT0 on a falling edge ("fI") and on
 * a low level ("II"), an interrupt on a full stack ("I321L"), the analog
 * comparator ("aA") and the watchdog ("DR").
 */
int
main(int argc, char ** argv)
{
	tests_init(argc, argv);

	avr_t * avr = tests_init_avr("at90s1200_core.axf");
	uint8_t virtual_clock = 0; // T0 follows the PD4 pin
	avr_ioctl(avr, AVR_IOCTL_TIMER_SET_VIRTCLK('0'), &virtual_clock);
	avr_raise_irq(avr_io_getirq(avr, AVR_IOCTL_ACOMP_GETIRQ, ACOMP_IRQ_AIN0), 2000);
	avr_raise_irq(avr_io_getirq(avr, AVR_IOCTL_ACOMP_GETIRQ, ACOMP_IRQ_AIN1), 1800);
	avr_register_io_write(avr, PORTB, portb_write, 0);
	tests_assert_register_receive_avr(avr, 1000000, "321LZzXETPPPP32fIIII321LaADR", PORTB);
	tests_success();
	return 0;
}
