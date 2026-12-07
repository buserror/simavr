/*
	test_hd44780_timing.c

	Unit tests for HD44780 E-edge bus timing, RS/RW latching, deferred
	E-rising timer ordering, timer-driven BUSY persistence, avr_reset()
	handling, IRQ_HD44780_ALL bit-masking, and 4-bit/8-bit read-back.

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

struct lcd_env {
	avr_t *avr;
	hd44780_t lcd;
	avr_cycle_count_t busy_wait;
	uint32_t last_data_out;
	uint32_t last_busy_irq;
	uint32_t all_irq_state[2]; /* [0] = count, [1] = last value */
	uint8_t driven_d0_d7;
};

static void
advance_cycles(avr_t *avr, avr_cycle_count_t cycles)
{
	avr_cycle_count_t target = avr->cycle + cycles;

	while (avr->cycle < target) {
		avr->cycle++;
		avr_cycle_timer_process(avr);
	}
}

static void
drive_bus8(hd44780_t *lcd, uint8_t rs, uint8_t rw, uint8_t data)
{
	avr_raise_irq(lcd->irq + IRQ_HD44780_RS, rs);
	avr_raise_irq(lcd->irq + IRQ_HD44780_RW, rw);
	for (int i = 0; i < 8; i++)
		avr_raise_irq(lcd->irq + IRQ_HD44780_D0 + i, (data >> i) & 1);
}

static void
strobe_e(avr_t *avr, hd44780_t *lcd, avr_cycle_count_t high_cycles,
		avr_cycle_count_t post_cycles)
{
	avr_raise_irq(lcd->irq + IRQ_HD44780_E, 1);
	advance_cycles(avr, high_cycles);
	avr_raise_irq(lcd->irq + IRQ_HD44780_E, 0);
	advance_cycles(avr, post_cycles);
}

static void
record_irq_cb(struct avr_irq_t *irq, uint32_t value, void *param)
{
	uint32_t *out = param;
	*out = value;
}

static void
count_and_record_irq_cb(struct avr_irq_t *irq, uint32_t value, void *param)
{
	uint32_t *state = param;
	state[0]++;
	state[1] = value;
}

static void
record_data_pin_cb(struct avr_irq_t *irq, uint32_t value, void *param)
{
	uint8_t *pins = param;
	int bit = irq->irq - IRQ_HD44780_D0;
	if (value & 1)
		*pins |= (uint8_t)(1U << bit);
	else
		*pins &= (uint8_t)~(1U << bit);
}

static void
setup_lcd(struct lcd_env *env, int eight_bit)
{
	env->avr = avr_make_mcu_by_name("atmega644");
	if (!env->avr)
		fail("failed to create atmega644");
	env->avr->frequency = 8000000;
	avr_init(env->avr);

	hd44780_init(env->avr, &env->lcd, 16, 2);
	env->busy_wait = avr_usec_to_cycles(env->avr, 50);
	env->last_data_out = 0;
	env->last_busy_irq = 0;
	env->all_irq_state[0] = 0;
	env->all_irq_state[1] = 0;
	env->driven_d0_d7 = 0;

	avr_irq_register_notify(env->lcd.irq + IRQ_HD44780_DATA_OUT,
			record_irq_cb, &env->last_data_out);
	avr_irq_register_notify(env->lcd.irq + IRQ_HD44780_BUSY,
			record_irq_cb, &env->last_busy_irq);
	avr_irq_register_notify(env->lcd.irq + IRQ_HD44780_ALL,
			count_and_record_irq_cb, env->all_irq_state);
	for (int i = 0; i < 8; i++)
		avr_irq_register_notify(env->lcd.irq + IRQ_HD44780_D0 + i,
				record_data_pin_cb, &env->driven_d0_d7);

	if (eight_bit) {
		for (int n = 0; n < 3; n++) {
			drive_bus8(&env->lcd, 0, 0, n < 2 ? 0x30 : 0x38);
			strobe_e(env->avr, &env->lcd, 2, env->busy_wait);
		}
		if (!hd44780_get_flag(&env->lcd, HD44780_FLAG_D_L))
			fail("failed to enter 8-bit mode");
	}
}

