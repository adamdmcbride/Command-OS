// SPDX-License-Identifier: MIT
// Collect from a renderer in our own test unit. No changes to device state.
// The system perf stream is supplied independently by the operator.
use std::time::Duration;
use std::{
    env, fs,
    io::{self, BufRead, Write},
    path::Path,
    process::ExitCode,
};
mod telemetry;

#[cfg(all(target_os = "linux", target_arch = "x86_64"))]
fn now() -> Result<u64, String> {
    #[repr(C)]
    struct Timespec {
        sec: i64,
        nsec: i64,
    }
    unsafe extern "C" {
        fn clock_gettime(clock: i32, stamp: *mut Timespec) -> i32;
    }
    let mut t = Timespec { sec: 0, nsec: 0 };
    // Linux x86-64 CLOCK_MONOTONIC. Same clock in the host and Wine unit.
    if unsafe { clock_gettime(1, &mut t) } != 0 {
        return Err("monotonic clock".into());
    }
    Ok(t.sec as u64 * 1_000_000_000 + t.nsec as u64)
}
#[cfg(not(all(target_os = "linux", target_arch = "x86_64")))]
fn now() -> Result<u64, String> {
    Err("live sampling requires x86-64 Linux".into())
}

fn active(s: &str) -> Result<u64, String> {
    if !s.lines().any(|l| {
        l.strip_prefix("drm-driver:")
            .is_some_and(|x| x.trim() == "i915")
    }) {
        return Ok(0);
    }
    let mut peak = 0;
    for field in s.lines().filter_map(|l| l.strip_prefix("drm-active-")) {
        let (region, value) = field.split_once(':').ok_or("invalid fdinfo")?;
        if region.is_empty() || region.contains(char::is_whitespace) {
            return Err("invalid fdinfo".into());
        }
        let mut words = value.split_whitespace();
        let size = words.next().ok_or("missing size")?;
        if !size.bytes().all(|c| c.is_ascii_digit()) {
            return Err("invalid size".into());
        }
        let count = size.parse::<u64>().map_err(|_| "invalid size")?;
        // drm_fdinfo_print_size emits zero and non-KiB multiples as bare bytes.
        // An idle sample must let the observer continue without counting a hit.
        let kib = match words.next() {
            None | Some("B") => count.div_ceil(1024),
            Some("KiB") => count,
            Some("MiB") => count.checked_mul(1024).ok_or("overflow")?,
            _ => return Err("unknown memory units".into()),
        };
        if words.next().is_some() {
            return Err("invalid fdinfo".into());
        }
        peak = peak.max(kib);
    }
    Ok(peak)
}
fn slurp(file: impl AsRef<Path>) -> Result<String, String> {
    fs::read_to_string(file).map_err(|e| e.to_string())
}
fn identity(root: &Path, expected: &str) -> Option<u64> {
    let stat = fs::read_to_string(root.join("stat")).ok()?;
    let (_, after) = stat.split_once(&format!("({expected}) "))?;
    after.split_whitespace().nth(19)?.parse().ok()
}
fn observe(pid: &str, id: &str, kit: &str) -> Result<(), String> {
    if pid.parse::<u32>().unwrap_or(0) <= 1 {
        return Err("pid".into());
    }
    let fields: Vec<_> = id.split('-').collect();
    let [route @ ("stock" | "iris77"), bits @ ("32" | "64"), api @ ("9" | "11")] = fields[..]
    else {
        return Err("route".into());
    };
    let p = Path::new("/proc").join(pid);
    let unit = slurp("/proc/self/cgroup")?;
    if unit != slurp(p.join("cgroup"))?
        || !unit.contains("/iris77dx-")
        || !unit.trim_end().ends_with(".service")
    {
        return Err("outside private test service".into());
    }
    let comm = format!("d{api}-{bits}.exe");
    let generation = identity(&p, &comm).ok_or("renderer identity")?;
    let lib = if bits == "64" { "lib" } else { "lib32" };
    let driver = if route == "stock" {
        format!("/opt/command-os/graphics/{lib}/libvulkan_intel_hasvk.so")
    } else {
        format!("{kit}/hasvk{bits}.so")
    };
    let dll = format!("{kit}/{route}/{bits}/d3d{api}.dll");
    let until = now()? + 38_000_000_000;
    let mut samples = 0;
    while now()? < until && identity(&p, &comm) == Some(generation) {
        let begin = now()?;
        let maps = fs::read_to_string(p.join("maps")).unwrap_or_default();
        if maps.contains("libvulkan_lvp")
            || maps.contains("libvulkan_intel.so")
            || maps
                .lines()
                .any(|l| l.contains("hasvk") && !l.ends_with(&driver))
        {
            return Err("unexpected ICD".into());
        }
        if [&driver[..], &dll[..], "/winevulkan.so"]
            .iter()
            .all(|key| maps.lines().any(|l| l.ends_with(key)))
        {
            let mut peak = 0;
            if let Ok(fds) = fs::read_dir(p.join("fdinfo")) {
                for entry in fds.flatten() {
                    if let Ok(data) = fs::read_to_string(entry.path()) {
                        peak = peak.max(active(&data)?);
                    }
                }
            }
            if peak > 0 && identity(&p, &comm) == Some(generation) {
                let end = now()?;
                println!("drm-client {id} {pid} {generation} {begin} {end} {peak}");
                samples += 1;
            }
        }
        std::thread::sleep(Duration::from_millis(12));
    }
    if samples == 0 {
        return Err("no mapped i915 activity".into());
    }
    Ok(())
}
fn perf(bits: &str, first: &str) -> Result<(), String> {
    let lower = first.parse::<u64>().map_err(|_| "origin")?;
    let mut upper = u64::MAX;
    let mut csv = String::new();
    let mut group = String::new();
    let mut lines = 0;
    let mut cursor = 0;
    let mut out = io::stdout().lock();
    for l in io::stdin().lock().lines() {
        let received = now()?;
        let line = l.map_err(|e| e.to_string())?;
        if line.trim().is_empty() {
            continue;
        }
        let t = telemetry::nanos(line.split_once(',').ok_or("perf data")?.0)?;
        // Fix the bounds on the first complete interval. The per-probe
        // reader must be able to validate a prefix while perf is running.
        if lines < 3 {
            upper = upper.min(received.checked_sub(t).ok_or("clock origin")?);
        }
        group.push_str(&format!("system-perf {bits} {line}\n"));
        csv.push_str(&line);
        csv.push('\n');
        lines += 1;
        if lines % 3 == 0 {
            let rows = telemetry::append(&csv, lower, upper, &mut cursor)?;
            if lines == 3 {
                if rows.is_empty() {
                    return Err("first interval too short".into());
                }
                group.insert_str(0, &format!("system-perf {bits} origin {lower} {upper}\n"));
            }
            out.write_all(group.as_bytes())
                .and_then(|_| out.flush())
                .map_err(|e| e.to_string())?;
            group.clear();
            csv.clear();
        }
    }
    if lines == 0 || !group.is_empty() {
        return Err("empty or incomplete perf stream".into());
    }
    writeln!(out, "system-complete {bits} {}", lines / 3).map_err(|e| e.to_string())?;
    Ok(())
}
// The older compute captures have a recorded nominal 200 ms start delay.
// Use them only to test compatibility of the parser and interval matching.
fn replay(dir: &str) -> Result<(), String> {
    let dir = Path::new(dir);
    let samples = slurp(dir.join("samples.tsv"))?;
    let csv = slurp(dir.join("perf.csv"))?;
    let bins = telemetry::spans(&csv, 0, 0)?;
    let (mut positive, mut matched) = (0, 0);
    for s in samples.lines().skip(1) {
        let f: Vec<_> = s.split_whitespace().collect();
        if f.len() != 7 {
            return Err("sample format".into());
        }
        let t = (f[0].parse::<u64>().map_err(|_| "time")? + 200) * 1_000_000;
        let active = f[6].parse::<u64>().map_err(|_| "amount")?;
        if active > 0 {
            positive += 1;
        }
        if telemetry::overlaps(&bins, t, t + 999999, active) {
            matched += 1;
        }
    }
    println!(
        "offline-compute active={positive} matched={matched} intervals={} nominal_offset_ms=200",
        bins.len()
    );
    if matched == 0 {
        return Err("no overlap".into());
    }
    Ok(())
}
fn run() -> Result<(), String> {
    let a: Vec<String> = env::args().skip(1).collect();
    let args: Vec<_> = a.iter().map(String::as_str).collect();
    match args[..]{
        ["observe",pid,id,kit]=>observe(pid,id,kit),
        ["now"]=>{println!("{}",now()?);Ok(())},
        ["perf",bits @ ("32"|"64"),first]=>perf(bits,first),
        ["check",bits @ ("32"|"64"),pid,id,sys,probe]=>{
            if id.split('-').nth(1) != Some(bits) || pid.parse::<u32>().unwrap_or(0) <= 1 {
                return Err("renderer ABI or PID".into());
            }
            let bins=telemetry::system(&slurp(sys)?,bits.parse().unwrap())?;
            let count=telemetry::client(&bins,&slurp(probe)?,pid,id)?;
            println!("overlap {id} pid={pid} samples={count}");
            Ok(())
        },
        ["replay",dir]=>replay(dir),
        _=>Err("use now, observe PID ID KIT, perf BITS ORIGIN, check BITS PID ID SYSTEM CLIENT or replay FOLDER".into()),
    }
}
fn main() -> ExitCode {
    match run() {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("activity: {e}");
            ExitCode::FAILURE
        }
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn linux_units_and_idle_to_active_transition() {
        let fd = |value: &str| {
            active(&format!(
                "drm-driver:\ti915\ndrm-resident-system0:\t10 MiB\ndrm-active-system0:\t{value}\n"
            ))
        };
        let trace = ["0", "0", "4097", "4 KiB", "1 MiB", "0"].map(|s| fd(s).unwrap());
        assert_eq!(trace, [0, 0, 5, 4, 1024, 0]);
        for bad in [
            "",
            "-1",
            "+1",
            "one",
            "18446744073709551616",
            "18446744073709551615 MiB",
            "5 GB",
            "1 KiB extra",
        ] {
            assert!(fd(bad).is_err(), "{bad}");
        }
        for bad in [
            "drm-active-: 20",
            "drm-active-system0 20",
            "drm-active-wrong region: 20",
        ] {
            assert!(active(&format!("drm-driver: i915\n{bad}")).is_err());
        }
    }

    #[test]
    fn idle_region_does_not_mask_other_regions() {
        assert_eq!(
            active("drm-driver: i915\ndrm-active-system0: 4 KiB\ndrm-active-system1: 0\n").unwrap(),
            4
        );
        assert_eq!(
            active("drm-driver: i915\ndrm-active-system0: 0\ndrm-resident-system0: 2 MiB\n")
                .unwrap(),
            0
        );
    }

    #[test]
    fn active_only() {
        let sample =
            "drm-driver:\ti915\ndrm-resident-system0: 42 MiB\ndrm-active-system0: 16 KiB\n";
        assert_eq!(active(sample).unwrap(), 16);
        assert_eq!(active(&sample.replace("16 KiB", "0 KiB")).unwrap(), 0);
        assert_eq!(active(&sample.replace("i915", "other")).unwrap(), 0);
        assert_eq!(active(&sample.replace("16 KiB", "2048 B")).unwrap(), 2);
        assert!(active(&sample.replace("16 KiB", "-1 KiB")).is_err());
    }
}
