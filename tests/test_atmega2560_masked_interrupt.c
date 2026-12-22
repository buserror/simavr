#include "tests.h"

int main(int argc, char **argv) {
	static const char *expected = "-T--T-FI--\r\n";

	tests_init(argc, argv);
	tests_assert_uart_receive("atmega2560_masked_interrupt.axf", 10000000,
							  expected, '0');
	tests_success();
	return 0;
}
