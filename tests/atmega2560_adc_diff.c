/*
	atmega2560_adc_diff.c

	Reads single ended and differential ADC channels. Like the other ATmegas,
	this part has no BIN bit: a differential result is always in two's
	complement form.
 */

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/sleep.h>
#include <stdio.h>

#include "avr_mcu_section.h"
AVR_MCU(F_CPU, "atmega2560");
AVR_MCU_VOLTAGES(5000, 5000, 5000);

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

static uint16_t convert(uint8_t mux)
{
	ADMUX = (1 << REFS0) | mux;		// AVCC is the reference
	ADCSRA |= (1 << ADSC);
	while (ADCSRA & (1 << ADSC))
		;
	return ADC;
}

// The test changes the voltages for each conversion, see test_atmega2560_adc_diff.c
static const uint8_t muxes[] = {
	0, 0, 0,						// ADC0
	0x10, 0x10, 0x10, 0x10, 0x10,	// ADC0 - ADC1
	0x09, 0x09,						// (ADC1 - ADC0) * 10
};

int main(void)
{
	stdout = &mystdout;
	ADCSRA = (1 << ADEN) | 5;

	printf("ADC");
	for (uint8_t i = 0; i < sizeof(muxes); i++)
		printf(" %03x", convert(muxes[i]));
	printf("\n");

	cli();
	sleep_cpu();
}
