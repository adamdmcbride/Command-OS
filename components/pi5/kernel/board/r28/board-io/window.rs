// SPDX-License-Identifier: GPL-2.0
//! Snapshot pressure, storage, networking and memory counters around one workload.
//! No knobs, workload launch, network access or hardware control.
use std::{
    env, fs,
    io::{self, Read},
    process::ExitCode,
};

fn num(s: &str) -> Option<u64> {
    if s.bytes().all(|c| c.is_ascii_digit()) {
        s.parse().ok()
    } else {
        None
    }
}
fn row<'a>(s: &'a str, k: &str, pos: usize, n: usize) -> Option<Vec<&'a str>> {
    let mut all = s
        .lines()
        .map(|l| l.split_ascii_whitespace().collect::<Vec<_>>())
        .filter(|v| v.get(pos) == Some(&k));
    let v = all.next()?;
    (all.next().is_none() && v.len() == n).then_some(v)
}
fn pressure(s: &str) -> Option<u64> {
    num(row(s, "some", 0, 5)?[4].strip_prefix("total=")?)
}
fn snapshot(disk: &str, net: &str, read: impl Fn(&str) -> Option<String>) -> Option<String> {
    if ![disk, net]
        .iter()
        .all(|s| (1..=32).contains(&s.len()) && s.bytes().all(|b| b.is_ascii_alphanumeric()))
    {
        return None;
    }
    let boot = read("sys/kernel/random/boot_id")?;
    let id = boot.trim();
    if id.len() != 36
        || !id.bytes().enumerate().all(|(i, b)| {
            if [8, 13, 18, 23].contains(&i) {
                b == b'-'
            } else {
                b.is_ascii_hexdigit()
            }
        })
    {
        return None;
    }
    let up = read("uptime")?;
    let (s, f) = up.split_whitespace().next()?.split_once('.')?;
    if f.len() != 2 {
        return None;
    }
    let time = num(s)?.checked_mul(100)?.checked_add(num(f)?)?;
    let stats = read("diskstats")?;
    let d = row(&stats, disk, 2, 20)?;
    let eth = read("net/dev")?;
    let e = row(&eth, &format!("{net}:"), 0, 17)?;
    let mut out = format!("R28 {id} {disk} {} {} {net} {time}", num(d[0])?, num(d[1])?);
    for name in ["pressure/cpu", "pressure/memory", "pressure/io"] {
        out.push_str(&format!(" {}", pressure(&read(name)?)?));
    }
    let mem = read("meminfo")?;
    let c = row(&mem, "CmaFree:", 0, 3)?;
    if c[2] != "kB" {
        return None;
    }
    let vm = read("vmstat")?;
    for v in [
        d[5],
        d[9],
        e[1],
        e[9],
        e[3],
        e[4],
        e[11],
        e[12],
        row(&vm, "pgmajfault", 0, 2)?[1],
        c[1],
    ] {
        out.push_str(&format!(" {}", num(v)?));
    }
    Some(out)
}
fn delta(s: &str) -> Option<String> {
    let mut lines = s.lines();
    let mut parse = || {
        let v = lines.next()?.split_whitespace().collect::<Vec<_>>();
        if v.len() != 20 || v[0] != "R28" {
            return None;
        }
        Some((
            v[..6].to_vec(),
            v[6..].iter().map(|x| num(x)).collect::<Option<Vec<_>>>()?,
        ))
    };
    let (a, x) = parse()?;
    let (b, y) = parse()?;
    if a != b || lines.next().is_some() {
        return None;
    }
    let us = y[0].checked_sub(x[0])?.checked_mul(10000)?;
    if us < 1000000 {
        return None;
    }
    let mut out = format!("interval_us={us}");
    for (i, k) in [
        "cpu_some_us",
        "mem_some_us",
        "io_some_us",
        "sectors_read",
        "sectors_written",
        "rx_bytes",
        "tx_bytes",
        "rx_errors",
        "rx_drop",
        "tx_errors",
        "tx_drop",
        "major_faults",
    ]
    .iter()
    .enumerate()
    {
        out.push_str(&format!(" {k}={}", y[i + 1].checked_sub(x[i + 1])?));
    }
    Some(format!("{out} cma_free_kib={}..{}", x[13], y[13]))
}
fn run() -> Option<String> {
    match env::args().skip(1).collect::<Vec<_>>().as_slice() {
        [disk, net] => snapshot(disk, net, |name| {
            fs::read_to_string(format!("/proc/{name}")).ok()
        }),
        [arg] if arg == "--delta" => {
            let mut text = String::new();
            io::stdin().take(4097).read_to_string(&mut text).ok()?;
            if text.len() > 4096 {
                return None;
            }
            delta(&text)
        }
        _ => None,
    }
}
fn main() -> ExitCode {
    match run() {
        Some(s) => {
            println!("{s}");
            ExitCode::SUCCESS
        }
        None => {
            eprintln!("unmatched or missing board counters");
            ExitCode::FAILURE
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn fixture(k: &str) -> Option<String> {
        Some(
            match k {
                "sys/kernel/random/boot_id" => "12345678-1234-1234-1234-123456789012",
                "uptime" => "123.45 321.00",
                "pressure/cpu" | "pressure/io" | "pressure/memory" => {
                    "some avg10=0.05 avg60=0.00 avg300=0.00 total=555"
                }
                "vmstat" => "pgmajfault 15",
                "meminfo" => "CmaFree: 9999 kB",
                "diskstats" => "8 0 sda 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17",
                "net/dev" => "eth0: 100 2 3 4 5 6 7 8 900 10 11 12 13 14 15 16",
                _ => return None,
            }
            .into(),
        )
    }
    #[test]
    fn units() {
        let a = snapshot("sda", "eth0", fixture).unwrap();
        assert!(a.ends_with("12345 555 555 555 3 7 100 900 3 4 11 12 15 9999"));
        let b = a
            .replace("12345 ", "12445 ")
            .replace(" 900 ", " 901 ")
            .replace("9999", "9900");
        let d = delta(&format!("{a}\n{b}")).unwrap();
        assert!(
            d.contains("interval_us=1000000 ")
                && d.contains("tx_bytes=1 ")
                && d.ends_with("9999..9900")
        );
        for change in [
            b.replace("eth0", "wlan0"),
            b.replace("sda", "sdb"),
            b.replace("12345678", "abcd5678"),
            b.replace(" 901 ", " 899 "),
            b.replace("12445 ", "12346 "),
            format!("{b}\n{b}"),
        ] {
            assert!(delta(&format!("{a}\n{change}")).is_none());
        }
    }
    #[test]
    fn absent_or_duplicate() {
        assert!(snapshot("sda", "eth1", fixture).is_none());
        assert!(snapshot("sda1", "eth0", fixture).is_none());
        for file in ["diskstats", "net/dev", "pressure/cpu", "vmstat", "meminfo"] {
            assert!(
                snapshot("sda", "eth0", |p| if p == file { None } else { fixture(p) }).is_none()
            );
            assert!(snapshot("sda", "eth0", |p| if p == file {
                let t = fixture(p)?;
                Some(format!("{t}\n{t}"))
            } else {
                fixture(p)
            })
            .is_none());
        }
    }
}