static void
teardown_lcd(struct lcd_env *env)
{
	avr_terminate(env->avr);
	free(env->avr);
}

static void
set_ddram_addr(struct lcd_env *env, uint8_t addr)
{
	drive_bus8(&env->lcd, 0, 0, (uint8_t)(0x80 | (addr & 0x7F)));
	strobe_e(env->avr, &env->lcd, 1, env->busy_wait);
}

static void
write_byte8(struct lcd_env *env, uint8_t ch)
{
	drive_bus8(&env->lcd, 1, 0, ch);
	strobe_e(env->avr, &env->lcd, 1, env->busy_wait);
}

struct timer_step {
	hd44780_t *lcd;
	uint8_t e;
};

static avr_cycle_count_t
timer_step_cb(struct avr_t *avr, avr_cycle_count_t when, void *param)
{
	struct timer_step *st = param;
	avr_raise_irq(st->lcd->irq + IRQ_HD44780_E, st->e);
	return 0;
}

struct sample_step {
	uint8_t *pins;
	uint8_t sampled;
	int called;
};

static avr_cycle_count_t
sample_step_cb(struct avr_t *avr, avr_cycle_count_t when, void *param)
{
	struct sample_step *sp = param;
	sp->sampled = *sp->pins;
	sp->called = 1;
	return 0;
}

/* 4-bit write with inverted dummy nibbles on E rise and real nibbles
 * presented while E is high (must latch 'A' = 0x41 on E falling edge). */
static void
test_4bit_e_falling_write(void)
{
	struct lcd_env env;
	setup_lcd(&env, 0);

	const uint8_t nibbles[2] = { 'A' >> 4, 'A' & 0xF };
	for (int i = 0; i < 2; i++) {
		uint8_t dummy = (uint8_t)((~nibbles[i] & 0xF) << 4);
		uint8_t real = (uint8_t)(nibbles[i] << 4);
		drive_bus8(&env.lcd, 1, 0, dummy);
		avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 1);
		advance_cycles(env.avr, 1);
		drive_bus8(&env.lcd, 1, 0, real);
		advance_cycles(env.avr, 1);
		avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 0);
		advance_cycles(env.avr, i ? env.busy_wait : 1);
	}
	if (env.lcd.vram[0] != 'A')
		fail("4-bit E-falling write mismatch: got 0x%02x, want 'A'",
		     env.lcd.vram[0]);

	teardown_lcd(&env);
}

/* 8-bit write with E asserted before data, RS cleared while E is high
 * (verifies RS latching on E rise), and immediate bus change after E falls. */
static void
test_8bit_e_falling_write_and_rs_latch(void)
{
	struct lcd_env env;
	setup_lcd(&env, 1);

	drive_bus8(&env.lcd, 1, 0, 0x00);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 1);
	advance_cycles(env.avr, 1);
	drive_bus8(&env.lcd, 0, 0, 'Z');
	advance_cycles(env.avr, 1);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 0);
	advance_cycles(env.avr, 1);
	drive_bus8(&env.lcd, 0, 0, 0xFF);
	advance_cycles(env.avr, 1);

	if (env.lcd.vram[0] != 'Z')
		fail("8-bit E-falling write mismatch: got 0x%02x, want 'Z'",
		     env.lcd.vram[0]);

	teardown_lcd(&env);
}

/* Same-cycle E rise and fall must flush the pending deferred E rise on fall. */
static void
test_same_cycle_e_pulse(void)
{
	struct lcd_env env;
	setup_lcd(&env, 1);

	drive_bus8(&env.lcd, 1, 0, 'S');
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 1);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 0);
	if (env.lcd.vram[0] != 'S')
		fail("same-cycle E pulse lost write: got 0x%02x, want 'S'",
		     env.lcd.vram[0]);

	teardown_lcd(&env);
}

