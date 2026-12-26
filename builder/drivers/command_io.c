// SPDX-License-Identifier: GPL-2.0
#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <stdint.h>
typedef uint32_t u32;
typedef uint64_t u64;
#endif

u32 command_sd_div(u64 source, u32 requested, u32 programmable);
u32 command_zs_scale(u32 capacity);

u32 command_sd_div(u64 source, u32 requested, u32 programmable)
{
	/* floor(source / divider) must be at most the requested clock. */
	u64 prior = source / ((u64)requested + 1);

	if (programmable)
		return prior < 1024 ? (u32)prior + 1 : 0;
	if (!prior)
		return 1;
	if (prior >= 2046)
		return 2046;
	return ((u32)prior | 1) + 1;
}

u32 command_zs_scale(u32 capacity)
{
	if (capacity < 2 || capacity > 4096)
		return 0;
	return (~(u32)0 / capacity) + 1;
}
