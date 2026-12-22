// SPDX-License-Identifier: GPL-2.0
//! Bounded queue round trips and memory reads for an externally observed trial.
//! No device nodes, file writes, affinity changes or network traffic.
use std::{
    env,
    hint::black_box,
    sync::mpsc::{sync_channel, Receiver},
    thread,
    time::{Duration, Instant},
};
const N: usize = 1 << 21;
const COUNT: usize = 2048;
const ROUNDS: usize = 6;
fn receive(rx: &Receiver<u64>, deadline: Instant) -> u64 {
    let left = deadline
        .checked_duration_since(Instant::now())
        .expect("benchmark deadline");
    rx.recv_timeout(left.min(Duration::from_secs(1)))
        .expect("handoff deadline")
}
fn report(n: usize, t: &mut [u64], total: u128) {
    assert_eq!(t.len(), COUNT);
    t.sort_unstable();
    let p = |i: usize| t[(COUNT * i).div_ceil(100) - 1];
    assert!(p(50) > 0 && total >= t.iter().map(|&x| x as u128).sum());
    println!(
        "ROUNDTRIP {n} count={COUNT} total_ns={total} p50_ns={} p99_ns={} max_ns={}",
        p(50),
        p(99),
        t[COUNT - 1]
    );
}
fn queues(deadline: Instant) {
    let (tx, rx) = sync_channel::<u64>(1);
    let (back, ack) = sync_channel::<u64>(1);
    thread::scope(|scope| {
        let worker = scope.spawn(move || {
            for seq in 0..COUNT * ROUNDS {
                let q = receive(&rx, deadline);
                assert_eq!(q, seq as u64);
                back.try_send(!q).unwrap();
            }
        });
        let mut times = [0; COUNT];
        for n in 0..ROUNDS {
            let start = Instant::now();
            for (i, t) in times.iter_mut().enumerate() {
                let seq = (i + n * COUNT) as u64;
                let before = Instant::now();
                tx.try_send(seq).unwrap();
                assert_eq!(receive(&ack, deadline), !seq);
                *t = before.elapsed().as_nanos().try_into().unwrap();
            }
            report(n, &mut times, start.elapsed().as_nanos());
        }
        worker.join().unwrap();
    });
}
fn memory(deadline: Instant) {
    let start = Instant::now();
    let data: Vec<u64> = (0..N as u64).collect();
    println!("FILL bytes={} ns={}", N * 8, start.elapsed().as_nanos());
    let expected = (N as u64) * (N as u64 - 1) / 2;
    for r in 0..ROUNDS {
        for j in 0..2 {
            assert!(Instant::now() < deadline);
            let linear = (r + j) % 2 == 0;
            let a = black_box(&data);
            let start = Instant::now();
            let sum: u64 = if linear {
                a.iter().sum()
            } else {
                // Odd stride permutes every slot of this power-of-two array once.
                (0..N).map(|i| a[(i * 4051) & (N - 1)]).sum()
            };
            let elapsed = start.elapsed().as_nanos();
            assert!(sum == expected && elapsed > 0 && Instant::now() < deadline);
            println!(
                "READ {r} stride={} bytes={} ns={elapsed} sum={sum}",
                if linear { 1 } else { 4051 },
                N * 8
            );
        }
    }
}
fn main() {
    let args: Vec<_> = env::args().skip(1).collect();
    assert_eq!(args, ["--bounded"]);
    assert_eq!(usize::BITS, 64);
    let deadline = Instant::now() + Duration::from_secs(12);
    queues(deadline);
    memory(deadline);
    assert!(Instant::now() < deadline);
    println!(
        "HOST_WORK_PASS exchanges={} bytes_read={}",
        COUNT * ROUNDS,
        ROUNDS * 2 * N * 8
    );
}