/* Same-cycle E rise before RW rise (e.g. PB5=E before PB6=RW in one PORT write)
 * must read, and lowering RW before E falls must not trigger a spurious write. */
static void
test_same_cycle_e_before_rw_read_and_rw_latch(void)
{
	struct lcd_env env;
	setup_lcd(&env, 1);

	write_byte8(&env, 'Z');
	write_byte8(&env, 'S');
	set_ddram_addr(&env, 0);

	drive_bus8(&env.lcd, 1, 0, 0x00); /* RS=1, RW=0 */
	env.driven_d0_d7 = 0x00;
	env.last_data_out = 0;
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 1);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_RW, 1);
	advance_cycles(env.avr, 1);
	if (env.last_data_out != 'Z' || env.driven_d0_d7 != 'Z')
		fail("same-cycle E-before-RW read failed: data_out=0x%02x pins=0x%02x",
		     env.last_data_out, env.driven_d0_d7);

	drive_bus8(&env.lcd, 1, 0, '!'); /* drop RW before E falls */
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 0);
	advance_cycles(env.avr, 1);
	if (env.lcd.vram[1] != 'S')
		fail("lowering RW before E fall after read triggered spurious write: vram[1]=0x%02x",
		     env.lcd.vram[1]);

	teardown_lcd(&env);
}

/* 3-cycle JMP spanning E rise (+1), pin sample (+2), E fall (+3): deferred E
 * rise must run ahead of queued timers in the same catch-up pass. */
static void
test_multicycle_jmp_read_ordering(void)
{
	struct lcd_env env;
	setup_lcd(&env, 1);

	write_byte8(&env, 'Z');
	set_ddram_addr(&env, 0);

	env.avr->flash[0] = 0x0c; /* JMP 0 (3 cycles) */
	env.avr->flash[1] = 0x94;
	env.avr->flash[2] = 0x00;
	env.avr->flash[3] = 0x00;
	env.avr->pc = 0;
	drive_bus8(&env.lcd, 1, 1, 0x00);
	env.driven_d0_d7 = 0x00;
	struct timer_step jmp_rise = { &env.lcd, 1 };
	struct sample_step jmp_sample = { &env.driven_d0_d7, 0, 0 };
	struct timer_step jmp_fall = { &env.lcd, 0 };
	avr_cycle_timer_register(env.avr, 1, timer_step_cb, &jmp_rise);
	avr_cycle_timer_register(env.avr, 2, sample_step_cb, &jmp_sample);
	avr_cycle_timer_register(env.avr, 3, timer_step_cb, &jmp_fall);
	avr_run(env.avr);
	if (!jmp_sample.called || jmp_sample.sampled != 'Z')
		fail("3-cycle JMP read sampled stale D0..D7: called=%d got=0x%02x want='Z'",
		     jmp_sample.called, jmp_sample.sampled);

	teardown_lcd(&env);
}

/* avr_reset() during an active write (E high, RW=0) must suppress a spurious
 * write when E later falls and preserve clean post-reset writes. */
static void
test_avr_reset_during_active_write(void)
{
	struct lcd_env env;
	setup_lcd(&env, 1);

	drive_bus8(&env.lcd, 1, 0, '!');
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 1);
	advance_cycles(env.avr, 1);
	avr_reset(env.avr);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 0);
	advance_cycles(env.avr, 1);
	if (env.lcd.vram[0] == '!' ||
			hd44780_get_private_flag(&env.lcd, HD44780_PRIV_FLAG_BUSY))
		fail("avr_reset() during active write committed spurious write (vram[0]=0x%02x busy=%d)",
		     env.lcd.vram[0],
		     hd44780_get_private_flag(&env.lcd, HD44780_PRIV_FLAG_BUSY));

	drive_bus8(&env.lcd, 1, 0, 'X');
	strobe_e(env.avr, &env.lcd, 1, 1);
	if (env.lcd.vram[0] != 'X')
		fail("first post-reset write failed: got 0x%02x, want 'X'",
		     env.lcd.vram[0]);

	teardown_lcd(&env);
}

