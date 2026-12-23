// SPDX-License-Identifier: GPL-2.0
use std::io::{self, Read};

fn parse(s: &str) -> Option<[[Vec<u64>; 5]; 2]> {
    let mut lines = s.lines();
    let mut rows: [[Vec<u64>; 5]; 2] = Default::default();
    for arm in [0, 1, 1, 0, 1, 0, 0, 1] {
        let mut fields = lines.next()?.split(' ');
        if fields.next()? != ["serial", "split"][arm] || fields.next()? != "2" {
            return None;
        }
        for column in &mut rows[arm] {
            let raw = fields.next()?;
            let n = raw.parse::<u64>().ok()?;
            if n == 0 || n >= 8_000_000_000 || n.to_string() != raw {
                return None;
            }
            column.push(n);
        }
        if fields.next()? != "2097152"
            || fields.next()? != "2199022206976"
            || fields.next().is_some()
        {
            return None;
        }
    }
    if lines.next().is_some() {
        return None;
    }
    Some(rows)
}
fn main() {
    let mut data = String::new();
    io::stdin().read_to_string(&mut data).unwrap();
    for (name, mut rows) in ["serial", "split"]
        .into_iter()
        .zip(parse(&data).expect("invalid cold log"))
    {
        print!("{name}");
        for v in &mut rows {
            v.sort_unstable();
            print!(" {:.1}", (v[1] + v[2]) as f64 / 2.);
        }
        println!();
    }
}
#[test]
fn validate() {
    let good = [
        "serial", "split", "split", "serial", "split", "serial", "serial", "split",
    ]
    .map(|m| format!("{m} 2 100 190 32 78 310 2097152 2199022206976\n"))
    .concat();
    assert!(parse(&good).is_some());
    for bad in [
        good.replacen("serial", "split", 1),
        good.replace(" 2 ", " 1 "),
        good.replace(" 100 ", " 0 "),
        good.replace(" 32 ", " -1 "),
        good.replace(" 78 ", " 8000000000 "),
        good.replace("2199022206976", "2199022206975"),
        good[..good.len() - 7].to_string(),
        good.clone() + "x",
    ] {
        assert!(parse(&bad).is_none());
    }
}
