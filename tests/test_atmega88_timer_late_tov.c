#include "tests.h"

int main(int argc, char **argv) {
	tests_init(argc, argv);
	tests_assert_uart_receive("atmega88_timer_late_tov.axf", 1000000,
				  "ovf 32 comp 32\r\n", '0');
	tests_success();
	return 0;
}
