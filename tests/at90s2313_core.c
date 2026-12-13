/*
	at90s2313_core.c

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

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/sleep.h>

#include "avr_mcu_section.h"
AVR_MCU(F_CPU, "at90s2313");

/*
 * Each step sends a marker on the UART, or '!' when it fails; see
 * test_at90s2313_core.c. 'a' asks the test for a falling comparator
 * output, 'r' for the received bytes "ok".
 */

// survives the watchdog reset
static volatile uint8_t	 reset_state __attribute__((section(".noinit")));
static volatile uint16_t reset_tcnt __attribute__((section(".noinit")));

static volatile uint8_t interrupts;
static volatile uint8_t received[2];

ISR(INT0_vect) { interrupts++; }
ISR(INT1_vect) { interrupts++; }
ISR(TIMER1_OVF1_vect) { interrupts++; }
ISR(TIMER1_COMP1_vect) { interrupts++; }
ISR(TIMER0_OVF0_vect) { interrupts++; }

ISR(UART_RX_vect) { received[interrupts++] = UDR; }

static void
send(char c)
{
	loop_until_bit_is_set(USR, UDRE);
	UDR = c;
}

static void
check(uint8_t ok, char c)
{
	send(ok ? c : '!');
}

static void
end(void)
{
	cli();
	sleep_cpu();
}

// cycles from a UDR write to TXC, timer1 on CK
static uint16_t
byte_time(char c)
{
	loop_until_bit_is_set(USR, UDRE);
	loop_until_bit_is_set(USR, TXC);
	USR = _BV(TXC);
	TCNT1 = 0;
	UDR = c;
	loop_until_bit_is_set(USR, TXC);
	return TCNT1;
}

static void
uart(void)
{
	UBRR = 0;
	UCR = _BV(TXEN) | _BV(RXEN);
	TCCR1B = _BV(CS10);
	uint16_t t8 = byte_time('8');
	UCR |= _BV(CHR9);
	UBRR = 0; // the bit time follows a write to UBRR
	uint16_t t9 = byte_time('9');
	UCR &= ~_BV(CHR9);
	UBRR = 0;
	// a ninth data bit takes one bit time, 16 cycles at UBRR 0
	check(t9 - t8 >= 14 && t9 - t8 <= 18, 'C');

	interrupts = 0;
	UCR |= _BV(RXCIE);
	sei();
	send('r');
	while (interrupts < 2)
		;
	cli();
	UCR &= ~_BV(RXCIE);
	send(received[0]);
	send(received[1]);
}

static void
timer1(void)
{
	// overflow
	interrupts = 0;
	TIMSK = _BV(TOIE1);
	TCCR1B = _BV(CS10);
	TCNT1 = 0xfff0;
	sei();
	while (TCNT1 > 0x100 && !interrupts)
		;
	cli();
	check(interrupts == 1, 'O');

	// CTC1 clears on a compare match, OC1 sets and then clears
	interrupts = 0;
	OCR1A = 99;
	DDRB = _BV(PB3);
	TCCR1A = _BV(COM1A1) | _BV(COM1A0);
	TIMSK = _BV(OCIE1A);
	TCCR1B = _BV(CTC1) | _BV(CS10);
	sei();
	uint16_t max = 0;
	while (interrupts < 4) {
		uint16_t t = TCNT1;
		if (t > max)
			max = t;
	}
	uint8_t set = PINB & _BV(PB3);
	TCCR1A = _BV(COM1A1);
	while (interrupts < 6)
		;
	cli();
	check(max <= 99, 'c');
	check(set && !(PINB & _BV(PB3)), 'T');
	TCCR1A = 0;
	DDRB = 0;
	TIMSK = 0;

	// PWM: TOP 0xff, also with CTC1 set
	OCR1A = 0x200;
	TCCR1B = _BV(CS10);
	TCCR1A = _BV(PWM10);
	for (uint8_t i = 0; i < 2; i++) {
		max = 0;
		for (uint16_t n = 0; n < 2000; n++) {
			uint16_t t = TCNT1;
			if (t > max)
				max = t;
		}
		check(max <= 0xff && max > 0x80, 'P');
		TCCR1B |= _BV(CTC1);
	}
	TCCR1A = 0;
	TCCR1B = _BV(CS10);

	// input capture on a rising ICP
	TIFR = _BV(ICF1);
	TCCR1B = _BV(ICES1) | _BV(CS10);
	TCNT1 = 0x1234;
	DDRD = _BV(PD6);
	uint16_t before = TCNT1;
	PORTD = _BV(PD6);
	uint16_t after = TCNT1;
	uint16_t icr = ICR1;
	check((TIFR & _BV(ICF1)) && icr >= before && icr <= after, 'I');
	PORTD = 0;
	DDRD = 0;

	// input capture on a falling comparator output
	TCCR1B = _BV(CS10);
	ACSR = _BV(ACIC);
	TIFR = _BV(ICF1);
	send('a');
	loop_until_bit_is_set(USR, TXC);
	check(TIFR & _BV(ICF1), 'A');
	ACSR = 0;

	// T1 rising edges
	TCCR1B = _BV(CS12) | _BV(CS11) | _BV(CS10);
	TCNT1 = 0;
	DDRD = _BV(PD5);
	for (uint8_t i = 0; i < 5; i++) {
		PORTD = _BV(PD5);
		PORTD = 0;
	}
	check(TCNT1 == 5, '1');
	DDRD = 0;
	TCCR1B = 0;
}

