// SPDX-License-Identifier: MIT
//! Join i915 per-client in-flight memory with a *system* perf interval.
//! No interpolation across zero, missing or ambiguous samples.
#[derive(Clone, Copy, Debug)]
pub struct Span {
    pub left: u64,
    pub right: u64,
    pub busy_ns: u64,
}
fn number(s: &str) -> Result<u64, String> {
    s.parse().map_err(|_| format!("invalid counter {s}"))
}
pub fn nanos(s: &str) -> Result<u64, String> {
    let (seconds, fraction) = s.trim().split_once('.').ok_or("timestamp")?;
    if fraction.len() != 9 {
        return Err("perf timestamps must have nine fractional digits".into());
    }
    number(seconds)?
        .checked_mul(1_000_000_000)
        .and_then(|n| n.checked_add(number(fraction).ok()?))
        .ok_or("timestamp overflow".into())
}
// Absolute monotonic times. The uncertainty interval [earliest,latest] bounds
// when perf started counting. Only accept the guaranteed part of each bin.
pub fn spans(csv: &str, earliest: u64, latest: u64) -> Result<Vec<Span>, String> {
    let rows = append(csv, earliest, latest, &mut 0)?;
    if rows.is_empty() {
        return Err("missing system counters".into());
    }
    Ok(rows)
}
pub fn append(
    csv: &str,
    earliest: u64,
    latest: u64,
    previous: &mut u64,
) -> Result<Vec<Span>, String> {
    if latest < earliest || latest - earliest >= 200_000_000 {
        return Err("unbounded perf start".into());
    }
    let mut end = *previous;
    let mut rows = Vec::new();
    let mut lines = csv.lines().filter(|l| !l.trim().is_empty());
    while let Some(first) = lines.next() {
        let mut busy = 0;
        let mut t = 0;
        for (i, (line, name, unit)) in [
            (first, "i915/rcs0-busy/", "ns"),
            (
                lines.next().ok_or("missing package energy")?,
                "power/energy-pkg/",
                "Joules",
            ),
            (
                lines.next().ok_or("missing GPU energy")?,
                "power/energy-gpu/",
                "Joules",
            ),
        ]
        .into_iter()
        .enumerate()
        {
            let f: Vec<_> = line.split(',').map(str::trim).collect();
            if f.len() < 6 || f[2] != unit || f[3] != name || f[5] != "100.00" || number(f[4])? == 0
            {
                return Err(format!("incomplete system counter {name}"));
            }
            let when = nanos(f[0])?;
            if i == 0 {
                t = when;
                busy = number(f[1])?;
            } else {
                let joules = f[1].parse::<f64>().map_err(|_| "bad energy")?;
                if when != t || !joules.is_finite() || joules < 0.0 {
                    return Err("energy interval".into());
                }
            }
        }
        if t <= end || t - end > 500_000_000 || busy > t - end + 10_000_000 {
            return Err("invalid counter timeline".into());
        }
        let left = latest.checked_add(end).ok_or("time overflow")?;
        let right = earliest.checked_add(t).ok_or("time overflow")?;
        if right > left {
            rows.push(Span {
                left,
                right,
                busy_ns: busy,
            })
        }
        end = t;
    }
    *previous = end;
    Ok(rows)
}
pub fn overlaps(rows: &[Span], begin: u64, finish: u64, active: u64) -> bool {
    active > 0
        && begin <= finish
        && rows
            .iter()
            .any(|bin| bin.busy_ns > 0 && begin > bin.left && finish <= bin.right)
}
pub fn system(text: &str, bits: u32) -> Result<Vec<Span>, String> {
    let mut bounds = None;
    let mut csv = String::new();
    for line in text
        .lines()
        .filter_map(|l| l.strip_prefix(&format!("system-perf {bits} ")))
    {
        if let Some(times) = line.strip_prefix("origin ") {
            if bounds.is_some() {
                return Err("duplicate origin".into());
            }
            let (lo, hi) = times.split_once(' ').ok_or("perf origin")?;
            bounds = Some((number(lo)?, number(hi)?));
        } else {
            csv.push_str(line);
            csv.push('\n');
        }
    }
    let (lo, hi) = bounds.ok_or("no perf time bounds")?;
    spans(&csv, lo, hi)
}
pub fn client(rows: &[Span], part: &str, pid: &str, id: &str) -> Result<usize, String> {
    let mut count = 0;
    let mut prior = 0;
    let mut generation = None;
    for line in part.lines().filter_map(|l| l.strip_prefix("drm-client ")) {
        let fields: Vec<_> = line.split_whitespace().collect();
        if fields.len() != 6 || fields[0] != id || fields[1] != pid {
            return Err("foreign client".into());
        }
        let identity = number(fields[2])?;
        if identity == 0 || generation.replace(identity).is_some_and(|g| g != identity) {
            return Err("PID reuse".into());
        }
        let begin = number(fields[3])?;
        let end = number(fields[4])?;
        if begin <= prior || end < begin {
            return Err("invalid client timeline".into());
        }
        prior = end;
        if overlaps(rows, begin, end, number(fields[5])?) {
            count += 1
        }
    }
    if count == 0 {
        return Err(format!("no matched active i915 sample for {id}"));
    }
    Ok(count)
}

