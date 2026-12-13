/*
	at90s1200_core.S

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

/*
 * avr-gcc supports the AT90S1200 for assembler only. Each step writes
 * markers to PORTB, see test_at90s1200_core.c. Interrupt handlers count
 * in r24; INT0 disables itself when r24 reaches r23. r25 survives a
 * watchdog reset and sends every reset to the end.
 */
	.global	main
main:
	cpi		r25, 'W'
	brne	stack
	rjmp	watchdog_reset

	; three returns arrive, the fourth call loses the return into main
stack:
	clr		r17
	rcall	f1
	rjmp	z_pointer
f1:
	rcall	f2
	tst		r17
	brne	lost
	inc		r17
	ldi		r16, '1'
	out		_SFR_IO_ADDR(PORTB), r16
	ret
lost:
	ldi		r16, 'L'
	out		_SFR_IO_ADDR(PORTB), r16
	rjmp	z_pointer
f2:
	rcall	f3
	ldi		r16, '2'
	out		_SFR_IO_ADDR(PORTB), r16
	ret
f3:
	rcall	f4
	ldi		r16, '3'
	out		_SFR_IO_ADDR(PORTB), r16
	ret
f4:
	ret

	; Z is R30 alone, so Z points at R16 whatever R31 holds
z_pointer:
	ldi		r16, 'Z'
	ldi		r30, 16
	ldi		r31, 1
	ld		r17, Z
	out		_SFR_IO_ADDR(PORTB), r17
	ldi		r18, 'z'
	st		Z, r18
	out		_SFR_IO_ADDR(PORTB), r16

	; data above the I/O space wraps: lds r17, 0x0070 reads R16
	ldi		r16, 'X'
	.word	0x9110, 0x0070
	out		_SFR_IO_ADDR(PORTB), r17

	; EEPROM write without a master write enable, then read back
	ldi		r16, 5
	out		_SFR_IO_ADDR(EEAR), r16
	ldi		r16, 'E'
	out		_SFR_IO_ADDR(EEDR), r16
	sbi		_SFR_IO_ADDR(EECR), EEWE
1:	sbic	_SFR_IO_ADDR(EECR), EEWE
	rjmp	1b
	clr		r16
	out		_SFR_IO_ADDR(EEDR), r16
	sbi		_SFR_IO_ADDR(EECR), EERE
	in		r16, _SFR_IO_ADDR(EEDR)
	out		_SFR_IO_ADDR(PORTB), r16

	; timer0 overflow interrupt
	clr		r24
	ldi		r16, 1 << TOIE0
	out		_SFR_IO_ADDR(TIMSK), r16
	ldi		r16, 1 << CS00
	out		_SFR_IO_ADDR(TCCR0), r16
	sei
1:	tst		r24
	breq	1b
	cli
	clr		r16
	out		_SFR_IO_ADDR(TIMSK), r16

	; timer0 prescaler: the 6-cycle loop counts until TOV0
	ldi		r18, 1 << CS01
	ldi		r19, 0x01
	rcall	prescaler
	ldi		r18, (1 << CS01) | (1 << CS00)
	ldi		r19, 0x0a
	rcall	prescaler
	ldi		r18, 1 << CS02
	ldi		r19, 0x2a
	rcall	prescaler
	ldi		r18, (1 << CS02) | (1 << CS00)
	ldi		r19, 0xaa
	rcall	prescaler

	; timer0 counts rising edges on T0 (PD4), then falling edges
	sbi		_SFR_IO_ADDR(DDRD), PD4
	clr		r16
	out		_SFR_IO_ADDR(TCNT0), r16
	ldi		r16, (1 << CS02) | (1 << CS01) | (1 << CS00)
	out		_SFR_IO_ADDR(TCCR0), r16
	sbi		_SFR_IO_ADDR(PORTD), PD4
	cbi		_SFR_IO_ADDR(PORTD), PD4
	sbi		_SFR_IO_ADDR(PORTD), PD4
	cbi		_SFR_IO_ADDR(PORTD), PD4
	sbi		_SFR_IO_ADDR(PORTD), PD4
	in		r16, _SFR_IO_ADDR(TCNT0)
	subi	r16, -'0'
	out		_SFR_IO_ADDR(PORTB), r16
	clr		r16
	out		_SFR_IO_ADDR(TCNT0), r16
	ldi		r16, (1 << CS02) | (1 << CS01)
	out		_SFR_IO_ADDR(TCCR0), r16
	cbi		_SFR_IO_ADDR(PORTD), PD4
	sbi		_SFR_IO_ADDR(PORTD), PD4
	cbi		_SFR_IO_ADDR(PORTD), PD4
	in		r16, _SFR_IO_ADDR(TCNT0)
	subi	r16, -'0'
	out		_SFR_IO_ADDR(PORTB), r16
	clr		r16
	out		_SFR_IO_ADDR(TCCR0), r16

	; INT0 on a falling edge that the firmware drives itself: 'f' comes
	; after the rising edge and before the falling edge
	clr		r24
	ldi		r23, 1
	ldi		r16, 1 << ISC01
	out		_SFR_IO_ADDR(MCUCR), r16
	sbi		_SFR_IO_ADDR(DDRD), PD2
	ldi		r16, 1 << INT0
	out		_SFR_IO_ADDR(GIMSK), r16
	sei
	sbi		_SFR_IO_ADDR(PORTD), PD2
	nop
	ldi		r16, 'f'
	out		_SFR_IO_ADDR(PORTB), r16
	cbi		_SFR_IO_ADDR(PORTD), PD2
