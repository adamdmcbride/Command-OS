// SPDX-License-Identifier: MIT
use std::{fmt::Write, io::Read};
type Record = [[u64; 3]; 4];
const ORDER: [usize; 4] = [0, 1, 3, 2];
fn parse(text: &str) -> Option<(u64, [[Record; 8]; 4])> {
    let mut lines = text.lines();
    let mut h = lines.next()?.split_ascii_whitespace();
    if h.next()? != "FILL" {
        return None;
    }
    let page = h.next()?.parse().ok()?;
    if !matches!(page, 4096 | 16384 | 65536) || h.next()? != "16777216" || h.next().is_some() {
        return None;
    }
    let mut rows = [[[[0; 3]; 4]; 8]; 4];
    for r in 0..8 {
        for i in 0..4 {
            let mode = (r + ORDER[if r < 4 { i } else { 3 - i }]) % 4;
            let mut line = lines.next()?.split_ascii_whitespace();
            if line.next()? != "BLOCK"
                || line.next()?.parse::<usize>().ok()? != r
                || line.next()?.parse::<usize>().ok()? != mode
            {
                return None;
            }
            for (j, rec) in rows[mode][r].iter_mut().enumerate() {
                for v in rec.iter_mut() {
                    *v = line.next()?.parse().ok()?;
                }
                if !(1..8_000_000_000).contains(&rec[0]) || (j == 0 && rec[1] == 0) {
                    return None;
                }
            }
            if line.next().is_some() {
                return None;
            }
        }
    }
    if lines.next()? != "BLOCKS_OK" || lines.next().is_some() {
        return None;
    }
    Some((page, rows))
}
fn median(values: &[u64]) -> f64 {
    let mut v = values.to_vec();
    let mid = v.len() / 2;
    v.sort_unstable();
    (v[mid - 1] as f64 + v[mid] as f64) / 2.0
}
fn report(text: &str) -> Option<String> {
    let runs: Vec<_> = text.split_inclusive("BLOCKS_OK\n").collect();
    if !matches!(runs.len(), 1 | 5) {
        return None;
    }
    let mut rows: [Vec<Record>; 4] = std::array::from_fn(|_| Vec::new());
    let page = parse(runs[0])?.0;
    for (k, run) in runs.iter().enumerate() {
        let (size, data) = parse(run)?;
        if page != size || runs[..k].contains(run) {
            return None;
        }
        for (dest, src) in rows.iter_mut().zip(data) {
            dest.extend(src);
        }
    }
    let mut out=String::from("page\tmode\tphase\tmedian_us\tmin_us\tmax_us\tvs_demand_pct\tpaired_wins\tminor_median\tswitched_runs\n");
    for (m, name) in ["demand", "populate256", "reverse4", "halves"]
        .iter()
        .enumerate()
    {
        for (j, phase) in ["cold", "warm", "linear", "stride4051"].iter().enumerate() {
            let a = rows[0].iter().map(|r| r[j][0]).collect::<Vec<_>>();
            let b = rows[m].iter().map(|r| r[j][0]).collect::<Vec<_>>();
            let wins = (0..a.len()).filter(|&k| b[k] < a[k]).count();
            let minor = median(&rows[m].iter().map(|r| r[j][1]).collect::<Vec<_>>());
            let swapped = rows[m].iter().filter(|r| r[j][2] > 0).count();
            let lo = *b.iter().min()? as f64 / 1000.;
            let hi = *b.iter().max()? as f64 / 1000.;
            writeln!(out,"{page}\t{name}\t{phase}\t{:.3}\t{lo:.3}\t{hi:.3}\t{:.2}\t{wins}\t{minor:.1}\t{swapped}",
                     median(&b)/1000., (median(&b)/median(&a)-1.)*100.).ok()?;
        }
    }
    Some(out)
}
fn main() {
    let mut s = String::new();
    std::io::stdin().take(65537).read_to_string(&mut s).unwrap();
    assert!(s.len() <= 65536);
    print!("{}", report(&s).expect("invalid memory run"));
}
#[test]
fn controls() {
    let mut s = String::from("FILL 4096 16777216\n");
    for (r, row) in [
        "0132", "1203", "2310", "3021", "2310", "3021", "0132", "1203",
    ]
    .iter()
    .enumerate()
    {
        for m in row.chars() {
            writeln!(s, "BLOCK {r} {m} 111 8 1 100 0 0 105 0 0 345 0 1").unwrap();
        }
    }
    assert!(parse(&s).is_none());
    s.push_str("BLOCKS_OK\n");
    assert_eq!(report(&s).unwrap().lines().count(), 17);
    assert!(report(&s.repeat(5)).is_none());
    let group = (0..5)
        .map(|i| s.replacen("111", &(111 + i).to_string(), 1))
        .collect::<String>();
    assert!(report(&group).is_some());
    assert!(report(&group.replacen("4096", "16384", 1)).is_none());
    assert!(report(&s.repeat(4)).is_none());
    for (a, b) in [
        ("111", "0"),
        ("111", "-1"),
        ("111 8", "111 0"),
        ("4096", "1024"),
        ("BLOCK 0 1", "BLOCK 0 0"),
        ("BLOCKS_OK", "BLOCKS_OK\nmore"),
    ] {
        assert!(parse(&s.replacen(a, b, 1)).is_none());
    }
    assert_eq!(median(&[0, 2, 3, 1, 4, 5, 10, 11]), 3.5);
}
