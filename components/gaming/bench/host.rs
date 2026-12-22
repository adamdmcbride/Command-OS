use super::{fs, require, sha::sha256, uint, Path, Result};
use std::{io::Write, path::PathBuf, time::Duration};
pub const COLUMNS:&str="monotonic_ns\tcpu_busy_ticks\tcpu_total_ticks\tmem_total_KiB\tavailable_KiB\tcma_total_KiB\tcma_free_KiB\tcma_fail\ttemp_mC\tcpu_kHz\tgpu_Hz\tgpu_timestamp_ns\tgpu_render_ns\tgpu_busy_pct";

// The external observer must use the same host clock. No wall clock conversion.
#[cfg(target_pointer_width = "64")]
fn now() -> Result<u64> {
    require(cfg!(target_os = "linux"), "requires 64-bit Linux")?;
    #[repr(C)]
    struct Timespec {
        sec: i64,
        nsec: i64,
    }
    extern "C" {
        fn clock_gettime(id: i32, t: *mut Timespec) -> i32;
    }
    let mut t = Timespec { sec: 0, nsec: 0 };
    // SAFETY: On 64-bit Linux CLOCK_MONOTONIC is 1 and timespec is two signed longs.
    if unsafe { clock_gettime(1, &mut t) } != 0 {
        return Err(std::io::Error::last_os_error().into());
    }
    Ok(t.sec as u64 * 1_000_000_000 + t.nsec as u64)
}
#[cfg(not(target_pointer_width = "64"))]
fn now() -> Result<u64> {
    Err("requires 64-bit Linux".into())
}

fn read(p: &Path) -> Result<String> {
    Ok(fs::read_to_string(p)
        .map_err(|e| format!("{}: {e}", p.display()))?
        .trim()
        .to_string())
}
pub fn cpu(s: &str) -> Result<(u64, u64)> {
    let fields = s
        .lines()
        .next()
        .ok_or("missing stat")?
        .split_ascii_whitespace()
        .collect::<Vec<_>>();
    require(
        fields.len() >= 9 && fields[0] == "cpu",
        "missing aggregate CPU",
    )?;
    // guest and guest_nice are already included in user and nice.
    let mut total = 0_u64;
    for value in &fields[1..9] {
        total = total.checked_add(uint(value)?).ok_or("CPU overflow")?;
    }
    Ok((total - uint(fields[4])? - uint(fields[5])?, total))
}
pub fn counter(s: &str, name: &str, kib: bool) -> Result<u64> {
    let mut result = None;
    for line in s.lines() {
        let mut row = line.split_ascii_whitespace();
        if row.next() == Some(name) {
            require(result.is_none(), "duplicate counter")?;
            result = Some(uint(row.next().ok_or("empty counter")?)?);
            if kib {
                require(row.next() == Some("kB"), "unexpected memory units")?;
            }
            require(row.next().is_none(), "extra counter fields")?;
        }
    }
    result.ok_or_else(|| format!("missing {name}").into())
}
pub fn render(s: &str) -> Result<(u64, u64)> {
    let mut lines = s.lines();
    require(
        lines.next() == Some("queue\ttimestamp\tjobs\truntime"),
        "unknown V3D stats format",
    )?;
    let mut out = None;
    for row in lines {
        let v = row.split_ascii_whitespace().collect::<Vec<_>>();
        if v.first() == Some(&"render") {
            require(out.is_none() && v.len() == 4, "ambiguous V3D render row")?;
            uint(v[2])?;
            out = Some((uint(v[1])?, uint(v[3])?));
        }
    }
    out.ok_or_else(|| "missing V3D render row".into())
}