1:	cp		r24, r23
	brne	1b
	cli

	; INT0 on a low level repeats while the pin stays low
	clr		r24
	ldi		r23, 2
	sbi		_SFR_IO_ADDR(PORTD), PD2
	clr		r16
	out		_SFR_IO_ADDR(MCUCR), r16
	ldi		r16, 1 << INT0
	out		_SFR_IO_ADDR(GIMSK), r16
	sei
	cbi		_SFR_IO_ADDR(PORTD), PD2
1:	cp		r24, r23
	brne	1b
	cli
	sbi		_SFR_IO_ADDR(PORTD), PD2

	; an interrupt on a full stack loses the return into main
	clr		r17
	clr		r24
	ldi		r23, 1
	ldi		r16, 1 << ISC01
	out		_SFR_IO_ADDR(MCUCR), r16
	ldi		r16, 1 << INT0
	out		_SFR_IO_ADDR(GIMSK), r16
	rcall	g1
	rjmp	comparator
g1:
	rcall	g2
	tst		r17
	brne	1f
	inc		r17
	ldi		r16, '1'
	out		_SFR_IO_ADDR(PORTB), r16
	ret
1:	ldi		r16, 'L'
	out		_SFR_IO_ADDR(PORTB), r16
	rjmp	comparator
g2:
	rcall	g3
	ldi		r16, '2'
	out		_SFR_IO_ADDR(PORTB), r16
	ret
g3:
	sei
	cbi		_SFR_IO_ADDR(PORTD), PD2
1:	cp		r24, r23
	brne	1b
	cli
	ldi		r16, '3'
	out		_SFR_IO_ADDR(PORTB), r16
	ret

	; analog comparator interrupt on a falling output, 'a' asks the
	; test to raise AIN1 above AIN0
comparator:
	clr		r24
	ldi		r16, (1 << ACIE) | (1 << ACIS1)
	out		_SFR_IO_ADDR(ACSR), r16
	sei
	ldi		r16, 'a'
	out		_SFR_IO_ADDR(PORTB), r16
1:	tst		r24
	breq	1b
	cli

	; WDE clears without a timed sequence: no reset follows
	ldi		r25, 'W'
	wdr
	ldi		r16, 1 << WDE
	out		_SFR_IO_ADDR(WDTCR), r16
	clr		r16
	out		_SFR_IO_ADDR(WDTCR), r16
	clr		r26
	clr		r27
1:	subi	r26, -1
	sbci	r27, -1
	cpi		r27, 0x20
	brne	1b
	ldi		r16, 'D'
	out		_SFR_IO_ADDR(PORTB), r16

	; 32K cycles of the 1 MHz watchdog oscillator (WDP0) at 1 MHz CPU
	; clock: the 6-cycle loop counts to about 0x1555 before the reset
	clr		r26
	clr		r27
	wdr
	ldi		r16, (1 << WDE) | (1 << WDP0)
	out		_SFR_IO_ADDR(WDTCR), r16
1:	subi	r26, -1
	sbci	r27, -1
	nop
	nop
	rjmp	1b

watchdog_reset:
	ldi		r16, 'R'
	cpi		r27, 0x15
	breq	1f
	ldi		r16, 'r'
1:	out		_SFR_IO_ADDR(PORTB), r16
	cli
	sleep

	; r18 selects the prescaler, r19 is the expected high byte of the count
prescaler:
	clr		r16
	out		_SFR_IO_ADDR(TCCR0), r16
	out		_SFR_IO_ADDR(TCNT0), r16
	ldi		r16, 1 << TOV0
	out		_SFR_IO_ADDR(TIFR), r16
	clr		r26
	clr		r27
	out		_SFR_IO_ADDR(TCCR0), r18
1:	subi	r26, -1
	sbci	r27, -1
	in		r16, _SFR_IO_ADDR(TIFR)
	sbrs	r16, TOV0
	rjmp	1b
	ldi		r16, 'P'
	cpse	r27, r19
	ldi		r16, 'p'
	out		_SFR_IO_ADDR(PORTB), r16
	ret

	.global	TIMER0_OVF_vect
TIMER0_OVF_vect:
	ldi		r16, 'T'
	out		_SFR_IO_ADDR(PORTB), r16
	clr		r16
	out		_SFR_IO_ADDR(TCCR0), r16
	ldi		r24, 1
	reti

	.global	INT0_vect
INT0_vect:
	ldi		r16, 'I'
	out		_SFR_IO_ADDR(PORTB), r16
	inc		r24
	cpse	r24, r23
	reti
	clr		r16
	out		_SFR_IO_ADDR(GIMSK), r16
	reti

	.global	ANA_COMP_vect
ANA_COMP_vect:
	ldi		r16, 'A'
	out		_SFR_IO_ADDR(PORTB), r16
	clr		r16
	out		_SFR_IO_ADDR(ACSR), r16
	ldi		r24, 1
	reti
