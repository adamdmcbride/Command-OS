//! Temporary CPU and Iris ceilings for the HSW14 MacBookPro11,1.
//! No dependencies. Only the diagnostic build can request an out-of-range limit.
use std::os::unix::fs::{MetadataExt, OpenOptionsExt};
use std::{
    env,
    fs::{self, File},
    io::{self, Write},
    path::Path,
    process::{Command, ExitCode},
    thread::sleep,
    time::{Duration, Instant},
};
type R<T> = io::Result<T>;
const RUN: &str = "/run/command-clocks";
const MARK: &str = "/run/command-clocks/armed";
const LOCK: &str = "/home/deck/command-hardware-test/iris16/run.lock";
const FAN: &str = "/run/command-cooling.request";
const MAX: &str = "/sys/class/drm/card0/gt_max_freq_mhz";
const BOOST: &str = "/sys/class/drm/card0/gt_boost_freq_mhz";
const UNIT: &str = "command-clocks.service";
#[cfg(not(any(diagnostic, power_test)))]
const PROG: &str = "/usr/local/sbin/command-clocks";
mod power;
const CPU_STOCK: u32 = 2900000;
const GPU_STOCK: u32 = 1100;
const TICK: Duration = Duration::from_millis(100);

#[derive(Clone, Copy, Debug, PartialEq)]
struct Profile {
    cpu: u32,
    gpu: u32,
    cool: bool,
}
fn profile(name: &str) -> R<Profile> {
    let (cpu, gpu, cool) = match name {
        "balanced" => (2400000, 600, false),
        "gaming" => (2000000, 850, true),
        "maximum" => (CPU_STOCK, GPU_STOCK, true),
        key if power::watts(key).is_some() => (CPU_STOCK, GPU_STOCK, true),
        #[cfg(diagnostic)]
        "range" => (CPU_STOCK, GPU_STOCK, true),
        // Same CPU ceiling as balanced to isolate GPU scaling.
        #[cfg(diagnostic)]
        "low" => (2400000, 350, true),
        _ => return Err(io::Error::other("unknown profile")),
    };
    Ok(Profile { cpu, gpu, cool })
}
fn check(ok: bool, why: &str) -> R<()> {
    if ok {
        Ok(())
    } else {
        Err(io::Error::other(why.to_owned()))
    }
}
fn get(p: &str) -> R<String> {
    Ok(fs::read_to_string(p)
        .map_err(|e| io::Error::other(format!("{p}: {e}")))?
        .trim()
        .to_owned())
}
fn num(p: &str) -> R<u32> {
    get(p)?.parse().map_err(io::Error::other)
}
fn write_value(p: &str, value: u32) -> R<()> {
    let mut f = File::options().write(true).custom_flags(0x20000).open(p)?; // O_NOFOLLOW on Linux
    f.write_all(format!("{value}\n").as_bytes())
}
fn set(p: &str, value: u32) -> R<()> {
    // Always replace the CPU QoS request on rollback, even if the old
    // effective ceiling still appears while policy work is pending.
    let cpu_limit = p.ends_with("/scaling_max_freq");
    if (cpu_limit && value == CPU_STOCK) || num(p)? != value {
        write_value(p, value)?;
    }
    let start = Instant::now();
    let mut got = num(p)?;
    while cpu_limit && got != value && start.elapsed() < Duration::from_millis(250) {
        sleep(Duration::from_millis(5));
        got = num(p)?;
    }
    check(got == value, &format!("{p}: requested {value}, got {got}"))
}
fn policy(i: u32, key: &str) -> String {
    format!("/sys/devices/system/cpu/cpufreq/policy{i}/{key}")
}
fn cpu(i: u32) -> String {
    policy(i, "scaling_max_freq")
}
fn verify_host() -> R<()> {
    for (path, want) in [
        ("/sys/class/dmi/id/product_name", "MacBookPro11,1"),
        ("/proc/sys/kernel/osrelease", "7.4.0-rc7-command-hsw14"),
        ("/sys/devices/system/cpu/online", "0-3"),
        ("/sys/devices/system/cpu/intel_pstate/no_turbo", "0"),
        ("/sys/devices/system/cpu/intel_pstate/max_perf_pct", "100"),
        ("/sys/class/drm/card0/device/vendor", "0x8086"),
        ("/sys/class/drm/card0/device/device", "0x0a2e"),
        ("/sys/class/drm/card0/gt_RP0_freq_mhz", "1100"),
        ("/sys/class/drm/card0/gt_min_freq_mhz", "200"),
    ] {
        check(get(path)? == want, path)?;
    }
    check(
        get("/proc/cpuinfo")?.contains("i5-4258U"),
        "wrong processor",
    )?;
    for i in 0..4 {
        check(
            num(&policy(i, "cpuinfo_max_freq"))? == CPU_STOCK
                && num(&policy(i, "scaling_min_freq"))? == 800000
                && get(&policy(i, "scaling_governor"))? == "schedutil",
            "CPU policy mismatch",
        )?;
    }
    Ok(())
}
fn matches_limits(p: Profile) -> R<()> {
    check(
        num(MAX)? == p.gpu && num(BOOST)? == p.gpu,
        "GPU ceiling changed",
    )?;
    for i in 0..4 {
        check(num(&cpu(i))? == p.cpu, "CPU ceiling changed")?;
    }
    Ok(())
}
fn change(p: Profile) -> R<()> {
    for i in 0..4 {
        set(&cpu(i), p.cpu)?;
    }
    set(BOOST, p.gpu)?;
    set(MAX, p.gpu)?;
    matches_limits(p)
}
// Attempt every reset even if one sysfs file is unavailable. Only armed after
// confirming the exact stock baseline under exclusive ownership.
fn restore() -> R<()> {
    power::restore()?;
    if !Path::new(MARK).try_exists()? {
        return Ok(());
    }
    let mut errs = Vec::new();
    for (key, want) in [(MAX.to_owned(), GPU_STOCK), (BOOST.to_owned(), GPU_STOCK)]
        .into_iter()
        .chain((0..4).map(|i| (cpu(i), CPU_STOCK)))
    {
        let reset = set(&key, want);
        if let Err(e) = reset {
            errs.push(format!("{key} {e}"));
        }
    }
    check(errs.is_empty(), &errs.join(", "))?;
    matches_limits(profile("maximum")?)?;
    fs::remove_file(MARK)?;
    println!("RESTORED cpu_khz=2900000 gpu_mhz=1100 boost=1100");
    Ok(())
}
fn safe_open(path: &str) -> R<File> {
    let f = File::options()
        .read(true)
        .custom_flags(0x20800)
        .open(path)?; // O_NONBLOCK | O_NOFOLLOW
    check(f.metadata()?.is_file(), "bad lock file")?;
    Ok(f)
}
fn cooling() -> R<File> {
    let f = safe_open(FAN)?;
    f.try_lock_shared().map_err(io::Error::from)?;
    Ok(f)
}
fn sensor(name: &str, field: &str) -> R<String> {
    for n in 0..32 {
        let p = format!("/sys/class/hwmon/hwmon{n}");
        if get(&format!("{p}/name")).as_deref().ok() == Some(name) {
            return Ok(format!("{p}/{field}"));
        }
    }
    Err(io::Error::other("sensor not found"))
}
fn login(args: &[&str]) -> R<String> {
    let out = Command::new("/usr/bin/loginctl").args(args).output()?;
    check(out.status.success(), "loginctl failed")?;
    Ok(String::from_utf8_lossy(&out.stdout).trim().to_owned())
}
fn seat() -> R<String> {
    let s = login(&["show-seat", "seat0", "-p", "ActiveSession", "--value"])?;
    check(
        !s.is_empty() && s.bytes().all(|b| b.is_ascii_digit()),
        "no active session",
    )?;
    let state = login(&[
        "show-session",
        &s,
        "-p",
        "Active",
        "-p",
        "User",
        "-p",
        "VTNr",
        "-p",
        "LockedHint",
    ])?;
    check(
        ["Active=yes", "User=1000", "VTNr=1", "LockedHint=no"]
            .iter()
            .all(|k| state.lines().any(|l| l == *k)),
        "desktop locked or inactive",
    )?;
    for e in fs::read_dir("/proc")? {
        let e = e?;
        if e.file_name()
            .as_encoded_bytes()
            .iter()
            .all(u8::is_ascii_digit)
        {
            if let Ok(name) = fs::read_to_string(e.path().join("comm")) {
                check(
                    !matches!(
                        name.trim(),
                        "omarchy-screens" | "hyprlock" | "swaylock" | "kscreenlocker_g"
                    ),
                    "idle animation or screen lock",
                )?;
            }
        }
    }
    Ok(s)
}
fn counters() -> R<Vec<u32>> {
    let mut v = vec![];
    for i in 0..4 {
        for field in ["core", "package"] {
            v.push(num(&format!(
                "/sys/devices/system/cpu/cpu{i}/thermal_throttle/{field}_throttle_count"
            ))?);
        }
    }
    Ok(v)
}
fn oom() -> R<String> {
    get("/sys/fs/cgroup/user.slice/memory.events")?
        .lines()
        .find(|l| l.starts_with("oom_kill "))
        .map(str::to_owned)
        .ok_or(io::Error::other("missing oom counter"))
}
fn conditions(temp: u32, rpm: u32, ac: u32) -> R<()> {
    check(ac == 1, "AC disconnected")?;
    check(
        (10000..75000).contains(&temp),
        "temperature outside run limits",
    )?;
    check((900..=7000).contains(&rpm), "fan unavailable")
}
struct Watch {
    sid: String,
    throttle: Vec<u32>,
    oom0: String,
    temp: String,
    fan: String,
    cooling: Option<(File, Instant)>,
    last: Instant,
    peak: u32,
}
impl Watch {
    fn new(force: bool) -> R<Self> {
        let mut w = Self {
            sid: seat()?,
            throttle: counters()?,
            oom0: oom()?,
            temp: sensor("coretemp", "temp1_input")?,
            fan: sensor("applesmc", "fan1_input")?,
            cooling: None,
            last: Instant::now(),
            peak: 0,
        };
        check(
            num(&sensor("applesmc", "pwm1_enable")?)? == 2,
            "automatic fan control required",
        )?;
        if force || num(&w.temp)? >= 55000 {
            w.cooling = Some((cooling()?, Instant::now()));
        }
        let mut good = 0;
        for _ in 0..150 {
            let (t, rpm) = w.tick(false)?;
            if t < 55000
                && (w.cooling.is_none()
                    || (rpm >= 5800 && num(&sensor("applesmc", "fan1_min")?)? == 6199))
            {
                good += 1
            } else {
                good = 0
            }
            if good >= 10 {
                w.peak = t;
                println!("READY session={} temp_mC={t} fan_rpm={rpm}", w.sid);
                return Ok(w);
            }
            sleep(TICK);
        }
        Err(io::Error::other("cooling admission timeout"))
    }
    fn tick(&mut self, running: bool) -> R<(u32, u32)> {
        let t = num(&self.temp)?;
        let rpm = num(&self.fan)?;
        conditions(t, rpm, num("/sys/class/power_supply/ADP1/online")?)?;
        self.peak = self.peak.max(t);
        if t >= 60000 && self.cooling.is_none() {
            self.cooling = Some((cooling()?, Instant::now()));
        }
        if let Some((_, started)) = &self.cooling {
            if running && (started.elapsed() >= Duration::from_secs(5) || t >= 65000) {
                check(
                    rpm >= 5500 && num(&sensor("applesmc", "fan1_min")?)? == 6199,
                    "cooling request lost",
                )?;
            }
        }
        if self.last.elapsed() >= Duration::from_millis(600) {
            check(
                self.sid == seat()? && self.throttle == counters()? && self.oom0 == oom()?,
                "seat or health change",
            )?;
            self.last = Instant::now();
        }
        Ok((t, rpm))
    }
}