fn role(name: &str) -> Option<usize> {
    match name {
        "kwin_wayland" => Some(0),
        "Hyprland" => Some(1),
        "gamescope" | "gamescope-wl" => Some(2),
        _ => None,
    }
}
pub fn check_mode(mode: &str, processes: &str) -> Result<()> {
    let mut counts = [0_usize; 3];
    let mut ids = std::collections::BTreeSet::new();
    for part in processes.split(',') {
        let p = part.split(':').collect::<Vec<_>>();
        require(
            p.len() == 3 && uint(p[1])? > 0 && uint(p[2])? > 0 && ids.insert(uint(p[1])?),
            "invalid process evidence",
        )?;
        counts[role(p[0]).ok_or("unexpected compositor")?] += 1;
    }
    let expected = match mode {
        "kde" => [1, 0, 0],
        "omarchy" => [0, 1, 0],
        "kde-gamescope" => [1, 0, 1],
        "gamescope" => [0, 0, 1],
        _ => return Err("unknown mode".into()),
    };
    require(counts == expected, "compositor set differs from mode")
}
pub(crate) fn processes(root: &Path, mode: &str) -> Result<String> {
    let mut seen = Vec::new();
    for entry in fs::read_dir(root.join("proc"))? {
        let path = entry?.path();
        let pid = path.file_name().unwrap().to_string_lossy();
        if pid.parse::<u32>().is_err() {
            continue;
        }
        let stat = match fs::read_to_string(path.join("stat")) {
            Ok(s) => s,
            Err(e) if e.kind() == std::io::ErrorKind::NotFound => continue,
            Err(e) => return Err(e.into()),
        };
        let (_, body) = stat.split_once('(').ok_or("bad process stat")?;
        let (name, fields) = body.rsplit_once(')').ok_or("bad process name")?;
        if role(name).is_some() {
            let mut parts = fields.split_ascii_whitespace();
            require(
                !matches!(parts.next(), None | Some("Z" | "X" | "T" | "t")),
                "inactive compositor",
            )?;
            let start = parts.nth(18).ok_or("no process start time")?;
            seen.push(format!("{name}:{pid}:{start}"));
        }
    }
    seen.sort();
    let out = seen.join(",");
    check_mode(mode, &out)?;
    Ok(out)
}

