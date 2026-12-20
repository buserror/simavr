#include "tests.h"

int main(int argc, char **argv) {
	tests_init(argc, argv);
	tests_assert_uart_receive("atmega88_timer_async_comp.axf", 2000000,
				  "periods 64 early 0\r\n", '0');
	tests_success();
	return 0;
}
