// SPDX-License-Identifier: GPL-2.0
//! Parallel first touch for large, fully overwritten CPU buffers.
//! Callers must opt in only if another core is available. No helper is
//! retained after the operation. Small and single-core work stays serial.
use std::{
    mem::{size_of, size_of_val, MaybeUninit},
    thread,
};

const MIN_BYTES: usize = 8 << 20;

fn write<T: Copy, F: Fn(usize) -> T>(dst: &mut [MaybeUninit<T>], offset: usize, f: &F) {
    for (i, slot) in dst.iter_mut().enumerate() {
        slot.write(f(offset + i));
    }
}

/// f must be independent of invocation order. The bool reports whether a
/// helper actually ran, including a failed spawn falling back to serial.
pub fn generate<T: Copy + Send, F: Fn(usize) -> T + Sync>(
    len: usize,
    spare_core: bool,
    f: F,
) -> (Vec<T>, bool) {
    let mut result = Vec::<T>::with_capacity(len);
    let dst = &mut result.spare_capacity_mut()[..len];
    let mut assisted = false;
    if spare_core && size_of::<T>() != 0 && size_of_val(dst) >= MIN_BYTES {
        let (left, right) = dst.split_at_mut(len / 2);
        let half = left.len();
        assisted = thread::scope(|s| {
            match thread::Builder::new().spawn_scoped(s, || write(right, half, &f)) {
                Ok(worker) => {
                    write(left, 0, &f);
                    if let Err(panic) = worker.join() {
                        std::panic::resume_unwind(panic);
                    }
                    true
                }
                Err(_) => false,
            }
        });
    }
    if !assisted {
        write(dst, 0, &f);
    }
    // SAFETY: the allocation holds at least len entries. Each entry was
    // written by one completed slice traversal. Panics return before set_len.
    unsafe {
        result.set_len(len);
    }
    (result, assisted)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn edges() {
        for n in [
            0,
            1,
            31,
            65535,
            MIN_BYTES / 8 - 1,
            MIN_BYTES / 8,
            MIN_BYTES / 8 + 1,
        ] {
            for parallel in [false, true] {
                let (v, used) = generate(n, parallel, |i| (i as u64).wrapping_mul(117));
                assert_eq!(n, v.len());
                assert_eq!(used, parallel && n >= MIN_BYTES / 8);
                assert!(v.iter().enumerate().all(|(i, x)| *x == i as u64 * 117));
            }
        }
        let (empty, used) = generate(23, true, |_| ());
        assert_eq!(empty.len(), 23);
        assert!(!used);
    }
    #[test]
    fn failure_before_publication() {
        for bad in [5, MIN_BYTES / 8 - 1] {
            assert!(
                std::panic::catch_unwind(|| generate(MIN_BYTES / 8, true, |i| {
                    assert_ne!(i, bad);
                    i as u64
                }))
                .is_err()
            );
        }
    }
}