/* avr_reset() while a deferred E-rising timer is pending must resync E state
 * and suppress a spurious write on the subsequent E fall. */
static void
test_avr_reset_with_pending_e_rising(void)
{
	struct lcd_env env;
	setup_lcd(&env, 1);

	drive_bus8(&env.lcd, 1, 0, '!');
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 1);
	avr_reset(env.avr);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 0);
	advance_cycles(env.avr, 1);
	if (env.lcd.vram[0] == '!' ||
			hd44780_get_private_flag(&env.lcd, HD44780_PRIV_FLAG_BUSY))
		fail("avr_reset() with pending E-rising timer caused spurious write (vram[0]=0x%02x)",
		     env.lcd.vram[0]);

	drive_bus8(&env.lcd, 1, 0, 'Y');
	strobe_e(env.avr, &env.lcd, 1, 1);
	if (env.lcd.vram[0] != 'Y')
		fail("post-reset write after pending E-rising failed: got 0x%02x, want 'Y'",
		     env.lcd.vram[0]);

	teardown_lcd(&env);
}

/* Busy flag must persist across multiple 8-bit status reads until the 37 us
 * deadline elapses, staying asserted 1 cycle before and clearing right at it. */
static void
test_8bit_busy_persistence_and_deadline(void)
{
	struct lcd_env env;
	setup_lcd(&env, 1);

	drive_bus8(&env.lcd, 1, 0, 'Z');
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 1);
	advance_cycles(env.avr, 1);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 0);
	avr_cycle_count_t write_cycle = env.avr->cycle;
	if (env.lcd.vram[0] != 'Z')
		fail("8-bit write mismatch: got 0x%02x, want 'Z'",
		     env.lcd.vram[0]);
	if (!hd44780_get_private_flag(&env.lcd, HD44780_PRIV_FLAG_BUSY) ||
			!env.last_busy_irq)
		fail("expected BUSY=1 right after data write");

	avr_cycle_count_t busy_cycles = avr_usec_to_cycles(env.avr, 37);
	for (int poll = 0; poll < 2; poll++) {
		drive_bus8(&env.lcd, 0, 1, 0x00);
		avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 1);
		advance_cycles(env.avr, 1);
		if (!(env.last_data_out & 0x80) || !(env.driven_d0_d7 & 0x80) ||
				!env.last_busy_irq)
			fail("8-bit status poll %d saw BUSY=0 too early (data=0x%02x pins=0x%02x irq=%u)",
			     poll, env.last_data_out, env.driven_d0_d7,
			     env.last_busy_irq);
		avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 0);
		advance_cycles(env.avr, 1);
	}

	/* Advance to 1 cycle before the 37 us deadline: must still be busy */
	if (env.avr->cycle < write_cycle + busy_cycles - 2)
		advance_cycles(env.avr,
				(write_cycle + busy_cycles - 2) - env.avr->cycle);
	drive_bus8(&env.lcd, 0, 1, 0x00);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 1);
	advance_cycles(env.avr, 1);
	if (!(env.last_data_out & 0x80) || !(env.driven_d0_d7 & 0x80) ||
			!env.last_busy_irq)
		fail("status cleared before 37 us deadline (data=0x%02x pins=0x%02x irq=%u)",
		     env.last_data_out, env.driven_d0_d7, env.last_busy_irq);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 0);

	/* Advance to the exact 37 us deadline: BUSY must clear */
	advance_cycles(env.avr, 1);
	if (env.last_busy_irq != 0 ||
			hd44780_get_private_flag(&env.lcd, HD44780_PRIV_FLAG_BUSY))
		fail("BUSY stayed asserted after 37 us deadline (irq=%u)",
		     env.last_busy_irq);
	drive_bus8(&env.lcd, 0, 1, 0x00);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 1);
	advance_cycles(env.avr, 1);
	if (env.last_data_out != 0x01 || env.driven_d0_d7 != 0x01)
		fail("status after busy timer: data=0x%02x pins=0x%02x, want 0x01",
		     env.last_data_out, env.driven_d0_d7);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 0);

	teardown_lcd(&env);
}

