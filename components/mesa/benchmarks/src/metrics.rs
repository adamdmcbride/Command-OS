use super::*;
#[derive(Serialize, Deserialize, Debug)]
pub struct Frames {
    pub avg_ms: f64,
    pub fps: f64,
    pub low1_fps: Option<f64>,
    pub p99_ms: f64,
    pub count: usize,
}
pub fn frames(raw: &str) -> Option<Frames> {
    let mut f: Vec<f64> = raw
        .lines()
        .map(|x| x.trim().parse::<f64>())
        .collect::<Result<_, _>>()
        .ok()?;
    if f.is_empty() || f.iter().any(|x| !x.is_finite() || *x <= 0.) {
        return None;
    }
    f.sort_by(f64::total_cmp);
    let count = f.len();
    let avg_ms = f.iter().sum::<f64>() / count as f64;
    let n = count.div_ceil(100);
    Some(Frames {
        avg_ms,
        fps: 1000. / avg_ms,
        p99_ms: f[(count * 99).div_ceil(100) - 1],
        low1_fps: (count >= 100).then(|| 1000. * n as f64 / f[count - n..].iter().sum::<f64>()),
        count,
    })
}
#[derive(Serialize, Deserialize, Debug, Default)]
#[serde(deny_unknown_fields)]
pub struct Sample {
    #[serde(default)]
    pub t: f64,
    pub cpu_pct: Option<f64>,
    pub rss_kib: Option<u64>,
    pub gpu_pct: Option<f64>,
    pub watts: Option<f64>,
    pub temp_c: Option<f64>,
    pub gpu_bytes: Option<u64>,
    pub drm_render_ns: Option<u64>,
    pub drm_csd_ns: Option<u64>,
    pub cpu_khz: Option<u64>,
    pub gpu_hz: Option<u64>,
    pub device_active_ms: Option<u64>,
}
fn output(program: &str, args: &[&str]) -> Option<String> {
    let o = Command::new(program).args(args).output().ok()?;
    if !o.status.success() {
        return None;
    }
    String::from_utf8(o.stdout).ok()
}
pub fn sample(pid: u32, t: f64) -> Sample {
    let mut s = Sample {
        t,
        ..Default::default()
    };
    let id = pid.to_string();
    if cfg!(unix) {
        if let Some(line) = output("/bin/ps", &["-p", &id, "-o", "%cpu=,rss="]) {
            let mut a = line.split_whitespace();
            s.cpu_pct = a.next().and_then(|x| x.parse().ok());
            s.rss_kib = a.next().and_then(|x| x.parse().ok());
        }
    }
    if cfg!(target_os = "macos") {
        if let Some(io) = output("/usr/sbin/ioreg", &["-r", "-d1", "-c", "AGXAccelerator"]) {
            let val = |key: &str| {
                io.split_once(key)?
                    .1
                    .split(|c: char| !c.is_ascii_digit())
                    .next()?
                    .parse::<u64>()
                    .ok()
            };
            s.gpu_pct = val("\"Device Utilization %\"=").map(|x| x as f64);
            s.gpu_bytes = val("\"In use system memory\"=");
        }
    }
    if cfg!(target_os = "linux") {
        let sys = |p: &str| fs::read_to_string(p).ok()?.trim().parse::<f64>().ok();
        s.temp_c = sys("/sys/class/thermal/thermal_zone0/temp").map(|x| x / 1000.);
        s.gpu_pct = sys("/sys/class/drm/renderD128/device/gpu_busy_percent");
        s.cpu_khz =
            sys("/sys/devices/system/cpu/cpufreq/policy0/scaling_cur_freq").map(|x| x as u64);
        s.device_active_ms =
            sys("/sys/class/drm/renderD128/device/power/runtime_active_time").map(|x| x as u64);
        if let Ok(mut devs) = fs::read_dir("/sys/class/drm/renderD128/device/devfreq") {
            if let Some(Ok(ent)) = devs.next() {
                s.gpu_hz = text(ent.path().join("cur_freq")).trim().parse().ok();
            }
        }
        if let Ok(mut devs) = fs::read_dir("/sys/class/drm/renderD128/device/hwmon") {
            if let Some(Ok(ent)) = devs.next() {
                s.watts = text(ent.path().join("power1_input"))
                    .trim()
                    .parse::<u64>()
                    .ok()
                    .map(|x| x as f64 / 1e6);
            }
        }
        let mut clients = std::collections::HashSet::new();
        if let Ok(list) = fs::read_dir(format!("/proc/{id}/fdinfo")) {
            for ent in list.flatten() {
                let info = text(ent.path());
                let field = |k: &str| {
                    info.lines()
                        .find_map(|l| l.strip_prefix(k))?
                        .split_whitespace()
                        .next()?
                        .parse::<u64>()
                        .ok()
                };
                if !info
                    .lines()
                    .any(|l| l.starts_with("drm-driver:") && l.ends_with("v3d"))
                {
                    continue;
                }
                if let Some(client) = field("drm-client-id:") {
                    if !clients.insert(client) {
                        continue;
                    }
                }
                for (key, item) in [
                    ("drm-engine-render:", &mut s.drm_render_ns),
                    ("drm-engine-csd:", &mut s.drm_csd_ns),
                ] {
                    if let Some(ns) = field(key) {
                        *item = Some(item.unwrap_or(0) + ns)
                    }
                }
            }
        }
    }
    s
}
pub fn modules(pid: u32, paths: &mut std::collections::BTreeSet<String>) {
    if cfg!(target_os = "linux") {
        for row in text(format!("/proc/{pid}/maps").into()).lines() {
            if let Some(i) = row.find('/') {
                let p = &row[i..];
                if p.contains(".so") {
                    paths.insert(p.to_owned());
                }
            }
        }
    }
    #[cfg(windows)]
    windows::record(pid, paths);
}
#[cfg(windows)]
mod windows {
    use std::{collections::BTreeSet, ffi::c_void};
    type Handle = *mut c_void;
    #[repr(C)]
    struct Entry {
        size: u32,
        id: u32,
        pid: u32,
        global: u32,
        local: u32,
        base: *mut u8,
        bytes: u32,
        module: Handle,
        name: [u16; 256],
        path: [u16; 260],
    }
    #[link(name = "kernel32")]
    extern "system" {
        fn CreateToolhelp32Snapshot(flags: u32, pid: u32) -> Handle;
        fn Module32FirstW(h: Handle, e: *mut Entry) -> i32;
        fn Module32NextW(h: Handle, e: *mut Entry) -> i32;
        fn CloseHandle(h: Handle) -> i32;
    }
    pub fn record(pid: u32, paths: &mut BTreeSet<String>) {
        // Only observe module names of the child process started by this runner.
        unsafe {
            let h = CreateToolhelp32Snapshot(8 | 16, pid);
            if h as isize == -1 {
                return;
            }
            let mut e: Entry = std::mem::zeroed();
            e.size = std::mem::size_of::<Entry>() as u32;
            let mut ok = Module32FirstW(h, &mut e);
            while ok != 0 {
                let n = e.path.iter().position(|x| *x == 0).unwrap_or(e.path.len());
                if let Ok(path) = std::fs::canonicalize(String::from_utf16_lossy(&e.path[..n])) {
                    paths.insert(path.to_string_lossy().into_owned());
                }
                ok = Module32NextW(h, &mut e);
            }
            CloseHandle(h);
        }
    }
}
#[test]
fn statistics() {
    let raw = format!("{}110\n", "10\n".repeat(99));
    let f = frames(&raw).unwrap();
    assert_eq!(f.avg_ms, 11.);
    assert_eq!(f.p99_ms, 10.);
    assert_eq!(f.low1_fps, Some(1000. / 110.));
    assert!(frames("0").is_none());
    assert!(frames("NaN").is_none());
    assert_eq!(frames("10").unwrap().low1_fps, None);
}