pub struct Sensors {
    gpu: Option<PathBuf>,
    clock: Option<PathBuf>,
    cpu: Option<PathBuf>,
}
fn single(mut paths: Vec<PathBuf>) -> Result<Option<PathBuf>> {
    require(paths.len() <= 1, "ambiguous GPU sources")?;
    Ok(paths.pop())
}
impl Sensors {
    pub fn detect(root: &Path) -> Result<Self> {
        let mut gpu = Vec::new();
        let mut clock = Vec::new();
        for entry in fs::read_dir(root.join("sys/class/drm"))? {
            let path = entry?.path();
            let name = path.file_name().unwrap().to_string_lossy();
            if name
                .strip_prefix("card")
                .and_then(|n| n.parse::<u32>().ok())
                .is_none()
            {
                continue;
            }
            for attr in ["gpu_stats", "gpu_busy_percent"] {
                let p = path.join("device").join(attr);
                if p.is_file() {
                    gpu.push(p);
                    break;
                }
            }
        }
        // Some V3D kernels expose only a render node, without a primary card.
        if gpu.is_empty() {
            if let Ok(iter) = fs::read_dir(root.join("sys/bus/platform/drivers/v3d")) {
                for entry in iter {
                    let p = entry?.path().join("gpu_stats");
                    if p.is_file() {
                        gpu.push(p);
                    }
                }
            }
        }
        if let Ok(iter) = fs::read_dir(root.join("sys/class/devfreq")) {
            for entry in iter {
                let d = entry?.path();
                if d.file_name().unwrap().to_string_lossy().contains("v3d")
                    && d.join("cur_freq").is_file()
                {
                    clock.push(d.join("cur_freq"));
                }
            }
        }
        // Some Pi kernels report frequency only via the firmware clock.
        // Never escalate, remount or force a sample when debugfs is private.
        if clock.is_empty() {
            let p = root.join("sys/kernel/debug/clk/fw-clk-v3d/clk_rate");
            if p.is_file() && read(&p).is_ok() {
                clock.push(p);
            }
        }
        let p = root.join("sys/devices/system/cpu/cpufreq/policy0/scaling_cur_freq");
        Ok(Self {
            gpu: single(gpu)?,
            clock: single(clock)?,
            cpu: p.is_file().then_some(p),
        })
    }
    pub fn description(&self, root: &Path) -> Result<String> {
        let source = |p: &Option<PathBuf>| {
            p.as_ref()
                .map_or("NA".to_string(), |p| p.display().to_string())
        };
        let zone = read(&root.join("sys/class/thermal/thermal_zone0/type"))?;
        let kernel = read(&root.join("proc/sys/kernel/osrelease"))?;
        Ok(format!(
            "{kernel}\t{zone}\t{}\t{}\t{}",
            source(&self.cpu),
            source(&self.clock),
            source(&self.gpu)
        ))
    }
    pub fn sample(&self, root: &Path, t: u64) -> Result<String> {
        let (busy, total) = cpu(&read(&root.join("proc/stat"))?)?;
        let mem = read(&root.join("proc/meminfo"))?;
        let mut row = format!("{t}\t{busy}\t{total}");
        for name in ["MemTotal:", "MemAvailable:", "CmaTotal:", "CmaFree:"] {
            row.push_str(&format!("\t{}", counter(&mem, name, true)?));
        }
        let fail = counter(&read(&root.join("proc/vmstat"))?, "cma_alloc_fail", false)?;
        let temp = read(&root.join("sys/class/thermal/thermal_zone0/temp"))?.parse::<i32>()?;
        row.push_str(&format!("\t{fail}\t{temp}"));
        for p in [&self.cpu, &self.clock] {
            match p {
                Some(p) => row.push_str(&format!("\t{}", uint(&read(p)?)?)),
                None => row.push_str("\tNA"),
            }
        }
        match &self.gpu {
            Some(path) if path.ends_with("gpu_stats") => {
                let (stamp, active) = render(&read(path)?)?;
                row.push_str(&format!("\t{stamp}\t{active}\tNA"));
            }
            Some(path) => row.push_str(&format!("\tNA\tNA\t{}", uint(&read(path)?)?)),
            None => row.push_str("\tNA\tNA\tNA"),
        }
        Ok(row)
    }
}

pub fn collect(mode: &str, plan: &[u8], seconds: u64, out: &Path) -> Result<String> {
    let root = Path::new("/");
    let sensors = Sensors::detect(root)?;
    let session = processes(root, mode)?;
    let boot = read(Path::new("/proc/sys/kernel/random/boot_id"))?;
    let desc = sensors.description(root)?;
    fs::create_dir(out)?;
    fs::write(out.join("plan.txt"), plan)?;
    let path = out.join("host.tsv");
    let mut f = fs::OpenOptions::new()
        .create_new(true)
        .write(true)
        .open(&path)?;
    writeln!(
        f,
        "linux-v1\t{mode}\t{boot}\t{seconds}\t{session}\n{desc}\n{COLUMNS}"
    )?;
    let start = now()?;
    for i in 0..=seconds {
        let target = start + i * 1_000_000_000;
        std::thread::sleep(Duration::from_nanos(target.saturating_sub(now()?)));
        let t = now()?;
        require(t.abs_diff(target) < 250_000_000, "host sample delayed")?;
        let row = sensors.sample(root, t)?;
        require(session == processes(root, mode)?, "compositor replacement")?;
        require(now()? - t < 250_000_000, "host sample too slow")?;
        writeln!(f, "{row}")?;
        if i == 0 {
            println!("READY\t{mode}\t{boot}\t{t}");
            std::io::stdout().flush()?;
        }
    }
    f.sync_all()?;
    let seal = sha256(&[plan, &fs::read(path)?]);
    fs::write(out.join("complete.sha256"), format!("{seal}\n"))?;
    Ok(format!("COLLECTED\t{seal}\n"))
}
