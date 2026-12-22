// SPDX-License-Identifier: GPL-2.0
//! ARM64 Pi 5 integer helpers for the built-in SD host and compressed memory.
#![cfg_attr(not(CONFIG_RUST), no_std)]

use core::num::{NonZeroU32, NonZeroU64};

/// Return the real divider. Zero requests a retry using the base clock.
/// The SDHCI source uses floor(source / divider) <= requested, so the
/// minimum divider is floor(source / (requested + 1)) + 1.
#[unsafe(no_mangle)]
pub extern "C" fn command_sd_div(source: u64, requested: u32, programmable: u32) -> u32 {
    let Some(limit) = NonZeroU64::new(u64::from(requested) + 1) else {
        return 0;
    };
    let previous = source / limit;
    if programmable != 0 {
        return if previous < 1024 {
            previous as u32 + 1
        } else {
            0
        };
    }
    if previous == 0 {
        return 1;
    }
    if previous >= 2046 {
        return 2046;
    }
    (previous as u32 | 1) + 1
}

/// Build a multiplier once per zsmalloc class. The fractional excess is
/// less than 1/2^32. For n <= 4096 and 0 < i < n, 10*i*n < 2^32,
/// so multiplying 10*i cannot round a fractional quotient up to an integer.
/// Zero selects the original division for unsupported capacities.
#[unsafe(no_mangle)]
pub extern "C" fn command_zs_scale(capacity: u32) -> u32 {
    if !(2..=4096).contains(&capacity) {
        return 0;
    }
    let Some(n) = NonZeroU32::new(capacity) else {
        return 0;
    };
    (u32::MAX / n) + 1
}
