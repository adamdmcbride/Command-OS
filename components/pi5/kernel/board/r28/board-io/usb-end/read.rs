// SPDX-License-Identifier: GPL-2.0-only
// Read six complete captures from replay.cpp. Timings are descriptive only.
use std::{env, fs, path::Path};

const NAMES: [&str; 8] = ["small", "large", "sg1", "sg2", "sg4", "sg16", "mixed", "link"];
// Fixed totals for 1024 passes over 128 requests per group, independently
// checked against unmodified r28. Includes both byte count and TRB count.
const TOTALS: [u64; 8] = [
    134418432, 137441181696, 537133056, 1074264064,
    2148519936, 8593882112, 79717898240, 79717997568,
];

fn parse(text: &str) -> Option<[[f64; 16]; 8]> {
    let mut data = [[0.; 16]; 8];
    let mut lines = text.strip_suffix('\n')?.split('\n');
    for (group, row) in data.iter_mut().enumerate() {
        for (index, ratio) in row.iter_mut().enumerate() {
            let line = lines.next()?;
            let mut cells = line.split(' ').skip(2);
            let a = cells.next()?.parse::<u64>().ok()?;
            let b = cells.next()?.parse::<u64>().ok()?;
            if a.min(b) == 0 || a.max(b) > 30_000_000_000 ||
               line != format!("{group} {index} {a} {b} {}", TOTALS[group]) {
                return None;
            }
            *ratio = b as f64 / a as f64;
        }
    }
    lines.next().is_none().then_some(data)
}

fn median(v: &mut [f64]) -> f64 {
    v.sort_unstable_by(f64::total_cmp);
    let m = v.len() / 2;
    (v[m-1] + v[m]) / 2.
}

fn main() {
    let args: Vec<_> = env::args_os().collect();
    assert_eq!(args.len(), 2);
    let root = Path::new(&args[1]);
    let mut seen = Vec::new();
    let mut slower = 0;
    for cc in ["gnu", "clang"] {
        let mut groups = [const { Vec::new() }; 8];
        let mut losses = [0; 8];
        for run in 1..=3 {
            let path = root.join(format!("{cc}.{run}"));
            assert!(fs::metadata(&path).unwrap().len() <= 16384);
            let text = fs::read_to_string(path).unwrap();
            assert!(!seen.contains(&text), "duplicate timing input");
            let mut rows = parse(&text).expect("invalid paired data");
            for i in 0..8 {
                groups[i].extend_from_slice(&rows[i]);
                losses[i] += usize::from(median(&mut rows[i]) > 1.);
            }
            seen.push(text);
        }
        for (i, group) in groups.iter_mut().enumerate() {
            let change = (median(group) - 1.) * 100.;
            slower += usize::from(change > 0.);
            let wins = group.iter().filter(|&&v| v < 1.).count();
            println!("{cc} {} {change:+.2}% {wins}/48 slower_runs={}", NAMES[i], losses[i]);
        }
    }
    println!("VALID pairs=768 slower_medians={slower}/16");
}

#[test]
fn damaged_input() {
    let mut text = String::new();
    for (i, n) in TOTALS.iter().enumerate() {
        for j in 0..16 {
            text.push_str(&format!("{i} {j} 100 99 {n}\n"));
        }
    }
    assert!(parse(&text).is_some());
    for broken in [
        text.trim_end().to_string(), text.clone()+"\n", text.repeat(2),
        text.replacen("0 0 ", "0 1 ", 1), text.replacen("100 ", "0 ", 1),
        text.replacen(" 99 ", " 30000000001 ", 1),
        text.replacen("134418432", "134418431", 1),
        text.replacen("100 ", "0100 ", 1), text.replacen("100 ", "NaN ", 1),
    ] {
        assert!(parse(&broken).is_none());
    }
}