#[cfg(test)]
mod tests {
    use super::*;
    const CSV:&str="0.200000000,15000000,ns,i915/rcs0-busy/,200000000,100.00,,\n0.200000000,0.98,Joules,power/energy-pkg/,200000000,100.00,,\n0.200000000,0.20,Joules,power/energy-gpu/,200000000,100.00,,\n";
    #[test]
    fn increment_matches_complete_stream() {
        let next = CSV.replace("0.200000000,", "0.400000000,");
        let mut cursor = 0;
        let first = append(CSV, 100, 200, &mut cursor).unwrap();
        assert_eq!(cursor, 200_000_000);
        assert!(append(CSV, 100, 200, &mut cursor).is_err());
        let second = append(&next, 100, 200, &mut cursor).unwrap();
        let whole = spans(&format!("{CSV}{next}"), 100, 200).unwrap();
        assert_eq!(first[0].right, whole[0].right);
        assert_eq!(second[0].left, whole[1].left);
        assert_eq!(second[0].right, whole[1].right);
        assert_eq!(cursor, 400_000_000);
    }
    #[test]
    fn require_both() {
        let rows = spans(CSV, 100, 200).unwrap();
        assert!(overlaps(&rows, 201, 220, 4));
        for (a, b, k) in [
            (99, 101, 5),
            (198, 203, 5),
            (201, 210, 0),
            (211, 203, 5),
            (232, 200000101, 2),
        ] {
            assert!(!overlaps(&rows, a, b, k));
        }
        let idle = spans(&CSV.replace("15000000", "0"), 100, 200).unwrap();
        assert!(!overlaps(&idle, 201, 210, 5));
    }
    #[test]
    fn reject_invalid() {
        for broken in [
            CSV.replace("100.00", "60.00"),
            CSV.replace("0.20,J", "NaN,J"),
            CSV.repeat(2),
            CSV.replace("15000000", "<not supported>"),
            CSV.replace("rcs0", "bcs0"),
        ] {
            assert!(spans(&broken, 0, 0).is_err());
        }
        assert!(spans(CSV, 1, 0).is_err());
        assert!(spans(CSV, 0, 200000000).is_err());
    }
    #[test]
    fn keep_pid_and_abi() {
        let mut log = "system-perf 32 origin 90 100\n".to_string();
        for l in CSV.lines() {
            log.push_str(&format!("system-perf 32 {l}\n"));
        }
        assert!(system(&log, 64).is_err());
        let rows = system(&log, 32).unwrap();
        let proof = "drm-client stock-32-9 112 786 200 250 42\n";
        let test = |text: &str| client(&rows, text, "112", "stock-32-9");
        assert_eq!(test(proof).unwrap(), 1);
        for (key, value) in [
            ("32", "64"),
            ("112", "113"),
            (" 42", " 0"),
            ("stock", "iris77"),
        ] {
            assert!(test(&proof.replace(key, value)).is_err());
        }
        assert!(test(&format!(
            "{proof}drm-client stock-32-9 112 921 251 280 51\n"
        ))
        .is_err());
    }
}
