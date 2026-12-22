// SPDX-License-Identifier: GPL-2.0
//! Check paired output from verify --bench. The report describes CPU
//! arithmetic only. Checksum and order changes require an explicit review.
use std::io::{self, Read};

fn number(s: &str) -> Option<u64> {
    let value: u64 = s.parse().ok()?;
    (value > 0 && value < 45_000_000_000 && value.to_string() == s).then_some(value)
}

fn parse(log: &str) -> Option<Vec<String>> {
    let mut lines = log.lines();
    let mut result = Vec::new();
    for (name, calls, checksum) in [
        ("sd", 32768, 1461781110272u64),
        ("ethernet", 524288, 1863680),
        ("usb", 524288, 16242688),
        ("memory", 524288, 3104768),
        ("scheduler", 524288, 1344430080),
        ("split", 524288, 5502976),
    ] {
        let mut old = [0u64; 16];
        let mut new = old;
        let mut wins = 0;
        for i in 0..16 {
            let mut fields = lines.next()?.split(' ');
            if fields.next()? != "PAIR" || fields.next()? != name || fields.next()? != i.to_string()
            {
                return None;
            }
            old[i] = number(fields.next()?)?;
            new[i] = number(fields.next()?)?;
            if fields.next().is_some() {
                return None;
            }
            wins += u32::from(new[i] < old[i]);
        }
        old.sort_unstable();
        new.sort_unstable();
        let expected = format!(
            "BENCH {name} n={calls} checksum={checksum} mid_pair_ns={},{}:{},{} wins={wins}/16",
            old[7], old[8], new[7], new[8]
        );
        if lines.next()? != expected {
            return None;
        }
        let base = (old[7] + old[8]) as f64 / 2.;
        let proposed = (new[7] + new[8]) as f64 / 2.;
        result.push(format!(
            "{name} base_ns={base} new_ns={proposed} change={:+.2}% wins={wins}/16",
            100. * (proposed / base - 1.)
        ));
    }
    if lines.next()? != "MATCH_PASS" || lines.next().is_some() {
        return None;
    }
    Some(result)
}

fn main() {
    let mut log = String::new();
    io::stdin().take(65537).read_to_string(&mut log).unwrap();
    assert!(log.len() <= 65536);
    let report = parse(&log).expect("invalid comparison");
    for line in report {
        println!("{line}");
    }
    for line in log.lines() {
        assert!(parse(&log.replacen(line, "", 1)).is_none());
    }
    for corrupt in [
        "PAIR sd 0 0 0",
        "PAIR sd 0 1 2 3",
        "PAIR sd 0 -1 2",
        "PAIR sd 1 1 2",
    ] {
        assert!(parse(&log.replacen(log.lines().next().unwrap(), corrupt, 1)).is_none());
    }
    assert!(parse(&(log + "unexpected\n")).is_none());
    println!("REVIEW_PASS");
}
