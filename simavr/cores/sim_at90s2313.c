/*
	sim_at90s2313.c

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
#include "avr_uart.h"
#include "avr_timer.h"
#include "avr_acomp.h"

static void init(struct avr_t * avr);

#define _AVR_IO_H_
#define __ASSEMBLER__
#include "avr/io2313.h"

#include "sim_core_declare.h"

static const struct mcu_t {
	avr_t		   core;
	avr_ioport_t   portb, portd;
	avr_eeprom_t   eeprom;
	avr_watchdog_t watchdog;
	avr_extint_t   extint;
	avr_uart_t	   uart;
	avr_timer_t	   timer0, timer1;
	avr_acomp_t	   acomp;
} mcu = {
	.core = {
		.mmcu = "at90s2313",
		.ioend = RAMSTART - 1,
		.ramend = RAMEND,
		.flashend = FLASHEND,
		.e2end = E2END,
		.vector_size = 2,
		.signature = { SIGNATURE_0, SIGNATURE_1, SIGNATURE_2 },

		.init = init,
	},
	AVR_IOPORT_DECLARE(b, 'B', B),
	AVR_IOPORT_DECLARE(d, 'D', D),

	.eeprom = {
		.size = E2END + 1,
		.r_eearl = EEAR,
		.r_eedr = EEDR,
		.r_eecr = EECR,
		.eempe = AVR_IO_REGBIT(EECR, EEMWE),
		.eepe = AVR_IO_REGBIT(EECR, EEWE),
		.eere = AVR_IO_REGBIT(EECR, EERE),
	},
	.watchdog = {
		.wdce = AVR_IO_REGBIT(WDTCR, WDTOE),
		.wde = AVR_IO_REGBIT(WDTCR, WDE),
		.wdp = { AVR_IO_REGBIT(WDTCR, WDP0), AVR_IO_REGBIT(WDTCR, WDP1), AVR_IO_REGBIT(WDTCR, WDP2) },
		// 0839I "Watchdog Timer": 16K cycles of a 1 MHz oscillator
		.osc_cycles = 16384,
		.osc_frequency = 1000000,
		// 0839I "Watchdog Timer Control Register - WDTCR"
		.wdce_wde_only = 1,
	},
	.extint = {
		AVR_EXTINT_TINY_DECLARE(0, 'D', 2, GIFR),
		AVR_EXTINT_TINY_DECLARE(1, 'D', 3, GIFR),
	},
	.uart = {
		.name = '0',
		.r_udr = UDR,

		.fe = AVR_IO_REGBIT(USR, FE),
		.dor = AVR_IO_REGBIT(USR, DOR),
		.txen = AVR_IO_REGBIT(UCR, TXEN),
		.rxen = AVR_IO_REGBIT(UCR, RXEN),
		.rxb8 = AVR_IO_REGBIT(UCR, RXB8),
		.ucsz2 = AVR_IO_REGBIT(UCR, CHR9),
		.ubrrl = AVR_IO_REGBITS(UBRR, 0, 0xFF),

		.r_ucsra = USR,
		.r_ucsrb = UCR,

		.rxc = {
			.enable = AVR_IO_REGBIT(UCR, RXCIE),
			.raised = AVR_IO_REGBIT(USR, RXC),
			.vector = UART_RX_vect,
			.raise_sticky = 1,
		},
		.txc = {
			.enable = AVR_IO_REGBIT(UCR, TXCIE),
			.raised = AVR_IO_REGBIT(USR, TXC),
			.vector = UART_TX_vect,
		},
		.udrc = {
			.enable = AVR_IO_REGBIT(UCR, UDRIE),
			.raised = AVR_IO_REGBIT(USR, UDRE),
			.vector = UART_UDRE_vect,
			.raise_sticky = 1,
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
			.vector = TIMER0_OVF0_vect,
		},
	},
	.timer1 = {
		.name = '1',
		.wgm = { AVR_IO_REGBIT(TCCR1A, PWM10), AVR_IO_REGBIT(TCCR1A, PWM11), AVR_IO_REGBIT(TCCR1B, CTC1) },
		// 0839I "Timer/Counter1 Control Register B - TCCR1B": CTC1 has no effect in PWM mode
		.wgm_op = {
			[0] = AVR_TIMER_WGM_NORMAL16(),
			[1] = AVR_TIMER_WGM_FCPWM8(),
			[2] = AVR_TIMER_WGM_FCPWM9(),
			[3] = AVR_TIMER_WGM_FCPWM10(),
			[4] = AVR_TIMER_WGM_CTC(),
			[5] = AVR_TIMER_WGM_FCPWM8(),
			[6] = AVR_TIMER_WGM_FCPWM9(),
			[7] = AVR_TIMER_WGM_FCPWM10(),
		},
		.cs = { AVR_IO_REGBIT(TCCR1B, CS10), AVR_IO_REGBIT(TCCR1B, CS11), AVR_IO_REGBIT(TCCR1B, CS12) },
		.cs_div = { 0, 0, 3 /* 8 */, 6 /* 64 */, 8 /* 256 */, 10 /* 1024 */, AVR_TIMER_EXTCLK_CHOOSE, AVR_TIMER_EXTCLK_CHOOSE },
		.ext_clock_pin = AVR_IO_REGBIT(PORTD, 5),

		.r_tcnt = TCNT1L,
		.r_tcnth = TCNT1H,
		.r_icr = ICR1L,
		.r_icrh = ICR1H,

		.ices = AVR_IO_REGBIT(TCCR1B, ICES1),
		.icp = AVR_IO_REGBIT(PORTD, 6),

		.overflow = {
			.enable = AVR_IO_REGBIT(TIMSK, TOIE1),
			.raised = AVR_IO_REGBIT(TIFR, TOV1),
			.vector = TIMER1_OVF1_vect,
		},
		.icr = {
			.enable = AVR_IO_REGBIT(TIMSK, TICIE1),
			.raised = AVR_IO_REGBIT(TIFR, ICF1),
			.vector = TIMER1_CAPT1_vect,
		},
		.comp = {
			[AVR_TIMER_COMPA] = {
				.r_ocr = OCR1AL,
				.r_ocrh = OCR1AH,
				.com = AVR_IO_REGBITS(TCCR1A, COM1A0, 0x3),
				.com_pin = AVR_IO_REGBIT(PORTB, 3),
				.interrupt = {
					.enable = AVR_IO_REGBIT(TIMSK, OCIE1A),
					.raised = AVR_IO_REGBIT(TIFR, OCF1A),
					.vector = TIMER1_COMP1_vect,
				},
			},
		},
	},
	.acomp = {
		.r_acsr = ACSR,
		.acis = { AVR_IO_REGBIT(ACSR, ACIS0), AVR_IO_REGBIT(ACSR, ACIS1) },
		.acic = AVR_IO_REGBIT(ACSR, ACIC),
		.aco = AVR_IO_REGBIT(ACSR, ACO),
		.disabled = AVR_IO_REGBIT(ACSR, ACD),

		.timer_name = '1',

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

avr_kind_t at90s2313 = { .names = { "at90s2313" }, .make = make };

static void
init(struct avr_t * avr)
{
	struct mcu_t * mcu = (struct mcu_t *)avr;

	avr_ioport_init(avr, &mcu->portb);
	avr_ioport_init(avr, &mcu->portd);
	avr_eeprom_init(avr, &mcu->eeprom);
	avr_watchdog_init(avr, &mcu->watchdog);
	avr_extint_init(avr, &mcu->extint);
	avr_uart_init(avr, &mcu->uart);
	avr_timer_init(avr, &mcu->timer0);
	avr_timer_init(avr, &mcu->timer1);
	avr_acomp_init(avr, &mcu->acomp);
}
