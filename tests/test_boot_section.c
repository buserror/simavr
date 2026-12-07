/*
	test_boot_section.c

	Boot section start and reset vector from BOOTSZ and BOOTRST, against
	the datasheets' "Boot Size Configuration" tables.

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
#include "sim_avr.h"

static void
put_word(avr_t * avr, avr_flashaddr_t addr, uint16_t w)
{
	avr->flash[addr] = w & 0xff;
	avr->flash[addr + 1] = w >> 8;
}

static avr_t *
make_mega328p_boot(int bootrst_programmed)
{
	avr_t * avr = avr_make_mcu_by_name("atmega328p");
	avr_init(avr);
	avr->fuse[AVR_FUSE_HIGH] &= ~((1 << AVR_FUSE_BOOTRST) | AVR_FUSE_BOOTSZ_MASK);
	avr->fuse[AVR_FUSE_HIGH] |= 1 << AVR_FUSE_BOOTSZ0;
	if (!bootrst_programmed)
		avr->fuse[AVR_FUSE_HIGH] |= 1 << AVR_FUSE_BOOTRST;
	avr->reset_pc = 0;
	avr_reset(avr);
	if (avr->boot_start != 0x7800)
		fail("expected boot_start 7800, got %04x", avr->boot_start);
	return avr;
}

static void
assert_spurious_pc0(avr_t * avr, const char * label)
{
	if (avr->trace_data) {
		if (avr->state != cpu_Crashed)
			fail("%s did not crash under trace: state %d pc %04x",
					label, avr->state, avr->pc);
	} else {
		if (avr->state != cpu_Running || avr->pc != 0x0002)
			fail("%s failed without trace: state %d pc %04x",
					label, avr->state, avr->pc);
	}
}

static void
test_boot_handoff(void)
{
	avr_t * avr;

	/* jmp 0 from boot section */
	avr = make_mega328p_boot(1);
	put_word(avr, 0x0000, 0x0000);	/* nop */
	put_word(avr, 0x7800, 0x940c);	/* jmp 0 */
	put_word(avr, 0x7802, 0x0000);
	avr_run(avr);
	avr_run(avr);
	if (avr->state != cpu_Running || avr->pc != 0x0002)
		fail("jmp 0 boot handoff failed: state %d pc %04x", avr->state, avr->pc);
	avr_terminate(avr);

	/* jmp 0 across internal run_one_again loop */
	avr = make_mega328p_boot(1);
	put_word(avr, 0x0000, 0x0000);	/* nop */
	put_word(avr, 0x7800, 0x940c);	/* jmp 0 (3 cycles) */
	put_word(avr, 0x7802, 0x0000);
	avr->run_cycle_count = 4;
	avr->run_cycle_limit = 4;
	avr_run(avr);
	if (avr->state != cpu_Running || avr->pc != 0x0002)
		fail("jmp 0 multi-cycle boot handoff failed: state %d pc %04x",
				avr->state, avr->pc);
	avr_terminate(avr);

	/* ijmp (Z = 0) from boot section */
	avr = make_mega328p_boot(1);
	put_word(avr, 0x0000, 0x0000);	/* nop */
	put_word(avr, 0x7800, 0x9409);	/* ijmp */
	avr_run(avr);
	avr_run(avr);
	if (avr->state != cpu_Running || avr->pc != 0x0002)
		fail("ijmp boot handoff failed: state %d pc %04x", avr->state, avr->pc);
	avr_terminate(avr);

	/* ret with 0 on stack from boot section */
	avr = make_mega328p_boot(1);
	put_word(avr, 0x0000, 0x0000);	/* nop */
	put_word(avr, 0x7800, 0x921f);	/* push r1 (0) */
	put_word(avr, 0x7802, 0x921f);	/* push r1 (0) */
	put_word(avr, 0x7804, 0x9508);	/* ret */
	for (int i = 0; i < 4; i++)
		avr_run(avr);
	if (avr->state != cpu_Running || avr->pc != 0x0002)
		fail("ret boot handoff failed: state %d pc %04x", avr->state, avr->pc);
	avr_terminate(avr);

	/* rjmp wraparound from end of boot section to 0 */
	avr = make_mega328p_boot(1);
	put_word(avr, 0x0000, 0x0000);	/* nop */
	put_word(avr, 0x7800, 0x940c);	/* jmp 0x7ffe */
	put_word(avr, 0x7802, 0x3fff);
	put_word(avr, 0x7ffe, 0xc000);	/* rjmp .+0 -> wraps to 0 */
	for (int i = 0; i < 3; i++)
		avr_run(avr);
	if (avr->state != cpu_Running || avr->pc != 0x0002)
		fail("rjmp wrap boot handoff failed: state %d pc %04x",
				avr->state, avr->pc);
	avr_terminate(avr);

	/* rcall wraparound from end of boot section to 0 (o == 0) */
	avr = make_mega328p_boot(1);
	put_word(avr, 0x0000, 0x0000);	/* nop */
	put_word(avr, 0x7800, 0x940c);	/* jmp 0x7ffe */
	put_word(avr, 0x7802, 0x3fff);
	put_word(avr, 0x7ffe, 0xd000);	/* rcall .+0 -> wraps to 0 */
	for (int i = 0; i < 3; i++)
		avr_run(avr);
	if (avr->state != cpu_Running || avr->pc != 0x0002)
		fail("rcall wrap boot handoff failed: state %d pc %04x",
				avr->state, avr->pc);
	avr_terminate(avr);

	/* boot jmp 0 interrupted by nested app ISRs (depth 2) must survive both retis */
	{
		avr_int_vector_t outer = {
			.vector = 30,	/* unused synthetic vector (byte addr 0x0078) */
			.enable = AVR_IO_REGBIT(0x3e, 0),	/* GPIOR0 bit 0 (data addr 0x3e) */
		};
		avr_int_vector_t inner = {
			.vector = 32,	/* unused synthetic vector (byte addr 0x0080) */
			.enable = AVR_IO_REGBIT(0x3e, 1),	/* GPIOR0 bit 1 (data addr 0x3e) */
		};
		avr = make_mega328p_boot(1);
		put_word(avr, 0x0000, 0x0000);	/* nop */
		put_word(avr, 0x0078, 0x9478);	/* outer ISR (vec 30): sei */
		put_word(avr, 0x007a, 0x0000);	/* nop (takes inner ISR after) */
		put_word(avr, 0x007c, 0x9518);	/* outer reti */
		put_word(avr, 0x0080, 0x9518);	/* inner ISR (vec 32): reti */
		put_word(avr, 0x7800, 0x940c);	/* jmp 0 */
		put_word(avr, 0x7802, 0x0000);
		avr_register_vector(avr, &outer);
		avr_register_vector(avr, &inner);
		avr_regbit_set(avr, outer.enable);
		avr_regbit_set(avr, inner.enable);
		avr_regbit_clear(avr, avr->ivsel);
		avr->sreg[S_I] = 1;
		avr_raise_interrupt(avr, &outer);
		avr_run(avr);	/* jmp 0 + service outer ISR -> pc = 0x0078 */
		if (avr->state != cpu_Running || avr->pc != 0x0078)
			fail("outer ISR did not preempt boot jmp 0: state %d pc %04x",
					avr->state, avr->pc);
		avr_raise_interrupt(avr, &inner);
		avr_run(avr);	/* sei -> pc = 0x007a */
		avr_run(avr);	/* nop + service inner ISR -> pc = 0x0080 */
		if (avr->state != cpu_Running || avr->pc != 0x0080)
			fail("inner ISR did not preempt outer ISR: state %d pc %04x",
					avr->state, avr->pc);
		avr_run(avr);	/* inner reti -> pc = 0x007c */
		if (avr->state != cpu_Running || avr->pc != 0x007c)
			fail("inner reti did not resume outer ISR: state %d pc %04x",
					avr->state, avr->pc);
		avr_run(avr);	/* outer reti -> pc = 0x0000 */
		if (avr->state != cpu_Running || avr->pc != 0x0000)
			fail("outer reti did not return to PC 0: state %d pc %04x",
					avr->state, avr->pc);
		avr_run(avr);	/* nop at 0x0000 */
		if (avr->state != cpu_Running || avr->pc != 0x0002)
			fail("nested ISRs preempting boot jmp 0 failed: state %d pc %04x",
					avr->state, avr->pc);
		avr_terminate(avr);
	}

	/* spurious app jmp 0 interrupted by a boot ISR (IVSEL=1) must still crash */
	{
		avr_int_vector_t vec = {
			.vector = 30,	/* unused synthetic vector (boot addr 0x7878) */
			.enable = AVR_IO_REGBIT(0x3e, 0),	/* GPIOR0 bit 0 (data addr 0x3e) */
		};
		avr = make_mega328p_boot(0);
		put_word(avr, 0x0000, 0x0000);	/* nop */
		put_word(avr, 0x0002, 0x940c);	/* jmp 0 */
		put_word(avr, 0x0004, 0x0000);
		put_word(avr, 0x7878, 0x9518);	/* reti at boot vector 30 */
		avr_run(avr);	/* nop at 0x0000 -> pc = 0x0002 */
		avr_register_vector(avr, &vec);
		avr_regbit_set(avr, vec.enable);
		avr_regbit_set(avr, avr->ivsel);
		avr->sreg[S_I] = 1;
		avr_raise_interrupt(avr, &vec);
		avr_run(avr);	/* app jmp 0 + service boot ISR -> pc = 0x7878 */
		if (avr->state != cpu_Running || avr->pc != 0x7878)
			fail("boot ISR did not preempt app jmp 0: state %d pc %04x",
					avr->state, avr->pc);
		avr_run(avr);	/* reti -> pc = 0x0000 */
		avr_run(avr);	/* spurious pc = 0 */
		assert_spurious_pc0(avr, "spurious app jmp 0 interrupted by boot ISR");
		avr_terminate(avr);
	}

	/* unsupported eijmp in boot section on atmega328p must not excuse PC 0 */
	avr = make_mega328p_boot(1);
	put_word(avr, 0x0000, 0x0000);	/* nop */
	put_word(avr, 0x7800, 0x9419);	/* eijmp (invalid: no EIND on atmega328p) */
	avr_run(avr);	/* invalid eijmp -> pc = 0 */
	avr_run(avr);	/* PC 0 without valid handoff */
	assert_spurious_pc0(avr, "unsupported eijmp in boot section");
	avr_terminate(avr);

	/* spurious ijmp 0 from boot_start - 2 (0x77fe) must still crash under trace */
	avr = make_mega328p_boot(0);
	put_word(avr, 0x0000, 0x940c);	/* jmp 0x77fe (word addr 0x3bff) */
	put_word(avr, 0x0002, 0x3bff);
	put_word(avr, 0x77fe, 0x9409);	/* ijmp (Z = 0) at boot_start - 2 */
	avr_run(avr);	/* jmp 0x77fe */
	put_word(avr, 0x0000, 0x0000);	/* nop */
	avr_run(avr);	/* ijmp -> pc = 0 */
	avr_run(avr);	/* spurious pc = 0 */
	assert_spurious_pc0(avr, "spurious ijmp 0 at boot_start - 2");
	avr_terminate(avr);

	/* spurious branch to 0 in app after a valid boot handoff must still crash */
	avr = make_mega328p_boot(1);
	put_word(avr, 0x7800, 0x940c);	/* jmp 0 */
	put_word(avr, 0x7802, 0x0000);
	put_word(avr, 0x0000, 0x9418);	/* sez */
	put_word(avr, 0x0002, 0xf3f1);	/* breq .-4 (to 0x0000) */
	avr_run(avr);	/* jmp 0 */
	avr_run(avr);	/* sez at 0 */
	if (avr->state != cpu_Running || avr->pc != 0x0002)
		fail("boot handoff before app breq failed: state %d pc %04x",
				avr->state, avr->pc);
	avr_run(avr);	/* breq .-4 -> pc = 0 */
	avr_run(avr);	/* spurious pc = 0 */
	assert_spurious_pc0(avr, "spurious app breq 0 after boot handoff");
	avr_terminate(avr);

	/* part without a boot section (boot_start == 0) must still crash */
	avr = avr_make_mcu_by_name("atmega48");
	avr_init(avr);
	if (avr->boot_start != 0)
		fail("atmega48 unexpectedly has boot_start %04x", avr->boot_start);
	put_word(avr, 0x0000, 0x0000);	/* nop */
	put_word(avr, 0x0002, 0xcffe);	/* rjmp .-4 (to 0x0000) */
	avr_run(avr);
	avr_run(avr);
	avr_run(avr);
	assert_spurious_pc0(avr, "spurious rjmp 0 on part without boot section");
	avr_terminate(avr);
}

