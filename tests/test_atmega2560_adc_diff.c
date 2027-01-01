#include <stddef.h>
#include "tests.h"
#include "avr_adc.h"

static avr_irq_t *base_irq;

// Millivolts on ADC0 and ADC1 for each conversion, VREF is 5000 mV
static const uint16_t volts[][2] = {
	{ 2500, 0 },		// 512, half scale
	{ 4999, 0 },		// 1023
	{ 5000, 0 },		// 1023, full scale
	{ 2500, 2500 },		// 0
	{ 2500, 1250 },		// 128
	{ 1250, 2500 },		// -128
	{ 5000, 0 },		// 511, positive full scale
	{ 0, 5000 },		// -512, negative full scale
	{ 2500, 2600 },		// 102, gain 10
	{ 2600, 2500 },		// -102, gain 10
};

static void conversion(struct avr_irq_t *irq, uint32_t value, void *param)
{
	static unsigned int index;

	if (index >= ARRAY_SIZE(volts))
		fail("Unexpected conversion\n");
	avr_raise_irq(base_irq + ADC_IRQ_ADC0, volts[index][0]);
	avr_raise_irq(base_irq + ADC_IRQ_ADC1, volts[index][1]);
	index++;
}

int main(int argc, char **argv) {
	static const char *expected =
		"ADC 200 3ff 3ff 000 080 380 1ff 200 066 39a\r\n";
	avr_t *avr;

	tests_init(argc, argv);
	avr = tests_init_avr("atmega2560_adc_diff.axf");

	base_irq = avr_io_getirq(avr, AVR_IOCTL_ADC_GETIRQ, 0);
	avr_irq_register_notify(base_irq + ADC_IRQ_OUT_TRIGGER, conversion, NULL);

	tests_assert_uart_receive_avr(avr, 1000000, expected, '0');
	tests_success();
	return 0;
}