/* avr_reset() mid-BUSY must immediately lower IRQ_HD44780_BUSY on an idle bus
 * and let a subsequent status read observe BUSY=0. */
static void
test_avr_reset_mid_busy(void)
{
	struct lcd_env env;
	setup_lcd(&env, 1);

	drive_bus8(&env.lcd, 0, 0, 0x85);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 1);
	advance_cycles(env.avr, 1);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 0);
	if (!hd44780_get_private_flag(&env.lcd, HD44780_PRIV_FLAG_BUSY) ||
			!env.last_busy_irq)
		fail("expected BUSY=1 before avr_reset()");

	avr_reset(env.avr);
	if (env.last_busy_irq != 0 ||
			hd44780_get_private_flag(&env.lcd, HD44780_PRIV_FLAG_BUSY))
		fail("BUSY IRQ/flag stayed asserted after avr_reset() on idle bus");

	drive_bus8(&env.lcd, 0, 1, 0x00);
	env.last_data_out = 0xFF;
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 1);
	advance_cycles(env.avr, 1);
	if (env.last_data_out != 0x05 || env.driven_d0_d7 != 0x05)
		fail("unexpected post-reset status: status=0x%02x pins=0x%02x, want 0x05",
		     env.last_data_out, env.driven_d0_d7);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 0);

	teardown_lcd(&env);
}

/* Multi-bit values on IRQ_HD44780_ALL and single pin IRQs must not spill into
 * adjacent bits of pinstate (e.g. bit 7 or RW/RS spilling into E or D0..D3). */
static void
test_pin_bitmasking(void)
{
	struct lcd_env env;
	setup_lcd(&env, 0);

	avr_raise_irq(env.lcd.irq + IRQ_HD44780_ALL, 0xDF);
	uint16_t want_no_e = (1 << IRQ_HD44780_RS) | (1 << IRQ_HD44780_RW) |
			(0xF << IRQ_HD44780_D4);
	if (env.lcd.pinstate != want_no_e)
		fail("IRQ_HD44780_ALL(0xDF): pinstate=0x%04x, want 0x%04x",
		     env.lcd.pinstate, want_no_e);

	avr_raise_irq(env.lcd.irq + IRQ_HD44780_ALL, 0x00);
	if (env.lcd.pinstate != 0)
		fail("IRQ_HD44780_ALL(0x00): pinstate=0x%04x, want 0x0000",
		     env.lcd.pinstate);

	avr_raise_irq(env.lcd.irq + IRQ_HD44780_RS, 0xFF);
	if (env.lcd.pinstate != (1 << IRQ_HD44780_RS))
		fail("IRQ_HD44780_RS(0xFF): pinstate=0x%04x, want 0x%04x",
		     env.lcd.pinstate, (1 << IRQ_HD44780_RS));
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_RS, 0xFE);
	if (env.lcd.pinstate != 0)
		fail("IRQ_HD44780_RS(0xFE): pinstate=0x%04x, want 0x0000",
		     env.lcd.pinstate);

	teardown_lcd(&env);
}

/* 4-bit DDRAM read via IRQ_HD44780_ALL must drive high and low nibbles on both
 * D4..D7 and IRQ_HD44780_ALL without mutating readpins or clobbering RS/RW/E. */
