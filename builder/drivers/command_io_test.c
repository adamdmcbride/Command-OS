// SPDX-License-Identifier: GPL-2.0
#include <assert.h>
#include <stdio.h>
#include "command_io.c"

int main(void)
{
	const u32 clocks[] = {0, 1, 399999, 25000000, 100000000, UINT32_MAX};
	for (unsigned k = 0; k < sizeof clocks / sizeof clocks[0]; ++k) {
		u32 hz = clocks[k];
		for (unsigned i = 1; i <= 2050; ++i) {
			u64 threshold = ((u64)hz + 1) * i;
			for (u64 src = threshold - 1; src <= threshold + 1; ++src) {
				u32 d = 1;
				while (d <= 1024 && src / d > hz)
					++d;
				assert(command_sd_div(src, hz, 1) == (d > 1024 ? 0 : d));
				d = src <= hz ? 1 : 2;
				while (d < 2046 && src / d > hz)
					d += 2;
				assert(command_sd_div(src, hz, 0) == d);
			}
		}
	}
	assert(!command_zs_scale(0) && !command_zs_scale(1) && !command_zs_scale(4097));
	for (u32 n = 2; n <= 4096; ++n)
		for (u32 i = 1; i < n; ++i)
			assert((10ULL * i * command_zs_scale(n) >> 32) == 10 * i / n);
	puts("Command Pi clock and compressed memory arithmetic passed");
	return 0;
}
