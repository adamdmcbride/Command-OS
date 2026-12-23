// SPDX-License-Identifier: MIT
//! Whole-device engine deltas from a completed Gamescope transaction.
//! Input must already have passed the operator's independent receipt checks.
use std::{env, fs, process::ExitCode};

type Result<T> = std::result::Result<T, &'static str>;
#[derive(Clone, Copy, Default, Debug, PartialEq)]
struct Engine {
    jobs: u64,
    ns: u64,
}
#[derive(Default, Debug)]
struct Sample {
    at: u64,
    data: [Engine; 6],
}
const NAMES: [&str; 6] = ["bin", "render", "tfu", "csd", "cache_clean", "cpu"];
const HEADER: &str = "queue\ttimestamp\tjobs\truntime";
fn check(value: bool) -> Result<()> {
    value
        .then_some(())
        .ok_or("malformed or incomplete transaction")
}
fn number(token: Option<&str>) -> Result<u64> {
    token.and_then(|t| t.parse().ok()).ok_or("counter")
}
impl Sample {
    fn read<'a>(lines: &mut impl Iterator<Item = &'a str>) -> Result<Self> {
        let mut sample = Self::default();
        for (i, name) in NAMES.iter().enumerate() {
            let mut row = lines.next().ok_or("incomplete sample")?.split_whitespace();
            check(row.next() == Some(*name))?;
            let at = number(row.next())?;
            check(at > 0 && (i == 0 || sample.at == at))?;
            sample.at = at;
            sample.data[i] = Engine {
                jobs: number(row.next())?,
                ns: number(row.next())?,
            };
            check(row.next().is_none())?;
        }
        Ok(sample)
    }
    fn minus(&self, b: &Self) -> Result<Self> {
        check(self.at > b.at)?;
        let mut diff = Self {
            at: self.at - b.at,
            ..Self::default()
        };
        for ((out, v), u) in diff.data.iter_mut().zip(self.data).zip(b.data) {
            out.jobs = v.jobs.checked_sub(u.jobs).ok_or("job counter decreased")?;
            out.ns = v.ns.checked_sub(u.ns).ok_or("time counter decreased")?;
        }
        Ok(diff)
    }
}
fn analyze(log: &str, api: &str) -> Result<Sample> {
    let mut samples = Vec::new();
    let mut lines = log.lines();
    let mut matches = 0;
    let mut exit = false;
    let mut complete = false;
    let mut started = false;
    let mut closed = false;
    let mut ids = None;
    while let Some(l) = lines.next() {
        check(!closed)?;
        if l.starts_with("START command ") {
            check(!started && l.starts_with(&format!("START command {api} ")))?;
            started = true;
        } else if l == HEADER || l.starts_with("/sys/class/drm/renderD128/device/gpu_stats ") {
            check(started && !exit && samples.len() < 3)?;
            check(if samples.len() == 1 {
                l.strip_prefix("/sys/class/drm/renderD128/device/gpu_stats ") == Some(HEADER)
            } else {
                l == HEADER
            })?;
            samples.push(Sample::read(&mut lines)?);
        } else if l.starts_with("GS_MAP_MATCH ") {
            let (names, tick) = l.split_once(" tick=").ok_or("missing tick")?;
            check(
                samples.len() == 2
                    && names == *ids.get_or_insert(names)
                    && number(Some(tick))? == 4 * (matches + 1),
            )?;
            matches += 1;
        } else if l.starts_with("GS_EXIT ") {
            check(
                !exit && samples.len() == 3 && matches == 4 && l.starts_with("GS_EXIT 0 peak_mc="),
            )?;
            exit = true;
        } else if l.starts_with("COMMAND_COMPLETE ") {
            check(exit && !complete && l == format!("COMMAND_COMPLETE {api}"))?;
            complete = true;
        } else if l.starts_with("LOCKS_CLOSED ") {
            check(complete && l == "LOCKS_CLOSED acquired=1 result=0")?;
            closed = true;
        }
    }
    check(closed)?;
    samples[1].minus(&samples[0])?;
    let d = samples[2].minus(&samples[1])?;
    check(d.data[1].jobs > 0 && d.data[1].ns > 0)?;
    Ok(d)
}
fn run() -> Result<()> {
    let mut args = env::args().skip(1);
    let api = args.next().ok_or("expected vk or es and log/out file")?;
    check(matches!(&*api, "vk" | "es"))?;
    let path = args.next().ok_or("log/out")?;
    check(args.next().is_none())?;
    let bytes = fs::read(path).map_err(|_| "read")?;
    let d = analyze(std::str::from_utf8(&bytes).map_err(|_| "encoding")?, &api)?;
    println!("api\tengine\telapsed_ns\tjobs\truntime_ns\tjobs_per_s\truntime_ms_per_s");
    for (name, v) in NAMES.iter().zip(d.data) {
        println!(
            "{api}\t{name}\t{}\t{}\t{}\t{:.3}\t{:.3}",
            d.at,
            v.jobs,
            v.ns,
            v.jobs as f64 * 1e9 / d.at as f64,
            v.ns as f64 * 1e3 / d.at as f64
        );
    }
    Ok(())
}
fn main() -> ExitCode {
    match run() {
        Ok(()) => ExitCode::SUCCESS,
        Err(msg) => {
            eprintln!("invalid: {msg}");
            ExitCode::FAILURE
        }
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn negative_delta() {
        let mut a = Sample {
            at: 3,
            ..Default::default()
        };
        let mut b = Sample {
            at: 2,
            ..Default::default()
        };
        b.data[2].jobs = 1;
        assert!(a.minus(&b).is_err());
        a.data[2].jobs = 2;
        b.data[2].ns = 2;
        assert!(a.minus(&b).is_err());
        a.data[2].ns = 8;
        assert_eq!(a.minus(&b).unwrap().data[2], Engine { jobs: 1, ns: 6 });
        assert!(a.minus(&a).is_err());
    }
    #[test]
    fn malformed() {
        for text in [
            "",
            "render 2 3 4",
            "bin 2 3 4\nrender 3 3 4",
            "bin 2 3 4 5",
            "bin 2 3 -1",
        ] {
            assert!(Sample::read(&mut text.lines()).is_err());
        }
    }
}
