// SPDX-License-Identifier: GPL-2.0
//! AArch64 Linux, ordinary private CPU buffers only.
//! Pair non-temporal access hints with full-line chunks and a scalar tail.
//! This is an opt-in experiment. It does not change page policy.
use std::arch::{aarch64::*, asm};

/// Fill in index order. A panic in f drops a length-zero Vec<u64>.
pub fn generate(len: usize, f: impl Fn(usize) -> u64) -> Vec<u64> {
    let mut v = Vec::with_capacity(len);
    let dst = &mut v.spare_capacity_mut()[..len];
    let mut i = 0;
    let mut blocks = dst.chunks_exact_mut(8);
    for block in &mut blocks {
        // SAFETY: Every block contains eight exclusively owned slots.
        // The pair stores write 32 bytes each. AArch64 Linux supports
        // unaligned vector accesses to ordinary cacheable user memory.
        let lanes: [u64; 8] = std::array::from_fn(|j| f(i + j));
        unsafe {
            let a = vld1q_u64(lanes.as_ptr());
            let b = vld1q_u64(lanes.as_ptr().add(2));
            let c = vld1q_u64(lanes.as_ptr().add(4));
            let d = vld1q_u64(lanes.as_ptr().add(6));
            asm!(
                "stnp {a:q}, {b:q}, [{ptr}]",
                "stnp {c:q}, {d:q}, [{ptr}, #32]",
                ptr=in(reg) block.as_mut_ptr(),
                a=in(vreg) a,b=in(vreg) b,c=in(vreg) c,d=in(vreg) d,
                options(nostack,preserves_flags)
            );
        }
        i += 8;
    }
    for item in blocks.into_remainder() {
        item.write(f(i));
        i += 1;
    }
    // SAFETY: The two stores above and remainder loop cover 0..len.
    unsafe { v.set_len(len) }
    v
}

/// Sum in four independent NEON accumulators, wrapping modulo 2^64.
pub fn sum(input: &[u64]) -> u64 {
    let mut blocks = input.chunks_exact(8);
    // SAFETY: Linux ARM64 has the baseline Advanced SIMD extension.
    // Each shared block supplies all 64 bytes read. Outputs are distinct
    // registers and the compiler is told this code reads memory.
    let total = unsafe {
        let mut lanes = [vdupq_n_u64(0); 4];
        for block in &mut blocks {
            let (a, b, c, d): (uint64x2_t, uint64x2_t, uint64x2_t, uint64x2_t);
            asm!(
                "ldnp {a:q}, {b:q}, [{ptr}]",
                "ldnp {c:q}, {d:q}, [{ptr}, #32]",
                ptr=in(reg) block.as_ptr(),
                a=out(vreg) a,b=out(vreg) b,c=out(vreg) c,d=out(vreg) d,
                options(readonly,nostack,preserves_flags)
            );
            for (acc, v) in lanes.iter_mut().zip([a, b, c, d]) {
                *acc = vaddq_u64(*acc, v);
            }
        }
        vaddvq_u64(vaddq_u64(
            vaddq_u64(lanes[0], lanes[1]),
            vaddq_u64(lanes[2], lanes[3]),
        ))
    };
    blocks
        .remainder()
        .iter()
        .copied()
        .fold(total, u64::wrapping_add)
}

#[test]
fn offsets_tails_and_overflow() {
    for len in (0..130).chain([255, 256, 257, 1023, 1024, 1025, 8193, 2097152]) {
        let f = |i: usize| {
            (i as u64)
                .wrapping_mul(0x9e3779b97f4a7c15)
                .rotate_right((i & 63) as u32)
        };
        let v = generate(len, f);
        assert_eq!(v, (0..len).map(f).collect::<Vec<_>>());
        for first in 0..=len.min(7) {
            let src = &v[first..];
            assert_eq!(sum(src), src.iter().copied().fold(0, u64::wrapping_add));
        }
    }
}

#[test]
fn panic_during_initialization() {
    for stop in [0, 5, 7, 8, 14, 15, 16, 18] {
        assert!(std::panic::catch_unwind(|| generate(19, |i| {
            assert_ne!(i, stop);
            i as u64
        }))
        .is_err());
    }
}
