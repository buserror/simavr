/*
	test_hd44780_timing.c

	Unit tests for HD44780 E-edge timing and RS/RW latching.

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

#include <stdlib.h>

#include "hd44780.h"
#include "sim_cycle_timers.h"
#include "sim_time.h"
#include "tests.h"

static void
tick(avr_t *avr, avr_cycle_count_t cycles)
{
	while (cycles--) {
		avr->cycle++;
		avr_cycle_timer_process(avr);
	}
}

static void
drive_bus(hd44780_t *lcd, uint8_t rs, uint8_t rw, uint8_t data)
{
	avr_raise_irq(lcd->irq + IRQ_HD44780_RS, rs);
	avr_raise_irq(lcd->irq + IRQ_HD44780_RW, rw);
	for (int i = 0; i < 8; i++)
		avr_raise_irq(lcd->irq + IRQ_HD44780_D0 + i, (data >> i) & 1);
}

static void
strobe(avr_t *avr, hd44780_t *lcd, avr_cycle_count_t post)
{
	avr_raise_irq(lcd->irq + IRQ_HD44780_E, 1);
	tick(avr, 1);
	avr_raise_irq(lcd->irq + IRQ_HD44780_E, 0);
	tick(avr, post);
}

static void
data_out_cb(struct avr_irq_t *irq, uint32_t value, void *param)
{
	*(uint32_t *)param = value;
}

int
main(int argc, char **argv)
{
	tests_init(argc, argv);

	avr_t *avr = avr_make_mcu_by_name("atmega644");
	if (!avr)
		fail("failed to create atmega644");
	avr->frequency = 8000000;
	avr_init(avr);

	hd44780_t lcd;
	hd44780_init(avr, &lcd, 16, 2);
	avr_cycle_count_t busy = avr_usec_to_cycles(avr, 50);

	uint32_t last_data_out = 0;
	avr_irq_register_notify(lcd.irq + IRQ_HD44780_DATA_OUT,
			data_out_cb, &last_data_out);

	/* 4-bit write: dummy nibbles on E rise, real nibbles before E fall. */
	const uint8_t nibbles[2] = { 'A' >> 4, 'A' & 0xF };
	for (int i = 0; i < 2; i++) {
		drive_bus(&lcd, 1, 0, (uint8_t)((~nibbles[i] & 0xF) << 4));
		avr_raise_irq(lcd.irq + IRQ_HD44780_E, 1);
		tick(avr, 1);
		drive_bus(&lcd, 1, 0, (uint8_t)(nibbles[i] << 4));
		avr_raise_irq(lcd.irq + IRQ_HD44780_E, 0);
		tick(avr, i ? busy : 1);
	}
	if (lcd.vram[0] != 'A')
		fail("4-bit E-fall write: got 0x%02x, want 'A'", lcd.vram[0]);

	/* Switch to 8-bit mode and reset DDRAM address to 0. */
	for (int n = 0; n < 3; n++) {
		drive_bus(&lcd, 0, 0, n < 2 ? 0x30 : 0x38);
		strobe(avr, &lcd, busy);
	}
	drive_bus(&lcd, 0, 0, 0x80);
	strobe(avr, &lcd, busy);

	/* 8-bit write: data set and RS cleared while E is high. */
	drive_bus(&lcd, 1, 0, 0x00);
	avr_raise_irq(lcd.irq + IRQ_HD44780_E, 1);
	tick(avr, 1);
	drive_bus(&lcd, 0, 0, 'Z');
	avr_raise_irq(lcd.irq + IRQ_HD44780_E, 0);
	tick(avr, busy);
	if (lcd.vram[0] != 'Z')
		fail("8-bit E-fall write / RS latch: got 0x%02x, want 'Z'",
		     lcd.vram[0]);

	/* Same-cycle E rise and fall flushes pending rising edge. */
	drive_bus(&lcd, 1, 0, 'S');
	avr_raise_irq(lcd.irq + IRQ_HD44780_E, 1);
	avr_raise_irq(lcd.irq + IRQ_HD44780_E, 0);
	tick(avr, busy);
	if (lcd.vram[1] != 'S')
		fail("same-cycle E pulse: got 0x%02x, want 'S'", lcd.vram[1]);

	/* Same-cycle E before RW reads on E rise; dropping RW before E fall
	 * must not trigger a write. */
	drive_bus(&lcd, 0, 0, 0x80);
	strobe(avr, &lcd, busy);
	drive_bus(&lcd, 1, 0, 0x00);
	last_data_out = 0;
	avr_raise_irq(lcd.irq + IRQ_HD44780_E, 1);
	avr_raise_irq(lcd.irq + IRQ_HD44780_RW, 1);
	tick(avr, 1);
	if (last_data_out != 'Z')
		fail("E-before-RW read: got 0x%02x, want 'Z'", last_data_out);

	drive_bus(&lcd, 1, 0, '!');
	avr_raise_irq(lcd.irq + IRQ_HD44780_E, 0);
	tick(avr, 1);
	if (lcd.vram[1] != 'S')
		fail("RW latch on E fall: vram[1]=0x%02x, want 'S'",
		     lcd.vram[1]);

	avr_terminate(avr);
	free(avr);
	tests_success();
	return 0;
}