// Sascha Willems' benchmark.hpp CSV with --benchframetimes enabled.
pub fn willems(csv: &str, device: &str) -> Option<Frames> {
    let mut rows = csv.lines();
    if rows.next()? != "device,driverversion,duration (ms),frames,fps" {
        return None;
    }
    let mut meta = rows.next()?.rsplitn(5, ',');
    let fps = meta.next()?.parse::<f64>().ok()?;
    let n = meta.next()?.parse::<usize>().ok()?;
    let elapsed = meta.next()?.parse::<f64>().ok()?;
    meta.next()?.parse::<u32>().ok()?;
    if meta.next()? != device || !rows.next()?.is_empty() || rows.next()? != "frame,ms" {
        return None;
    }
    let mut samples = String::new();
    for (i, r) in rows.enumerate() {
        let (num, value) = r.split_once(',')?;
        if num.parse::<usize>().ok()? != i {
            return None;
        }
        samples.push_str(value);
        samples.push('\n');
    }
    let f = frames(&samples)?;
    if n != f.count
        || !fps.is_finite()
        || !elapsed.is_finite()
        || elapsed <= 0.
        || fps <= 0.
        || (f.fps / fps - 1.).abs() > 0.002
        || (f.avg_ms * n as f64 / elapsed - 1.).abs() > 0.002
    {
        return None;
    }
    Some(f)
}
#[test]
fn csv_integrity() {
    let s =
        "device,driverversion,duration (ms),frames,fps\nGPU,104,25,2,80\n\nframe,ms\n0,10\n1,15\n";
    assert_eq!(willems(s, "GPU").unwrap().fps, 80.);
    assert!(willems(s, "other").is_none());
    for bad in [
        s.replace("1,15", "2,15"),
        s.replace(",80", ",90"),
        s.replace("25,2", "25,3"),
        s.replace("1,15", "1,NaN"),
    ] {
        assert!(willems(&bad, "GPU").is_none())
    }
}