static const struct {
	const char *	mmcu;
	uint8_t			fuse;
	uint32_t		start[4];
} parts[] = {
	{ "atmega88",	AVR_FUSE_EXT, { 0x1800, 0x1c00, 0x1e00, 0x1f00 } },
	{ "atmega168",	AVR_FUSE_EXT, { 0x3800, 0x3c00, 0x3e00, 0x3f00 } },
	{ "atmega328p",	AVR_FUSE_HIGH, { 0x7000, 0x7800, 0x7c00, 0x7e00 } },
	{ "atmega328pb", AVR_FUSE_HIGH, { 0x7000, 0x7800, 0x7c00, 0x7e00 } },
	{ "at90usb82",	AVR_FUSE_HIGH, { 0x1000, 0x1800, 0x1c00, 0x1e00 } },
	{ "atmega8u2",	AVR_FUSE_HIGH, { 0x1000, 0x1800, 0x1c00, 0x1e00 } },
	{ "at90usb162",	AVR_FUSE_HIGH, { 0x3000, 0x3800, 0x3c00, 0x3e00 } },
	{ "atmega16u2",	AVR_FUSE_HIGH, { 0x3000, 0x3800, 0x3c00, 0x3e00 } },
	{ "atmega32u2",	AVR_FUSE_HIGH, { 0x7000, 0x7800, 0x7c00, 0x7e00 } },
	{ "atmega16u4",	AVR_FUSE_HIGH, { 0x3000, 0x3800, 0x3c00, 0x3e00 } },
	{ "atmega32u4",	AVR_FUSE_HIGH, { 0x7000, 0x7800, 0x7c00, 0x7e00 } },
	{ "atmega2560",	AVR_FUSE_HIGH, { 0x3e000, 0x3f000, 0x3f800, 0x3fc00 } },
	{ "atmega8",	AVR_FUSE_HIGH, { 0x1800, 0x1c00, 0x1e00, 0x1f00 } },
	{ "atmega16",	AVR_FUSE_HIGH, { 0x3800, 0x3c00, 0x3e00, 0x3f00 } },
	{ "atmega32",	AVR_FUSE_HIGH, { 0x7000, 0x7800, 0x7c00, 0x7e00 } },
	{ "atmega164",	AVR_FUSE_HIGH, { 0x3800, 0x3c00, 0x3e00, 0x3f00 } },
	{ "atmega324",	AVR_FUSE_HIGH, { 0x7000, 0x7800, 0x7c00, 0x7e00 } },
	{ "atmega644",	AVR_FUSE_HIGH, { 0xe000, 0xf000, 0xf800, 0xfc00 } },
	{ "atmega1284",	AVR_FUSE_HIGH, { 0x1e000, 0x1f000, 0x1f800, 0x1fc00 } },
	{ "atmega128",	AVR_FUSE_HIGH, { 0x1e000, 0x1f000, 0x1f800, 0x1fc00 } },
	{ "atmega1280",	AVR_FUSE_HIGH, { 0x1e000, 0x1f000, 0x1f800, 0x1fc00 } },
	{ "atmega1281",	AVR_FUSE_HIGH, { 0x1e000, 0x1f000, 0x1f800, 0x1fc00 } },
	{ "atmega128rfa1", AVR_FUSE_HIGH, { 0x1e000, 0x1f000, 0x1f800, 0x1fc00 } },
	{ "atmega128rfr2", AVR_FUSE_HIGH, { 0x1e000, 0x1f000, 0x1f800, 0x1fc00 } },
	{ "atmega16m1",	AVR_FUSE_HIGH, { 0x3000, 0x3800, 0x3c00, 0x3e00 } },
	{ "atmega64m1",	AVR_FUSE_HIGH, { 0xe000, 0xf000, 0xf800, 0xfc00 } },
};

