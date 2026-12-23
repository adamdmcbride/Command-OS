// SPDX-License-Identifier: GPL-2.0
//! Analyze a complete, independently authenticated pair.rs run.
use std::io::{self, Read};
fn get(s: &str, key: &str) -> Option<u64> {
    let value = s.strip_prefix(key)?;
    if !value.bytes().all(|v| v.is_ascii_digit()) {
        return None;
    }
    value.parse().ok()
}
fn read(s: &str) -> Option<[[[u64; 4]; 4]; 2]> {
    let mut lines = s.lines();
    let (available, targets) = lines
        .next()?
        .strip_prefix("HANDOFF allowed=[")?
        .split_once("] pair=[")?;
    let cpus = available
        .split(", ")
        .map(str::parse::<usize>)
        .collect::<Result<Vec<_>, _>>()
        .ok()?;
    if cpus.len() < 2 || cpus.iter().any(|&c| c >= 1024) || cpus.windows(2).any(|a| a[0] >= a[1]) {
        return None;
    }
    let (a, b) = (cpus[cpus.len() - 2], cpus[cpus.len() - 1]);
    if targets != format!("{a}, {b}]") {
        return None;
    }
    let mut groups = [[[0; 4]; 4]; 2];
    for (i, brief) in [0, 1, 1, 0, 1, 0, 0, 1].into_iter().enumerate() {
        let start = format!("PAIR {i} brief={brief} send={a},{a} reply={b},{b} n=2048 ");
        let mut fields = lines.next()?.strip_prefix(&start)?.split(' ');
        let mut next = |key| get(fields.next()?, key);
        let wall = next("wall_ns=")?;
        let cpu = next("cpu_ns=")?;
        let p50 = next("p50_ns=")?;
        let p99 = next("p99_ns=")?;
        let max = next("max_ns=")?;
        if fields.next().is_some()
            || cpu == 0
            || cpu > 16_000_000_000
            || wall > 8_000_000_000
            || !(0 < p50 && p50 <= p99 && p99 <= max && max <= wall && wall >= p50 * 1025)
        {
            return None;
        }
        for (column, v) in [p50, p99, wall, cpu].into_iter().enumerate() {
            groups[brief][column][i / 2] = v;
        }
    }
    if lines.next()? != "HANDOFF_PASS samples=16384 warmed=1024 trials=8" || lines.next().is_some()
    {
        return None;
    }
    Some(groups)
}
fn main() {
    let mut s = String::new();
    io::stdin().read_to_string(&mut s).unwrap();
    let Some(groups) = read(&s) else {
        eprintln!("HOLD invalid handoff");
        std::process::exit(1);
    };
    for (i, group) in groups.into_iter().enumerate() {
        let [p50, p99, wall, cpu] = group.map(|mut a| {
            a.sort_unstable();
            (a[1] + a[2]) as f64 * 0.5
        });
        println!("brief={i} median_p50_ns={p50:.1} median_p99_ns={p99:.1} wall_per_exchange_ns={:.1} combined_cpu_per_exchange_ns={:.1}",wall/2048.,cpu/2048.);
    }
}
#[test]
fn invalid() {
    let mut s = "HANDOFF allowed=[0, 1, 2] pair=[1, 2]\n".to_string();
    for (i, b) in [0, 1, 1, 0, 1, 0, 0, 1].into_iter().enumerate() {
        s+=&format!("PAIR {i} brief={b} send=1,1 reply=2,2 n=2048 wall_ns=30000 cpu_ns=20000 p50_ns=10 p99_ns=300 max_ns=400\n");
    }
    s += "HANDOFF_PASS samples=16384 warmed=1024 trials=8\n";
    assert!(read(&s).is_some());
    for (a, b) in [
        ("reply=2,2", "reply=2,1"),
        ("PAIR 2", "PAIR 3"),
        ("brief=0", "brief=1"),
        ("p50_ns=10", "p50_ns=0"),
        ("p99_ns=300", "p99_ns=900"),
        ("samples=16384", "samples=1638"),
        ("0, 1", "1, 1"),
    ] {
        assert!(read(&s.replacen(a, b, 1)).is_none());
    }
    assert!(read(&(s + "extra")).is_none());
}
