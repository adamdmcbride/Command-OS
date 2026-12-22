// SPDX-License-Identifier: GPL-2.0
use std::{env, fs};
fn expected(set: u32) -> u64 {
    let mut sum = 0u64;
    for i in 0..256u64 {
        let p = if set >= 7 {
            if set == 9 {
                512
            } else {
                1024
            }
        } else if set == 4 {
            3 + i * 2
        } else {
            1 << (6 + i % 5)
        };
        let bytes = 512 + i * 197 % 30000;
        let n = match set {
            0 => 1,
            2 => 4,
            3 | 8 => 16,
            5 => 1 + (i * 73 % 16),
            _ => 2,
        };
        for j in 0..n {
            if set == 6 {
                sum += (n - j) * bytes / 1024;
            } else if j + 1 < n {
                sum += (n * bytes).div_ceil(p) - (j + 1) * bytes / p;
            }
        }
    }
    sum * 4096
}
fn main() {
    let mut rows = [const { Vec::<f64>::new() }; 10];
    let paths: Vec<_> = env::args_os().skip(1).collect();
    assert_eq!(paths.len(), 3);
    for p in paths {
        let input = fs::read_to_string(p).unwrap();
        let mut lines = input.lines();
        for set in 0..10 {
            let target = expected(set);
            for i in 0..16 {
                let line = lines.next().unwrap();
                let nums: Vec<u64> = line
                    .split_whitespace()
                    .map(|x| x.parse().unwrap())
                    .collect();
                let (a, b) = (nums[2], nums[3]);
                assert!(a > 0 && b > 0 && a <= 30_000_000_000 && b <= 30_000_000_000);
                assert_eq!(line, format!("{set} {i} {a} {b} {target}"));
                rows[set as usize].push(b as f64 / a as f64);
            }
        }
        assert!(lines.next().is_none());
    }
    for (name, mut data) in [
        "one", "two", "four", "sixteen", "odd", "mixed", "legacy", "bulk2", "bulk16", "high2",
    ]
    .into_iter()
    .zip(rows)
    {
        data.sort_unstable_by(f64::total_cmp);
        println!(
            "USB_PASS {name} median={:+.2}% faster={}/48",
            (data[23] + data[24]) * 50. - 100.,
            data.iter().filter(|x| **x < 1.).count()
        );
    }
}
