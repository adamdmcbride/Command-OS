// SPDX-License-Identifier: GPL-2.0
//! Compare complete bounded.rs transcripts. Machine and release identity
//! must be established independently by the experiment operator.
use std::{env, fs::File, io::Read, path::Path};

fn ns(field: &str, name: &str) -> Option<u64> {
    let s = field.strip_prefix(name)?;
    let n: u64 = s.parse().ok()?;
    (n > 0 && n <= 12_000_000_000 && s == n.to_string()).then_some(n)
}

fn parse(input: &str) -> Option<[[u64; 6]; 5]> {
    let mut lines = input.split_terminator('\n');
    let mut rows = [[0; 6]; 5];
    let mut elapsed = 0;
    for i in 0..6 {
        let line = lines.next()?;
        let mut values = line
            .strip_prefix(&format!("ROUNDTRIP {i} count=2048 "))?
            .split(' ');
        let total = ns(values.next()?, "total_ns=")?;
        let median = ns(values.next()?, "p50_ns=")?;
        let tail = ns(values.next()?, "p99_ns=")?;
        let max = ns(values.next()?, "max_ns=")?;
        // Sorted indices 1023 and 2027. Bound the sum by the known suffixes.
        if values.next().is_some()
            || median > tail
            || tail > max
            || 1004 * median + 20 * tail + max > total
        {
            return None;
        }
        elapsed += total;
        rows[0][i] = total;
        rows[1][i] = median;
        rows[2][i] = tail;
    }
    elapsed += ns(lines.next()?, "FILL bytes=16777216 ns=")?;
    for i in 0..6 {
        for j in 0..2 {
            let k = (i + j) % 2;
            let step = [1, 4051][k];
            let line = lines.next()?.strip_suffix(" sum=2199022206976")?;
            let t = ns(line, &format!("READ {i} stride={step} bytes=16777216 ns="))?;
            elapsed += t;
            rows[k + 3][i] = t;
        }
    }
    if elapsed > 12_000_000_000
        || lines.next()? != "HOST_WORK_PASS exchanges=12288 bytes_read=201326592"
        || lines.next().is_some()
        || !input.ends_with('\n')
    {
        return None;
    }
    Some(rows)
}

fn read(p: &Path) -> String {
    let mut s = String::new();
    File::open(p)
        .unwrap()
        .take(4097)
        .read_to_string(&mut s)
        .unwrap();
    assert!(s.len() <= 4096);
    s
}

fn main() {
    let args: Vec<_> = env::args_os().skip(1).collect();
    let [a, b] = args.as_slice() else {
        panic!("FIRST_LOG SECOND_LOG")
    };
    let a = read(Path::new(a));
    let b = read(Path::new(b));
    assert!(a != b, "identical transcript");
    let first = parse(&a).expect("first run");
    let second = parse(&b).expect("second run");
    for s in [&a, &b] {
        for line in s.lines() {
            assert!(parse(&s.replacen(line, "", 1)).is_none());
            assert!(parse(&s.replacen(line, &format!("{line}x"), 1)).is_none());
            assert!(parse(&s.replacen(line, &format!("{line}\n{line}"), 1)).is_none());
        }
        assert!(parse(&s.replacen("sum=2199022206976", "sum=2199022206977", 1)).is_none());
        assert!(parse(&s.replacen("stride=1 ", "stride=4051 ", 1)).is_none());
        assert!(parse(&s.replacen("total_ns=", "total_ns=0", 1)).is_none());
    }
    for (i, label) in ["queue_total", "queue_p50", "queue_p99", "linear", "strided"]
        .iter()
        .enumerate()
    {
        let mut ratios: Vec<_> = (0..6)
            .map(|j| second[i][j] as f64 / first[i][j] as f64)
            .collect();
        ratios.sort_unstable_by(f64::total_cmp);
        println!(
            "{label} second_vs_first={:+.2}% lower={}/6",
            (ratios[2] + ratios[3]) * 50. - 100.,
            ratios.iter().filter(|r| **r < 1.).count()
        );
    }
    println!("READER_PASS negatives=126");
}
