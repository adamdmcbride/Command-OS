// SPDX-License-Identifier: GPL-2.0
//! One fresh process per sample. CPU diagnostic only.
#![cfg(all(target_os = "linux", target_arch = "aarch64"))]
mod dense;
use std::{hint::black_box, time::Instant};
const N: usize = 1 << 21;
const SUM: u64 = (N * (N - 1) / 2) as u64;
unsafe extern "C" {
    fn getrusage(who: i32, usage: *mut [i64; 18]) -> i32;
    fn clock_gettime(clock: i32, ts: *mut [i64; 2]) -> i32;
}
// Linux ARM64 LP64 rusage: two timeval pairs followed by 14 longs.
fn stats() -> (i64, i64, i64) {
    let mut data = [0; 18];
    let mut t = [0; 2];
    // RUSAGE_SELF and CLOCK_PROCESS_CPUTIME_ID include the helper.
    assert_eq!(unsafe { getrusage(0, &mut data) }, 0);
    assert_eq!(unsafe { clock_gettime(2, &mut t) }, 0);
    (t[0] * 1000000000 + t[1], data[8], data[9])
}
fn main() {
    let args = std::env::args().skip(1).collect::<Vec<_>>();
    assert_eq!(args.len(), 1);
    let split = match args[0].as_str() {
        "serial" => false,
        "split" => true,
        _ => panic!("mode"),
    };
    let avail = std::thread::available_parallelism().unwrap().get();
    assert!(avail >= 2);
    let _ = stats();
    let old = stats();
    let start = Instant::now();
    let (data, used) = if split {
        dense::generate(N, true, |n| n as u64)
    } else {
        ((0..N as u64).collect::<Vec<_>>(), false)
    };
    let v = black_box(&data);
    let fill = start.elapsed().as_nanos();
    let new = stats();
    assert_eq!(used, split);
    assert_eq!(v.len(), N);
    assert!(new.0 > old.0 && new.1 > old.1 && new.2 == old.2);
    assert!(v.iter().enumerate().all(|(i, &v)| i as u64 == v));
    let mut ns = [[0u128; 4]; 2];
    for r in 0..4 {
        for j in 0..2 {
            let k = (r + j) % 2;
            let a = black_box(v);
            let begin = Instant::now();
            let sum: u64 = if k == 0 {
                a.iter().sum()
            } else {
                (0..N).map(|i| a[(i * 4051) & (N - 1)]).sum()
            };
            black_box(sum);
            ns[k][r] = begin.elapsed().as_nanos();
            assert_eq!(sum, SUM);
            assert_ne!(ns[k][r], 0);
        }
    }
    assert_eq!(stats().2, new.2);
    assert!(start.elapsed().as_secs() < 8);
    let med = |mut samples: [u128; 4]| {
        samples.sort_unstable();
        (samples[1] + samples[2]) / 2
    };
    println!(
        "{} {} {} {} {} {} {} {} {}",
        args[0],
        avail,
        fill,
        new.0 - old.0,
        new.1 - old.1,
        med(ns[0]),
        med(ns[1]),
        N,
        SUM
    );
}
