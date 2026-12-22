// SPDX-License-Identifier: GPL-2.0
//! Linux ARM64 only. Each pair of workers exits before the next trial.
#![cfg(all(target_os = "linux", target_arch = "aarch64"))]
use std::{
    env,
    mem::size_of,
    sync::mpsc::{sync_channel, Receiver},
    thread,
    time::{Duration, Instant},
};

type Mask = [u64; 16];
const N: usize = 2048;
const WARM: usize = 128;
const ORDER: [bool; 8] = [false, true, true, false, true, false, false, true];

unsafe extern "C" {
    fn sched_getaffinity(pid: i32, size: usize, mask: *mut Mask) -> i32;
    fn sched_setaffinity(pid: i32, size: usize, mask: *const Mask) -> i32;
    fn sched_getcpu() -> i32;
    fn clock_gettime(clock: i32, ts: *mut [i64; 2]) -> i32;
}

fn allowed() -> Mask {
    let mut mask = [0; 16];
    // pid 0 specifies this thread. All buffers here have exactly the length passed.
    assert_eq!(
        unsafe { sched_getaffinity(0, size_of::<Mask>(), &mut mask) },
        0
    );
    mask
}
fn cpu() -> usize {
    usize::try_from(unsafe { sched_getcpu() }).unwrap()
}
fn cpu_ns() -> u64 {
    let mut t = [0; 2];
    // CLOCK_THREAD_CPUTIME_ID, Linux LP64 timespec.
    assert_eq!(unsafe { clock_gettime(3, &mut t) }, 0);
    u64::try_from(t[0] * 1_000_000_000 + t[1]).unwrap()
}
fn members(m: &Mask) -> impl Iterator<Item = usize> + '_ {
    (0..m.len() * 64).filter(|i| m[i / 64] & (1u64 << (i % 64)) != 0)
}
fn pair(mask: &Mask) -> Option<[usize; 2]> {
    // Prefer the two highest allowed cores. Never expand an affinity mask.
    let mut it = members(mask);
    let a = it.next()?;
    let mut pair = [a, it.next()?];
    for id in it {
        pair = [pair[1], id];
    }
    Some(pair)
}
fn position(base: &Mask, id: Option<usize>) -> Mask {
    assert_eq!(allowed(), *base);
    let Some(id) = id else { return *base };
    assert!(members(base).any(|x| x == id));
    let mut only = [0; 16];
    only[id / 64] = 1u64 << (id % 64);
    // Only the calling worker is affected. No subsequent children.
    assert_eq!(unsafe { sched_setaffinity(0, size_of::<Mask>(), &only) }, 0);
    assert_eq!(allowed(), only);
    assert_eq!(cpu(), id);
    only
}
fn get(rx: &Receiver<u64>, deadline: Instant) -> u64 {
    rx.recv_timeout(
        deadline
            .checked_duration_since(Instant::now())
            .unwrap()
            .min(Duration::from_secs(1)),
    )
    .unwrap()
}
fn run(mask: &Mask, targets: Option<[usize; 2]>, deadline: Instant, trial: usize) {
    let (tx, rx) = sync_channel::<u64>(1);
    let (back, ack) = sync_channel::<u64>(1);
    thread::scope(|scope| {
        let responder = scope.spawn(move || {
            let own = position(mask, targets.map(|p| p[1]));
            let mut before = 0;
            let mut first = 0;
            for seq in 0..WARM + N {
                if seq == WARM {
                    first = cpu();
                    before = cpu_ns();
                }
                let got = get(&rx, deadline);
                assert_eq!(got, seq as u64);
                back.try_send(!got).unwrap();
            }
            let elapsed = cpu_ns() - before;
            assert_eq!(own, allowed());
            (first, cpu(), elapsed)
        });
        let initiator = scope.spawn(move || {
            let own = position(mask, targets.map(|p| p[0]));
            let mut samples = [0u64; N];
            let mut start = Instant::now();
            let mut first = 0;
            let mut before = 0;
            for seq in 0..WARM + N {
                if seq == WARM {
                    first = cpu();
                    before = cpu_ns();
                    start = Instant::now();
                }
                let t = Instant::now();
                tx.try_send(seq as u64).unwrap();
                assert_eq!(get(&ack, deadline), !(seq as u64));
                if seq >= WARM {
                    samples[seq - WARM] = t.elapsed().as_nanos() as u64;
                }
            }
            let elapsed = start.elapsed().as_nanos() as u64;
            let used = cpu_ns() - before;
            assert_eq!(own, allowed());
            (first, cpu(), used, elapsed, samples)
        });
        let (a, b, acpu, wall, mut t) = initiator.join().unwrap();
        let (c, d, bcpu) = responder.join().unwrap();
        if let Some([x, y]) = targets {
            assert_eq!([a, b, c, d], [x, x, y, y]);
        }
        t.sort_unstable();
        assert!(wall >= t.iter().sum() && t[N / 2 - 1] > 0 && Instant::now() < deadline);
        println!("PAIR {trial} split={} send={a},{b} reply={c},{d} n={N} wall_ns={wall} cpu_ns={} p50_ns={} p99_ns={} max_ns={}", u8::from(targets.is_some()),acpu+bcpu,t[N/2-1],t[(99*N).div_ceil(100)-1],t[N-1]);
    });
}
fn main() {
    if env::args().skip(1).collect::<Vec<_>>() != ["--bounded"] {
        std::process::exit(64);
    }
    let base = allowed();
    let Some(ids) = pair(&base) else {
        std::process::exit(77)
    };
    let deadline = Instant::now() + Duration::from_secs(8);
    println!(
        "PLACEMENT allowed={:?} pair={ids:?}",
        members(&base).collect::<Vec<_>>()
    );
    for (i, split) in ORDER.into_iter().enumerate() {
        assert_eq!(allowed(), base);
        run(&base, split.then_some(ids), deadline, i);
        assert_eq!(allowed(), base);
    }
    println!(
        "PLACEMENT_PASS samples={} warmed={} trials=8",
        8 * N,
        8 * WARM
    );
}
#[test]
fn selection() {
    let mut mask = [0; 16];
    assert!(pair(&mask).is_none());
    mask[1] = 1;
    assert!(pair(&mask).is_none());
    mask[0] = 8;
    assert_eq!(pair(&mask), Some([3, 64]));
    mask[15] = 1 << 63;
    assert_eq!(pair(&mask), Some([64, 1023]));
    mask = [0; 16];
    for value in 0..16 {
        mask[0] = value;
        let expected: Vec<_> = (0..4)
            .rev()
            .filter(|i| value & (1 << i) != 0)
            .take(2)
            .collect();
        match expected.as_slice() {
            [b, a] => assert_eq!(pair(&mask), Some([*a, *b])),
            _ => assert!(pair(&mask).is_none()),
        }
    }
}