static void
timer0(void)
{
	interrupts = 0;
	TIMSK = _BV(TOIE0);
	TCCR0 = _BV(CS00);
	TCNT0 = 0xf0;
	sei();
	while (!interrupts && TCNT0 >= 0xf0)
		;
	cli();
	TCCR0 = 0;
	TIMSK = 0;
	check(interrupts == 1, '0');
}

static void
extint(void)
{
	// the pins are outputs: 0839I "External Interrupts"
	PORTD = _BV(PD3) | _BV(PD2);
	DDRD = _BV(PD3) | _BV(PD2);
	MCUCR = _BV(ISC11) | _BV(ISC01);
	PORTD = _BV(PD2);
	check(GIFR == _BV(INTF1), 'F');
	interrupts = 0;
	GIMSK = _BV(INT1) | _BV(INT0);
	PORTD = _BV(PD3) | _BV(PD2);
	sei();
	PORTD = 0;
	for (uint8_t i = 0; i < 10 && interrupts < 2; i++)
		;
	cli();
	check(interrupts == 2 && GIFR == 0, 'E');
	GIMSK = 0;
	DDRD = 0;
}

static void
eeprom(void)
{
	EEAR = 5;
	EEDR = 0x5a;
	EECR = _BV(EEMWE);
	EECR = _BV(EEWE);
	loop_until_bit_is_clear(EECR, EEWE);
	EEDR = 0xa5;
	EECR = _BV(EEWE); // no EEMWE, no write
	loop_until_bit_is_clear(EECR, EEWE);
	EEDR = 0;
	EECR = _BV(EERE);
	check(EEDR == 0x5a, 'M');
}

static void
watchdog(void)
{
	__asm__ __volatile__("wdr");
	WDTCR = _BV(WDE) | _BV(WDP2) | _BV(WDP1) | _BV(WDP0);
	check((WDTCR & 0x0f) == (_BV(WDE) | 7), 'w');
	WDTCR = 0;
	check(WDTCR & _BV(WDE), 'e');
	WDTCR = _BV(WDTOE); // WDTOE needs WDE in the same write
	WDTCR = 0;
	check(WDTCR & _BV(WDE), 't');
	WDTCR = _BV(WDTOE) | _BV(WDE);
	__asm__ __volatile__("nop\n\tnop\n\tnop\n\tnop");
	WDTCR = 0;
	check(WDTCR & _BV(WDE), 'o');
	WDTCR = _BV(WDTOE) | _BV(WDE);
	WDTCR = 0;
	check(!(WDTCR & _BV(WDE)), 'd');

	// 32K cycles of the 1 MHz oscillator: 1024 counts of CK/256 at 8 MHz
	reset_state = 'W';
	TCCR1B = _BV(CS12);
	TCNT1 = 0;
	__asm__ __volatile__("wdr");
	WDTCR = _BV(WDE) | _BV(WDP0);
	for (;;)
		reset_tcnt = TCNT1;
}

int
main(void)
{
	if (reset_state == 'W') {
		reset_state = 0;
		UBRR = 0;
		UCR = _BV(TXEN);
		check(reset_tcnt >= 1015 && reset_tcnt <= 1024, 'R');
		end();
	}
	if (reset_state) { // any other reset ends the test
		UBRR = 0;
		UCR = _BV(TXEN);
		send('X');
		end();
	}
	reset_state = 'X';

	check(USR == _BV(UDRE), 'U');
	uart();
	timer1();
	timer0();
	extint();
	eeprom();
	watchdog();
}
