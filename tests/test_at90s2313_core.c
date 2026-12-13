/*
	test_at90s2313_core.c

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
#include "avr_uart.h"

/* 'a' asks for a falling comparator output, 'r' for the bytes "ok" */
static void
uart_output(struct avr_irq_t * irq, uint32_t value, void * param)
{
	avr_t * avr = param;

	if (value == 'a')
		avr_raise_irq(avr_io_getirq(avr, AVR_IOCTL_ACOMP_GETIRQ, ACOMP_IRQ_AIN1), 2200);
	if (value == 'r') {
		avr_irq_t * input = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_INPUT);
		avr_raise_irq(input, 'o');
		avr_raise_irq(input, 'k');
	}
}

/*
 * Markers of at90s2313_core.c: USR after reset ("U"), the bit time of
 * CHR9 ("89C"), reception ("rok"), timer1 overflow ("O"), CTC1 ("c"), OC1
 * ("T"), PWM ("PP"), input capture on ICP ("I") and on the comparator
 * ("aA"), T1 ("1"), timer0 ("0"), INT0 and INT1 ("FE"), EEPROM ("M"), the
 * watchdog control ("wetod") and the watchdog reset ("R").
 */
int
main(int argc, char ** argv)
{
	tests_init(argc, argv);

	avr_t * avr = tests_init_avr("at90s2313_core.axf");
	uint8_t virtual_clock = 0; // T1 follows the PD5 pin
	avr_ioctl(avr, AVR_IOCTL_TIMER_SET_VIRTCLK('1'), &virtual_clock);
	avr_raise_irq(avr_io_getirq(avr, AVR_IOCTL_ACOMP_GETIRQ, ACOMP_IRQ_AIN0), 2000);
	avr_raise_irq(avr_io_getirq(avr, AVR_IOCTL_ACOMP_GETIRQ, ACOMP_IRQ_AIN1), 1800);
	avr_irq_register_notify(avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUTPUT),
							uart_output, avr);
	tests_assert_uart_receive_avr(avr, 1000000, "U89CrokOcTPPIaA10FEMwetodR", '0');
	tests_success();
	return 0;
}