#[cfg(diagnostic)]
#[path = "diagnostic.rs"]
mod diagnostic;
fn duration(s: &str) -> R<u64> {
    let n = s.parse::<u64>().map_err(io::Error::other)?;
    check((1..=600).contains(&n), "duration must be 1 to 600 seconds")?;
    Ok(n)
}
fn work(name: &str, seconds: u64) -> R<()> {
    verify_host()?;
    let lock = safe_open(LOCK)?;
    lock.try_lock().map_err(io::Error::from)?;
    matches_limits(profile("maximum")?)?;
    let p = profile(name)?;
    let watts = power::watts(name);
    #[cfg(power_test)]
    check(
        watts.is_some(),
        "select a package limit for the lab workload",
    )?;
    if watts.is_some() || cfg!(power_test) {
        power::verify(None)?;
    }
    let mut w = Watch::new(p.cool || cfg!(diagnostic))?;
    matches_limits(profile("maximum")?)?;
    check(
        seat()? == w.sid && counters()? == w.throttle && oom()? == w.oom0,
        "admission changed",
    )?;
    if let Some(n) = watts {
        power::verify(None)?;
        File::create_new(power::ARMED)?;
        println!("ARMED {n}W");
    } else if !cfg!(power_test) {
        File::create_new(MARK)?;
    }
    let result = (|| {
        #[cfg(diagnostic)]
        if name == "range" {
            return diagnostic::range(&mut w);
        }
        if let Some(n) = watts {
            power::apply(n)?;
        } else if !cfg!(power_test) {
            change(p)?;
        }
        matches_limits(p)?;
        println!(
            "ACTIVE {name} cpu_khz={} gpu_mhz={} seconds={seconds}",
            p.cpu, p.gpu
        );
        #[cfg(diagnostic)]
        diagnostic::measure(&mut w, p)?;
        let mut policy = power::Policy::new(name);
        #[cfg(power_test)]
        if seconds == 4 || seconds == 30 {
            return power::experiment(&mut w, &mut policy, seconds);
        }
        let start = Instant::now();
        while start.elapsed() < Duration::from_secs(seconds) {
            let (t, _) = w.tick(true)?;
            matches_limits(p)?;
            if watts.is_some() {
                policy.update(t, start.elapsed())?;
                sleep(Duration::from_millis(50));
            } else {
                sleep(TICK);
            }
        }
        check(
            w.throttle == counters()? && w.oom0 == oom()? && w.sid == seat()?,
            "postflight changed",
        )
    })();
    restore()?;
    println!("END peak_mC={}", w.peak);
    result
}
fn in_unit() -> R<()> {
    check(
        get("/proc/self/cgroup")?
            .lines()
            .any(|s| s == "0::/system.slice/command-clocks.service"),
        "not managed by command-clocks.service",
    )?;
    let dir = fs::symlink_metadata(RUN)?;
    check(
        dir.is_dir() && dir.uid() == 0 && dir.mode() & 0o077 == 0,
        "runtime directory not private",
    )
}
fn run() -> R<()> {
    let args = env::args().skip(1).collect::<Vec<_>>();
    if let [flag] = args.as_slice() {
        if matches!(
            flag.as_str(),
            "--package" | "--package-cooling" | "--package-restore"
        ) {
            return power::package::run(flag);
        }
    }
    if args == ["status"] {
        verify_host()?;
        power::status()?;
        for i in 0..4 {
            println!("cpu{i}_max_khz={}", num(&cpu(i))?);
        }
        println!(
            "gpu_max_mhz={} boost_mhz={} temperature_mC={} fan_rpm={}",
            num(MAX)?,
            num(BOOST)?,
            num(&sensor("coretemp", "temp1_input")?)?,
            num(&sensor("applesmc", "fan1_input")?)?
        );
        return Ok(());
    }
    if args == ["--restore"] {
        in_unit()?;
        return restore();
    }
    if args.len() == 3 && args[0] == "--worker" {
        in_unit()?;
        return work(&args[1], duration(&args[2])?);
    }
    check(
        args.len() == 2,
        "usage: command-clocks status | {balanced|gaming|maximum|15w|20w|25w|28w|adaptive} SECONDS",
    )?;
    profile(&args[0])?;
    let seconds = duration(&args[1])?;
    let exe = env::current_exe()?;
    #[cfg(diagnostic)]
    let allowed = "/run/command-clock-test/check";
    #[cfg(power_test)]
    let allowed = "/run/command-power-test/check";
    #[cfg(not(any(diagnostic, power_test)))]
    let allowed = PROG;
    let meta = fs::metadata(&exe)?;
    check(
        exe == Path::new(allowed) && meta.uid() == 0 && meta.mode() & 0o022 == 0,
        "use installed root-owned binary",
    )?;
    let status = Command::new("/usr/bin/systemd-run")
        .args([
            "--quiet",
            "--wait",
            "--pipe",
            "--collect",
            "--expand-environment=no",
            "--unit",
            UNIT,
            "--service-type=exec",
            "-p",
            "RuntimeDirectory=command-clocks",
            "-p",
            "RuntimeDirectoryMode=0700",
            "-p",
            "TimeoutStopSec=5s",
            "-p",
            "NoNewPrivileges=yes",
            "-p",
            "UMask=0077",
            "-p",
            "LimitCORE=0",
            "-p",
            "MemoryMax=512M",
            "-p",
            "MemorySwapMax=0",
            "-p",
            &format!("RuntimeMaxSec={}s", seconds + 30),
            "-p",
            &format!("ExecStopPost={allowed} --restore"),
            allowed,
            "--worker",
            &args[0],
            &args[1],
        ])
        .status()?;
    check(status.success(), "profile failed or stopped, check status")
}
fn main() -> ExitCode {
    if let Err(e) = run() {
        eprintln!("command-clocks: {e}");
        ExitCode::FAILURE
    } else {
        ExitCode::SUCCESS
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn limits() {
        for key in ["balanced", "gaming", "maximum"] {
            let p = profile(key).unwrap();
            assert!((800000..=CPU_STOCK).contains(&p.cpu));
            assert!((200..=GPU_STOCK).contains(&p.gpu));
            assert_eq!(p.gpu % 50, 0);
        }
        assert!(profile("range").is_err());
        assert!(profile("low").is_err());
        assert!(profile("overclock").is_err());
        assert_eq!(profile("gaming").unwrap().cpu, 2000000);
        assert_eq!(profile("balanced").unwrap().gpu, 600);
        assert_eq!(profile("maximum").unwrap().gpu, 1100);
    }
    #[test]
    fn duration_limits() {
        for s in ["0", "-1", "601", "1000000", "1s", ""] {
            assert!(duration(s).is_err());
        }
        assert_eq!(duration("600").unwrap(), 600);
        assert!(duration("1").is_ok());
    }
    #[test]
    fn stop_gates() {
        assert!(conditions(48000, 1300, 1).is_ok());
        for (t, r, a) in [
            (0, 6000, 1),
            (75000, 6000, 1),
            (50000, 0, 1),
            (50000, 6000, 0),
        ] {
            assert!(conditions(t, r, a).is_err());
        }
    }
}
