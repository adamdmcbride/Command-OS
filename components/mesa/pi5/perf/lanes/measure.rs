// SPDX-License-Identifier: MIT
//! Split a validated bounded vkpeak ABBA log into first and warm dispatches.
//! This reader needs the original controller receipt for run order and identity.
use std::{env, fs};

#[derive(Default)]
struct Times {
    sum: [f64; 2],
    n: usize,
}
impl Times {
    fn push(&mut self, a: f64, b: f64) {
        self.sum[0] += a;
        self.sum[1] += b;
        self.n += 1;
    }
}
fn analyze(log: &str, mode: &str, runs: usize) -> Result<(), &'static str> {
    if !matches!(mode, "fp32-vec4" | "fp32-scalar") || runs == 0 || runs % 4 != 0 {
        return Err("expected complete ABBA blocks");
    }
    let mut times: [[Times; 2]; 2] = Default::default();
    let mut csd = Vec::new();
    let mut done = false;
    let (mut run, mut pair) = (0, 0);
    let number = |s: &str| {
        s.parse::<f64>()
            .ok()
            .filter(|&x| x > 0. && x.is_finite())
            .ok_or("invalid measurement")
    };
    for line in log.lines() {
        let fields = line.split_ascii_whitespace().collect::<Vec<_>>();
        match fields.as_slice() {
            ["csd", _, jobs, ns] if csd.len() == usize::from(done) => {
                let u = |x: &str| x.parse::<u64>().map_err(|_| "bad counter");
                csd.push((u(jobs)?, u(ns)?));
            }
            ["BENCH_EXIT", "0"] if !done && csd.len() == 1 => done = true,
            ["PAIR", i, a, b] if done && csd.len() == 2 && run < runs && pair < 6 => {
                if i.parse::<usize>() != Ok(pair) {
                    return Err("bad pair order");
                }
                let (a, b) = (number(a)?, number(b)?);
                if a > 125. || b > 125. {
                    return Err("duration");
                }
                times[usize::from(matches!(run % 4, 1 | 2))][usize::from(pair != 0)].push(a, b);
                pair += 1;
            }
            [name, "=", score, "GFLOPS"] if *name == mode && pair == 6 => {
                number(score)?;
                run += 1;
                pair = 0;
            }
            ["csd" | "PAIR" | "BENCH_EXIT", ..] => return Err("unexpected record"),
            [s, ..] if s.starts_with("fp32-") => return Err("mode or score"),
            _ => (),
        }
    }
    if run != runs
        || pair != 0
        || csd.len() != 2
        || csd[1].0.checked_sub(csd[0].0) != Some(run as u64 * 12)
    {
        return Err("incomplete capture or other compute submissions");
    }
    let elapsed: f64 = times.iter().flatten().flat_map(|t| t.sum).sum();
    let gpu = csd[1]
        .1
        .checked_sub(csd[0].1)
        .filter(|&x| x > 0)
        .ok_or("runtime counter")? as f64
        / 1e6;
    println!("{mode} runs={run} CSD_ms={gpu:.4} wall_ms={elapsed:.4}");
    for (arm, rows) in times.iter().enumerate() {
        for (warm, row) in rows.iter().enumerate() {
            let [a, b] = row.sum.map(|v| v / row.n as f64);
            println!(
                "arm={arm} warm={warm} n={} serial_ms={a:.5} dual_ms={b:.5}",
                row.n
            );
        }
    }
    Ok(())
}
fn main() {
    let args = env::args().collect::<Vec<_>>();
    assert_eq!(args.len(), 4);
    let log = fs::read_to_string(&args[1]).unwrap();
    let check = |s: &str| analyze(s, &args[2], args[3].parse().unwrap());
    check(&log).unwrap();
    for (from, to) in [
        ("PAIR 0 ", "PAIR 1 "),
        ("PAIR 1 ", "PAIR 1 NaN "),
        ("BENCH_EXIT 0", "BENCH_EXIT 1"),
        ("csd\t", "unknown\t"),
        ("PAIR 4 ", "PAIR 4 126 "),
        (" GFLOPS\n", " MHz\n"),
    ] {
        let bad = log.replacen(from, to, 1);
        assert!(bad != log && check(&bad).is_err(), "{from}");
    }
    println!("READER_PASS rejected=6");
}