static void
test_4bit_read_preserves_readpins(void)
{
	struct lcd_env env;
	setup_lcd(&env, 1);

	write_byte8(&env, 'Z');

	/* Switch to 4-bit mode */
	drive_bus8(&env.lcd, 0, 0, 0x20);
	strobe_e(env.avr, &env.lcd, 2, env.busy_wait);

	/* Set DDRAM addr 0 in 4-bit mode (0x8, 0x0) via IRQ_HD44780_ALL */
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_ALL, 0x28);
	advance_cycles(env.avr, 2);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_ALL, 0x08);
	advance_cycles(env.avr, 2);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_ALL, 0x20);
	advance_cycles(env.avr, 2);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_ALL, 0x00);
	advance_cycles(env.avr, env.busy_wait);

	uint16_t ctrl_mask = (1 << IRQ_HD44780_RS) | (1 << IRQ_HD44780_RW) |
			(1 << IRQ_HD44780_E);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_ALL, 0x70); /* RW=1, E=1, RS=1 */
	advance_cycles(env.avr, 2);
	uint32_t d4_d7 = (env.lcd.pinstate >> IRQ_HD44780_D4) & 0xF;
	if (d4_d7 != 0x5 || env.all_irq_state[1] != 0x5)
		fail("4-bit read high nibble: d4_d7=0x%x all=0x%x, want 0x5",
		     d4_d7, env.all_irq_state[1]);
	if ((env.lcd.pinstate & ctrl_mask) != ctrl_mask)
		fail("4-bit read high nibble clobbered control pins: 0x%04x",
		     env.lcd.pinstate);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_ALL, 0x50); /* RW=1, E=0, RS=1 */
	advance_cycles(env.avr, 2);

	avr_raise_irq(env.lcd.irq + IRQ_HD44780_ALL, 0x70); /* RW=1, E=1, RS=1 */
	advance_cycles(env.avr, 2);
	d4_d7 = (env.lcd.pinstate >> IRQ_HD44780_D4) & 0xF;
	if (d4_d7 != 0xA || env.all_irq_state[1] != 0xA)
		fail("4-bit read low nibble: d4_d7=0x%x all=0x%x, want 0xA",
		     d4_d7, env.all_irq_state[1]);
	if ((env.lcd.pinstate & ctrl_mask) != ctrl_mask)
		fail("4-bit read low nibble clobbered control pins: 0x%04x",
		     env.lcd.pinstate);
	if (env.lcd.readpins != 'Z')
		fail("4-bit read mutated readpins: got 0x%02x, want 'Z'",
		     env.lcd.readpins);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_ALL, 0x50);

	teardown_lcd(&env);
}

/* 8-bit DDRAM read must drive all 8 data pins and preserve IRQ_HD44780_ALL
 * high-nibble output. */
static void
test_8bit_read_drives_all_and_data_pins(void)
{
	struct lcd_env env;
	setup_lcd(&env, 1);

	write_byte8(&env, 'Z');
	set_ddram_addr(&env, 0);

	uint32_t all_before = env.all_irq_state[0];
	drive_bus8(&env.lcd, 1, 1, 0x00);
	env.driven_d0_d7 = 0;
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 1);
	advance_cycles(env.avr, 2);
	if (env.last_data_out != 'Z' || env.lcd.readpins != 'Z' ||
			env.driven_d0_d7 != 'Z')
		fail("8-bit DDRAM read mismatch: data_out=0x%02x readpins=0x%02x pins=0x%02x",
		     env.last_data_out, env.lcd.readpins, env.driven_d0_d7);
	if (env.all_irq_state[0] == all_before ||
			env.all_irq_state[1] != ('Z' >> 4))
		fail("8-bit read IRQ_HD44780_ALL mismatch: count=%u->%u val=0x%x",
		     all_before, env.all_irq_state[0], env.all_irq_state[1]);
	avr_raise_irq(env.lcd.irq + IRQ_HD44780_E, 0);

	teardown_lcd(&env);
}

int
main(int argc, char **argv)
{
	tests_init(argc, argv);

	test_4bit_e_falling_write();
	test_8bit_e_falling_write_and_rs_latch();
	test_same_cycle_e_pulse();
	test_same_cycle_e_before_rw_read_and_rw_latch();
	test_multicycle_jmp_read_ordering();
	test_avr_reset_during_active_write();
	test_avr_reset_with_pending_e_rising();
	test_8bit_busy_persistence_and_deadline();
	test_avr_reset_mid_busy();
	test_pin_bitmasking();
	test_4bit_read_preserves_readpins();
	test_8bit_read_drives_all_and_data_pins();

	tests_success();
	return 0;
}
