#include "tests.h"

int main(int argc, char **argv) {
	tests_init(argc, argv);
	switch (tests_init_and_run_test("atmega328p_timer1_ctc_icr.axf", 100000)) {
	case LJR_CYCLE_TIMER:
		fail("Timer1 in CTC with ICR1 as TOP did not count as expected.");
	case LJR_SPECIAL_DEINIT:
		break;
	default:
		fail("Error in test case: Should never reach this.");
	}
	// Ten periods of 1000 cycles, then ten of 2000
	tests_assert_cycles_between(30000, 31000);
	tests_success();
	return 0;
}
