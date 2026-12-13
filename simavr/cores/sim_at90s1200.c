/*
	sim_at90s1200.c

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

#include "avr_eeprom.h"
#include "avr_watchdog.h"
#include "avr_extint.h"
#include "avr_ioport.h"
#include "avr_timer.h"
#include "avr_acomp.h"

static void init(struct avr_t * avr);

#define _AVR_IO_H_
#define __ASSEMBLER__
#include "avr/io1200.h"

#include "sim_core_declare.h"

static const struct mcu_t {
	avr_t		   core;
	avr_ioport_t   portb, portd;
	avr_eeprom_t   eeprom;
	avr_watchdog_t watchdog;
	avr_extint_t   extint;
	avr_timer_t	   timer0;
	avr_acomp_t	   acomp;
} mcu = {
	.core = {
		.mmcu = "at90s1200",
		.ioend = RAMSTART - 1,
		// no SRAM: the data space ends with the I/O space
		.ramend = RAMSTART - 1,
		.flashend = FLASHEND,
		.e2end = E2END,
		.vector_size = 2,
		.signature = { SIGNATURE_0, SIGNATURE_1, SIGNATURE_2 },
		// 0838H "Subroutine and Interrupt Hardware Stack"
		.hw_stack_size = 3,
		.z_8bit = 1,

		.init = init,
	},
	AVR_IOPORT_DECLARE(b, 'B', B),
	AVR_IOPORT_DECLARE(d, 'D', D),

	.eeprom = {
		.size = E2END + 1,
		.r_eearl = EEAR,
		.r_eedr = EEDR,
		.r_eecr = EECR,
		.eepe = AVR_IO_REGBIT(EECR, EEWE),
		.eere = AVR_IO_REGBIT(EECR, EERE),
	},
	.watchdog = {
		.wde = AVR_IO_REGBIT(WDTCR, WDE),
		.wdp = { AVR_IO_REGBIT(WDTCR, WDP0), AVR_IO_REGBIT(WDTCR, WDP1), AVR_IO_REGBIT(WDTCR, WDP2) },
		// 0838H "Watchdog Timer": 16K cycles of a 1 MHz oscillator
		.osc_cycles = 16384,
		.osc_frequency = 1000000,
	},
	.extint = {
		.eint[0] = {
			.port_ioctl = AVR_IOCTL_IOPORT_GETIRQ('D'),
			.port_pin = 2,
			.isc = { AVR_IO_REGBIT(MCUCR, ISC00), AVR_IO_REGBIT(MCUCR, ISC01) },
			// 0838H "External Interrupts": the flag is not accessible
			.vector = {
				.enable = AVR_IO_REGBIT(GIMSK, INT0),
				.vector = INT0_vect,
			},
		},
	},
	.timer0 = {
		.name = '0',
		.wgm_op = {
			[0] = AVR_TIMER_WGM_NORMAL8(),
		},
		.cs = { AVR_IO_REGBIT(TCCR0, CS00), AVR_IO_REGBIT(TCCR0, CS01), AVR_IO_REGBIT(TCCR0, CS02) },
		.cs_div = { 0, 0, 3 /* 8 */, 6 /* 64 */, 8 /* 256 */, 10 /* 1024 */, AVR_TIMER_EXTCLK_CHOOSE, AVR_TIMER_EXTCLK_CHOOSE },
		.ext_clock_pin = AVR_IO_REGBIT(PORTD, 4),

		.r_tcnt = TCNT0,

		.overflow = {
			.enable = AVR_IO_REGBIT(TIMSK, TOIE0),
			.raised = AVR_IO_REGBIT(TIFR, TOV0),
			.vector = TIMER0_OVF_vect,
		},
	},
	.acomp = {
		.r_acsr = ACSR,
		.acis = { AVR_IO_REGBIT(ACSR, ACIS0), AVR_IO_REGBIT(ACSR, ACIS1) },
		.aco = AVR_IO_REGBIT(ACSR, ACO),
		.disabled = AVR_IO_REGBIT(ACSR, ACD),

		.ac = {
			.enable = AVR_IO_REGBIT(ACSR, ACIE),
			.raised = AVR_IO_REGBIT(ACSR, ACI),
			.vector = ANA_COMP_vect,
		},
	},
};

static avr_t *
make()
{
	return avr_core_allocate(&mcu.core, sizeof(struct mcu_t));
}

avr_kind_t at90s1200 = { .names = { "at90s1200" }, .make = make };

static void
init(struct avr_t * avr)
{
	struct mcu_t * mcu = (struct mcu_t *)avr;

	avr_ioport_init(avr, &mcu->portb);
	avr_ioport_init(avr, &mcu->portd);
	avr_eeprom_init(avr, &mcu->eeprom);
	avr_watchdog_init(avr, &mcu->watchdog);
	avr_extint_init(avr, &mcu->extint);
	avr_timer_init(avr, &mcu->timer0);
	avr_acomp_init(avr, &mcu->acomp);
}
