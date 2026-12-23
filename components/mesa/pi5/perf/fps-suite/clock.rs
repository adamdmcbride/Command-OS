// SPDX-License-Identifier: MIT
//! Supplemental clock2 diagnostics after accepting the regular meter and launch evidence.
use std::{env, fs::File, io::Read};
type Result<T> = std::result::Result<T, &'static str>;
const SCOPES: [&str; 4] = ["hidden", "maximized", "keep", "submit"];
#[derive(Default, Clone, Copy, Debug)]
struct Span {
    calls: u64,
    total: u64,
    max: u64,
}
fn number(x: &str) -> Result<u64> {
    let n = x.parse::<u64>().map_err(|_| "integer")?;
    if n.to_string() != x {
        return Err("noncanonical count");
    }
    Ok(n)
}
fn only<'a>(s: &'a str, key: &str) -> Result<&'a str> {
    let mut it = s.lines().filter(|v| v.contains(key));
    let row = it.next().ok_or("missing record")?;
    if !row.starts_with(key) || it.next().is_some() {
        return Err("corrupt or repeated record");
    }
    Ok(row)
}
fn value<'a>(s: &'a str, key: &str) -> Result<&'a str> {
    let mut it = s
        .split_ascii_whitespace()
        .filter_map(|v| v.strip_prefix(key));
    let x = it.next().ok_or("missing field")?;
    if it.next().is_some() {
        return Err("duplicate field");
    }
    Ok(x)
}
// meter31 emits up to 64 positive integer microsecond intervals per row.
// A partial capture must never silently fall back to the rounded rate.
fn sample_ns(log: &str, samples: u64, rate: f64) -> Result<u64> {
    if !log.contains("Q_RAW") && !log.contains("Q_EDGES") {
        return Ok((samples as f64 * 1e9 / rate).round() as u64);
    }
    only(log, "Q_EDGES ")?;
    let mut n = 0;
    let mut us = 0;
    for row in log.lines().filter(|r| r.contains("Q_RAW")) {
        let (start, values) = row
            .strip_prefix("Q_RAW ")
            .and_then(|r| r.strip_suffix(']'))
            .and_then(|r| r.split_once(" ["))
            .ok_or("raw format")?;
        let offset = number(start)?;
        if offset != n || n >= samples || n % 64 != 0 {
            return Err("raw offset");
        }
        for v in values.split(", ") {
            let dt = number(v)?;
            if dt == 0 || dt > 6500000 || n >= samples {
                return Err("raw interval");
            }
            us += dt;
            n += 1;
        }
        if n - offset > 64 {
            return Err("chunk length");
        }
    }
    if n != samples
        || !(5900000..6100000).contains(&us)
        || (samples as f64 * 1e6 / us as f64 - rate).abs() > 0.005001
    {
        return Err("raw coverage or rate");
    }
    Ok(us * 1000)
}
fn parse(command: bool, meter: &str, stderr: &str) -> Result<(u64, u64, [Span; 4])> {
    let q = only(meter, "Q_MEASURE")?;
    let draws = number(value(q, "draws=")?)?;
    let calls = number(value(q, "calls=")?)?;
    let samples = number(value(q, "n=")?)?;
    let rate = value(q, "fps=")?.parse::<f64>().map_err(|_| "FPS")?;
    let elapsed = samples as f64 / rate;
    if draws == 0
        || draws.abs_diff(samples) > 1
        || !(5.9..6.1).contains(&elapsed)
        || calls != if command { draws } else { 0 }
        || value(q, "throughput=")? != if command { "true" } else { "<null>" }
    {
        return Err("wrong graph or duration");
    }
    let r = only(stderr, "Q_CPU")?;
    let mut words = r.split_ascii_whitespace();
    let mut get = |key: &str| {
        words
            .next()
            .and_then(|s| s.strip_prefix(key))
            .ok_or("clock field")
    };
    if get("Q_CPU")? != "" || get("seq=")? != "2" {
        return Err("wrong boundary");
    }
    let start = number(get("start_ns=")?)?;
    let end = number(get("end_ns=")?)?;
    if start == 0 || end <= start || get("errors=")? != "0" {
        return Err("clock error");
    }
    let window = end - start;
    // Q_MEASURE ends on the last process callback, before finalization.
    if window.abs_diff(sample_ns(meter, samples, rate)?) > 50_000_000 {
        return Err("meter mismatch");
    }
    let mut spans = [Span::default(); 4];
    for (label, slot) in SCOPES.iter().zip(spans.iter_mut()) {
        let mut nums = get(&format!("{label}="))?.split('/');
        let mut next = || number(nums.next().ok_or("short triple")?);
        let (calls, total, max) = (next()?, next()?, next()?);
        if nums.next().is_some()
            || total > window
            || max > total
            || (calls > 0 && max == 0)
            || (total as u128) > (calls as u128) * (max as u128)
        {
            return Err("impossible span");
        }
        *slot = Span { calls, total, max };
    }
    if words.next().is_some() {
        return Err("extra clock fields");
    }
    let [hidden, _, keep, submit] = spans;
    if hidden.calls < draws
        || submit.calls != calls
        || keep.calls < submit.calls
        || keep.total < submit.total
        || keep.max < submit.max
    {
        return Err("lost X11 or graph coverage");
    }
    Ok((draws, window, spans))
}
fn read(path: &str) -> Result<String> {
    let mut s = String::new();
    File::open(path)
        .and_then(|f| f.take(262145).read_to_string(&mut s))
        .map_err(|_| "input")?;
    if s.len() > 262144 || !s.ends_with('\n') || s.contains(['\r', '\0']) {
        return Err("incomplete input");
    }
    Ok(s)
}
fn main() -> Result<()> {
    let args: Vec<_> = env::args().skip(1).collect();
    if args.len() != 3 || !matches!(args[0].as_str(), "command" | "stock") {
        return Err("clock stock|command accepted-meter separate-stderr");
    }
    let (draws, window, spans) = parse(args[0] == "command", &read(&args[1])?, &read(&args[2])?)?;
    println!("platform\tdraws\twindow_ns\tscope\tcalls\tinclusive_us_per_draw\tworst_us");
    for (name, v) in SCOPES.iter().zip(spans) {
        println!(
            "{}\t{draws}\t{window}\t{name}\t{}\t{:.3}\t{:.3}",
            args[0],
            v.calls,
            v.total as f64 / 1000. / draws as f64,
            v.max as f64 / 1000.
        );
    }
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    const Q: &str = "Q_MEASURE n=3000 draws=3001 fps=500.0 calls=3001 throughput=true\n";
    const C:&str="Q_CPU seq=2 start_ns=50000000000 end_ns=56003000000 errors=0 hidden=6003/60030000/20000 maximized=0/0/0 keep=3001/90030000/50000 submit=3001/30010000/12000\n";
    #[test]
    fn both_platforms() {
        let (d, _, s) = parse(true, Q, C).unwrap();
        assert_eq!(s[2].total / d, 30000);
        let off = Q.replace("calls=3001 throughput=true", "calls=0 throughput=<null>");
        assert!(parse(false, &off, C).is_err());
        assert!(parse(
            false,
            &off,
            &C.replace("submit=3001/30010000/12000", "submit=0/0/0")
        )
        .is_ok());
    }
    #[test]
    fn raw_bounds() {
        let mut log = format!("{Q}Q_EDGES 42 0 3043 0\n");
        for i in (0..3000).step_by(64) {
            let chunk = vec![2000; 64.min(3000 - i)];
            log.push_str(&format!("Q_RAW {i} {chunk:?}\n"));
        }
        let edge = C.replace("56003000000", "56050000000");
        parse(true, &log, &edge).unwrap();
        // Both retain 500.00 FPS when rounded, only the shorter window must fail.
        assert!(parse(true, &log.replacen("2000", "1999", 1), &edge).is_err());
        parse(true, &log.replacen("2000", "2001", 1), &edge).unwrap();
        for bad in [
            log.replace("Q_RAW 64 ", "Q_RAW 0 "),
            log.replace("Q_RAW", "NONE"),
            log.replace("Q_EDGES", "NONE"),
            log.replace("2000, ", "0, "),
            log.replace("fps=500.0", "fps=500.1"),
        ] {
            assert!(parse(true, &bad, C).is_err());
        }
    }
    #[test]
    fn reject() {
        for bad in [
            String::new(),
            format!("{C}{C}"),
            C.replace("seq=2", "seq=3"),
            C.replace("errors=0", "errors=1"),
            C.replace("56003000000", "50000000000"),
            C.replace("56003000000", "57003000000"),
            C.replace("6003/60030000/20000", "0/0/0"),
            C.replace("3001/30010000/12000", "0/0/0"),
            C.replace("submit=3001", "submit=3000"),
            C.replace("/12000", "/99999999"),
            C.replace("90030000", "30000000"),
            C.replace("hidden=", "wrong="),
            format!("{C}Q_CPU seq=3"),
        ] {
            assert!(parse(true, Q, &bad).is_err(), "{bad}");
        }
    }
}