int main(int argc, char **argv) {
	tests_init(argc, argv);
	for (int i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
		avr_t * avr = avr_make_mcu_by_name(parts[i].mmcu);
		avr_init(avr);
		if (avr->pc)
			fail("%s: reset at %04x", parts[i].mmcu, avr->pc);
		for (int bootsz = 0; bootsz < 4; bootsz++)
			for (int bootrst = 0; bootrst < 2; bootrst++) {
				uint8_t * fuse = &avr->fuse[parts[i].fuse];
				*fuse &= ~((1 << AVR_FUSE_BOOTRST) | AVR_FUSE_BOOTSZ_MASK);
				*fuse |= bootsz << AVR_FUSE_BOOTSZ0;
				if (bootrst)
					*fuse |= 1 << AVR_FUSE_BOOTRST;
				avr->reset_pc = 0;
				avr_reset(avr);
				uint32_t start = parts[i].start[bootsz];
				if (avr->boot_start != start || avr->pc != (bootrst ? 0 : start))
					fail("%s: BOOTSZ %d BOOTRST %d, boot section %05x, reset at %05x",
							parts[i].mmcu, bootsz, bootrst, avr->boot_start, avr->pc);
			}
		avr->reset_pc = 0x100;
		avr_reset(avr);
		if (avr->pc != 0x100)
			fail("%s: reset at %05x, not at reset_pc", parts[i].mmcu, avr->pc);
		avr_terminate(avr);
	}
	test_boot_handoff();
	tests_success();
	return 0;
}
