// SPDX-License-Identifier: GPL-2.0
//! Check alternating runs against independently derived sums and compare per-pair ratios.
use std::io::{self, Read};
fn check(s: &str) -> Option<Vec<String>> {
    let mut rows = s.lines();
    let mut report = vec![];
    for (label, want) in [
        ("tx", 1007616u64),
        ("pressure", 335872),
        ("multi", 23750660096),
        ("groups", 6070272),
    ] {
        let mut ratios = [0.0_f64; 16];
        let mut wins = 0;
        for (i, r) in ratios.iter_mut().enumerate() {
            let row = rows.next()?;
            let mut c = row.split(' ');
            let number = |x: &str| {
                x.parse::<u64>()
                    .ok()
                    .filter(|v| (1..=30_000_000_000).contains(v))
            };
            if c.next()? != label || c.next()? != i.to_string() {
                return None;
            }
            let a = number(c.next()?)?;
            let b = number(c.next()?)?;
            if row != format!("{label} {i} {a} {b} {want}") {
                return None;
            }
            *r = b as f64 / a as f64;
            wins += usize::from(b < a);
        }
        ratios.sort_unstable_by(f64::total_cmp);
        report.push(format!(
            "{label} median_time_change={:+.2}% wins={wins}/16",
            (ratios[7] + ratios[8]) * 50. - 100.
        ));
    }
    if rows.next().is_some() {
        return None;
    }
    Some(report)
}
fn main() {
    let mut s = String::new();
    io::stdin().take(16385).read_to_string(&mut s).unwrap();
    assert!(s.len() <= 16384);
    for line in check(&s).expect("invalid results") {
        println!("{line}");
    }
    for row in s.lines() {
        assert!(check(&s.replacen(row, "", 1)).is_none());
        assert!(check(&s.replacen(row, &format!("{row}0"), 1)).is_none());
    }
    assert!(check(&(s + "extra\n")).is_none());
    println!("QUEUE_REVIEW_PASS");
}
