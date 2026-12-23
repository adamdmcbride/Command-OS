// SPDX-License-Identifier: MIT
//! Offline. Emit argument vectors and check captured results. No device access.
use std::{env, fs::File, io::Read, path::Path};
type Check<T> = Result<T, String>;
fn require(ok: bool, why: &str) -> Check<()> {
    if ok {
        Ok(())
    } else {
        Err(why.into())
    }
}
fn read(path: &str) -> Check<String> {
    let mut s = String::new();
    File::open(path)
        .and_then(|f| f.take(262145).read_to_string(&mut s))
        .map_err(|e| format!("{path}: {e}"))?;
    require(
        s.len() <= 262144 && s.ends_with('\n') && !s.contains(['\r', '\0']),
        "truncated or malformed file",
    )?;
    Ok(s)
}
fn positive(s: &str) -> Check<f64> {
    let v = s.parse::<f64>().map_err(|_| s.to_string())?;
    require(
        v.is_finite() && v > 0.0 && s.bytes().all(|c| c.is_ascii_digit() || c == b'.'),
        "bad measurement",
    )?;
    Ok(v)
}
fn count(s: &str) -> Check<u64> {
    let n = s.parse::<u64>().map_err(|_| s.to_string())?;
    require(s == n.to_string() && n < 1_000_000_000, "bad count")?;
    Ok(n)
}
fn one<'a>(s: &'a str, tag: &str) -> Check<&'a str> {
    let mut rows = s.lines().filter_map(|l| l.trim().strip_prefix(tag));
    let row = rows.next().ok_or_else(|| format!("missing {tag}"))?;
    require(rows.next().is_none(), "duplicate row")?;
    Ok(row.trim())
}
fn field<'a>(line: &'a str, key: &str) -> Check<&'a str> {
    let mut items = line
        .split_ascii_whitespace()
        .filter_map(|p| p.strip_prefix(key));
    let result = items.next().ok_or_else(|| format!("missing {key}"))?;
    require(items.next().is_none(), "duplicate field")?;
    Ok(result)
}

// Physical stock afvk02 and the independently reproduced corrected prefix.
const CORRECTED: [&str; 2] = [
    "ae91034339d36b0767bf34b834aeafa0",
    "fd4802aac834d7f0876b8607e48f6479",
];
const VK: &[&str] = &[
    "vertex", "texture", "shading", "cube", "clear", "effect2d", "desktop",
];
const ES: &[&str] = &[
    "texture",
    "shading:shading=phong",
    "bump:bump-render=normals",
    "effect2d",
    "pulsar",
    "desktop",
    "refract",
    "terrain",
    "jellyfish",
    "shadow",
    "ideas",
];
#[derive(Clone, Copy, PartialEq)]
enum Api {
    Vk,
    Es,
}
impl Api {
    fn parse(s: &str) -> Check<Self> {
        match s {
            "vk" => Ok(Self::Vk),
            "es" => Ok(Self::Es),
            _ => Err("expected vk or es".into()),
        }
    }
    fn scenes(self) -> &'static [&'static str] {
        if self == Self::Vk {
            VK
        } else {
            ES
        }
    }
    fn label(self) -> &'static str {
        if self == Self::Vk {
            "vkmark"
        } else {
            "glmark2"
        }
    }
    fn plan(self, root: &str, seconds: u32, window: bool) -> Check<Vec<String>> {
        require(
            Path::new(root).is_absolute()
                && root
                    .bytes()
                    .all(|b| b.is_ascii_alphanumeric() || b"/-_.".contains(&b))
                && root
                    .split('/')
                    .skip(1)
                    .all(|v| !matches!(v, "" | "." | "..")),
            "use an absolute suite directory",
        )?;
        let mut args = if self == Self::Vk {
            vec![
                format!("{root}/vkmark"),
                "--winsys-dir".into(),
                format!("{root}/modules"),
                "--data-dir".into(),
                format!("{root}/vkmark-data"),
                "--winsys".into(),
            ]
        } else {
            vec![
                format!("{root}/glmark2-es2"),
                "--data-path".into(),
                format!("{root}/glmark2-data"),
            ]
        };
        match (self, window) {
            (Api::Vk, false) => args.push("headless".into()),
            (Api::Vk, true) => {
                args.extend(["xcb".into(), "--present-mode".into(), "immediate".into()])
            }
            (Api::Es, false) => args.push("--off-screen".into()),
            (Api::Es, true) => args.extend([
                "--frame-end".into(),
                "swap".into(),
                "--swap-mode".into(),
                "immediate".into(),
            ]),
        }
        args.extend(["--size".into(), "1920x1080".into()]);
        for name in self.scenes() {
            args.extend(["-b".into(), format!("{name}:duration={seconds}")]);
        }
        Ok(args)
    }
    fn platform(self, log: &str, command: bool, pins: Option<[&str; 2]>) -> Check<()> {
        if self == Self::Vk {
            // Mesa 27.0.0-devel uses the previous minor plus a .99 development marker.
            let version = if command { "109457507" } else { "109060104" };
            require(
                one(log, "Driver Version:")? == version,
                "unexpected Vulkan driver",
            )?;
            let id = one(log, "Device UUID:")?;
            let previous = "bcb165338ff47192a1d6d89d8c0b1d60";
            let valid = |s: &str| {
                s.len() == 32
                    && s.bytes()
                        .all(|b| b.is_ascii_digit() || (b'a'..=b'f').contains(&b))
                    && s != "00000000000000000000000000000000"
            };
            if let Some(expected) = pins {
                require(
                    expected.iter().all(|s| valid(s) && *s != previous)
                        && expected[0] != expected[1]
                        && id == expected[command as usize],
                    "wrong or stale pipeline cache UUID",
                )?;
            } else {
                require(
                    valid(id) && (id == previous) == command,
                    "pipeline cache UUID",
                )?;
            }
            require(
                one(log, "Vendor ID:")? == "0x14E4" && one(log, "Device ID:")? == "0x55701C33",
                "unexpected device",
            )?;
        } else {
            let version = one(log, "GL_VERSION:")?;
            let tag = if command {
                "OpenGL ES 3.2 Mesa 27.0.0-devel (git-5040b58efe)"
            } else {
                "OpenGL ES 3.1 Mesa 26.2.8-1~bpo13+0~rpt1"
            };
            require(version == tag, "unexpected ES driver")?;
        }
        Ok(())
    }
    fn parse_run(self, log: &str, seconds: u32, reference: bool) -> Check<Vec<u64>> {
        let vk = self == Self::Vk;
        let device = one(log, if vk { "Device Name:" } else { "GL_RENDERER:" })?;
        if reference {
            require(
                device.starts_with("llvmpipe ("),
                "expected software control",
            )?;
        } else {
            require(device == "V3D 7.1.10.2", "wrong GPU")?;
        }
        let ver = if vk {
            "vkmark 2025.01"
        } else {
            "glmark2 2023.01"
        };
        require(
            log.lines().filter(|l| l.trim() == ver).count() == 1,
            "version",
        )?;
        if !vk {
            require(
                one(log, "Surface Size:")? == "1920x1080 windowed"
                    && one(log, "GL_VERSION:")?.starts_with("OpenGL ES ")
                    && matches!(one(log, "GL_VENDOR:")?, "Mesa" | "Broadcom"),
                "ES surface",
            )?;
        }
        let mut rates = Vec::new();
        let mut closed = false;
        for raw in log.lines() {
            let l = raw.trim();
            if l.is_empty() || l.bytes().all(|c| c == b'=') {
                continue;
            }
            require(!closed, "data after score")?;
            if let Some(score) = l.strip_prefix(&format!("{} Score: ", self.label())) {
                require(
                    count(score)? > 0 && rates.len() == self.scenes().len(),
                    "score before last scene",
                )?;
                closed = true;
                continue;
            }
            if !l.starts_with('[') {
                let keys: &[&str] = if vk {
                    &[
                        "Vendor ID:",
                        "Device ID:",
                        "Device Name:",
                        "Driver Version:",
                        "Device UUID:",
                    ]
                } else {
                    &[
                        "OpenGL Information",
                        "GL_VENDOR:",
                        "GL_RENDERER:",
                        "GL_VERSION:",
                        "Surface Config:",
                        "Surface Size:",
                    ]
                };
                require(
                    rates.is_empty() && (l == ver || keys.iter().any(|k| l.starts_with(k))),
                    "unexpected diagnostic",
                )?;
                continue;
            }
            let scene = self.scenes().get(rates.len()).ok_or("extra scene")?;
            let (name, flags) = scene.split_once(':').unwrap_or((scene, ""));
            let mut opts = vec![format!("duration={seconds}")];
            if !flags.is_empty() {
                opts.push(flags.into());
            }
            opts.sort();
            let prefix = format!("[{name}] {}: FPS: ", opts.join(":"));
            let (fps, ms) = l
                .strip_prefix(&prefix)
                .and_then(|s| s.strip_suffix(" ms"))
                .and_then(|s| s.split_once(" FrameTime: "))
                .ok_or_else(|| format!("expected {prefix}"))?;
            let rate = count(fps)?;
            let ms = positive(ms)?;
            require(
                rate > 0
                    && if vk {
                        (1000.0 / rate as f64 - ms).abs() <= 0.00051
                    } else {
                        // glmark2 2023.01 uses ceil(fps) and independently rounds ms.
                        ms + 0.0005 >= 1000.0 / rate as f64
                            && (rate == 1 || ms - 0.0005 < 1000.0 / (rate - 1) as f64)
                    },
                "invalid frame interval",
            )?;
            rates.push(rate);
        }
        require(closed, "no final score")?;
        Ok(rates)
    }
}
fn studio(s: &str, cmd: bool) -> Check<[f64; 10]> {
    require(
        !s.contains("Q_REFUSE") && !s.contains("ERROR:") && !s.contains("VK_ERROR"),
        "failed run",
    )?;
    let driver = if cmd {
        "V3DV Mesa Mesa 27.0.0-devel (git-5040b58efe)"
    } else {
        "V3DV Mesa Mesa 26.2.8-1~bpo13+0~rpt1"
    };
    let start = one(s, "Q_START ")?;
    let last = one(s, "Q_LAST ")?;
    require(
        one(s, "Q_READY ")? == "x11 640x360 lean"
            && one(s, "map maps/")? == "demo1.bsp: 112 surfaces, 0 lamps, adapter V3D 7.1.10.2"
            && one(s, "Q_CONFIG ")?
                == "world_cache=false traced_sun=false shadow_atlas=8192 soft=1",
        "scene",
    )?;
    require(
        start.starts_with(if cmd {
            "active caps="
        } else {
            "measuring caps="
        }) && start.ends_with("vsync=0 cap=0 size=(640, 360) scale=1.0 taa=false")
            && start.contains(driver)
            && last.contains(driver)
            && last.contains("\"adjustments\": 0,"),
        "driver or quality",
    )?;
    let q = one(s, "Q_MEASURE ")?;
    let f = one(s, "Q2_FPS ")?;
    let draws = count(field(q, "draws=")?)?;
    let n = count(field(q, "n=")?)?;
    let fps = positive(field(q, "fps=")?)?;
    require(
        draws.abs_diff(n) <= 1
            && draws > 0
            && (5.9..6.1).contains(&(n as f64 / fps))
            && field(f, "picture_frames=")? == "0",
        "sample window",
    )?;
    for key in ["native=", "uncapped="] {
        require(field(q, key)? == "true", key)?;
    }
    for (key, v) in [("taa=", "false"), ("missed=", "0"), ("hidden=", "0")] {
        require(field(q, key)? == v, key)?;
    }
    require(
        count(field(q, "calls=")?)? == if cmd { draws } else { 0 }
            && field(q, "throughput=")? == if cmd { "true" } else { "<null>" },
        "graph mode",
    )?;
    let p99 = count(field(q, "p99us=")?)?;
    let worst = count(field(q, "worstus=")?)?;
    require(p99 > 0 && worst >= p99, "tail")?;
    let over = count(field(q, "over=")?)?;
    require(over <= n && (worst > 16666) == (over > 0), "spike count")?;
    let mut intervals = [0.; 3];
    let mut prev = 0;
    let progress: Vec<_> = s
        .lines()
        .filter_map(|l| l.strip_prefix("Q2_PROGRESS "))
        .collect();
    require(progress.len() == 3, "missing progress")?;
    for (slot, line) in intervals.iter_mut().zip(progress) {
        let now = count(field(line, "frames=")?)?;
        require(now > prev, "frame order")?;
        *slot = (now - prev) as f64 / 2.;
        prev = now;
    }
    let frames = count(field(f, "frames=")?)?;
    require(
        frames.abs_diff(draws) <= 3
            && frames.abs_diff(prev) <= 3
            && (positive(field(f, "wall_fps=")?)? - frames as f64 / 6.).abs() < 0.01,
        "frame count",
    )?;
    Ok([
        fps,
        1000. / fps,
        positive(field(f, "gpu_ms=")?)?,
        positive(field(f, "render_cpu_ms=")?)?,
        p99 as f64 / 1000.,
        worst as f64 / 1000.,
        intervals[0],
        intervals[1],
        intervals[2],
        over as f64,
    ])
}

fn paired(api: Api, logs: &[String], pins: Option<[&str; 2]>) -> Check<Vec<Vec<u64>>> {
    require(api == Api::Vk || pins.is_none(), "unexpected ES UUID")?;
    require(
        logs.len() == 6,
        "provide three stock logs then three Command logs",
    )?;
    let mut rows = Vec::new();
    for (index, log) in logs.iter().enumerate() {
        require(
            !logs[..index].iter().any(|x| x.trim() == log.trim()),
            "duplicate transcript",
        )?;
        api.platform(log, index >= 3, pins)?;
        let first = &logs[index / 3 * 3];
        if api == Api::Es {
            require(
                one(&logs[0], "Surface Config:")? == one(log, "Surface Config:")?,
                "surface mismatch",
            )?;
        } else {
            require(
                one(first, "Device UUID:")? == one(log, "Device UUID:")?,
                "cache UUID changed",
            )?;
        }
        rows.push(api.parse_run(log, 5, false)?);
    }
    Ok(rows)
}
fn main() -> Result<(), String> {
    let args: Vec<String> = env::args().skip(1).collect();
    let args: Vec<_> = args.iter().map(String::as_str).collect();
    match args.as_slice() {
        ["argv" | "smoke-argv" | "window-argv" | "window-smoke-argv", api, root] => {
            for arg in Api::parse(api)?.plan(
                root,
                if args[0].contains("smoke") { 1 } else { 5 },
                args[0].starts_with("window-"),
            )? {
                println!("{arg}");
            }
        }
        ["smoke", api, path] => {
            let rows = Api::parse(api)?.parse_run(&read(path)?, 1, true)?;
            println!("SOFTWARE_PASS scenes={}", rows.len());
        }
        ["check", api, arm, path] => {
            let api = Api::parse(api)?;
            require(matches!(*arm, "stock" | "command"), "system")?;
            let log = read(path)?;
            api.platform(&log, *arm=="command", Some(CORRECTED))?;
            let rates = api.parse_run(&log, 5, false)?;
            println!("system\tsuite\tscene\tfps");
            for (name,rate) in api.scenes().iter().zip(rates) {
                println!("{arm}\t{}\t{name}\t{rate}",api.label());
            }
        }
        ["single", api, stock, command] => {
            let api = Api::parse(api)?;
            let a = read(stock)?;
            let b = read(command)?;
            api.platform(&a, false, Some(CORRECTED))?;
            api.platform(&b, true, Some(CORRECTED))?;
            if api==Api::Es {
                require(one(&a,"Surface Config:")?==one(&b,"Surface Config:")?, "surface mismatch")?;
            }
            let x=api.parse_run(&a,5,false)?;
            let y=api.parse_run(&b,5,false)?;
            println!("suite\tscene\tstock_single\tcommand_single\tchange_pct");
            for (i,scene) in api.scenes().iter().enumerate() {
                println!("{}\t{scene}\t{}\t{}\t{:+.2}",api.label(),x[i],y[i],
                         100. * (y[i] as f64 / x[i] as f64 - 1.));
            }
        }
        ["studio", arm, path] => {
            require(matches!(*arm, "stock" | "command"), "system")?;
            let values = studio(&read(path)?, *arm == "command")?;
            println!("system\tfps\tinterval_ms\tviewport_gpu_ms\trender_cpu_ms\tp99_ms\tworst_ms\tfirst_fps_est\tmiddle_fps_est\tlast_fps_est\tover_16666us");
            print!("{arm}");
            for value in values {
                print!("\t{value:.3}");
            }
            println!();
        }
        [mode @ ("compare" | "compare-pinned"), api, paths @ ..] => {
            let api = Api::parse(api)?;
            let (pins, paths) = if *mode == "compare-pinned" {
                require(
                    paths.len() == 8 && api == Api::Vk,
                    "need vk stock_uuid command_uuid and six logs",
                )?;
                (Some([paths[0], paths[1]]), &paths[2..])
            } else {
                (None, paths)
            };
            let logs = paths.iter().map(|p| read(p)).collect::<Check<Vec<_>>>()?;
            let rows = paired(api, &logs, pins)?;
            println!("suite\tscene\tstock_low\tstock_median\tstock_high\tcommand_low\tcommand_median\tcommand_high\tchange_pct");
            for (i, scene) in api.scenes().iter().enumerate() {
                let mut v: Vec<_> = rows.iter().map(|r| r[i]).collect();
                v[..3].sort_unstable();
                v[3..].sort_unstable();
                print!("{}\t{}", api.label(), scene);
                for n in &v {
                    print!("\t{n}");
                }
                println!("\t{:+.2}", 100. * (v[4] as f64 / v[1] as f64 - 1.));
            }
        }
        _ => {
            return Err(
                "expected [window-][smoke-]argv, smoke, check, single, compare, compare-pinned or studio".into(),
            )
        }
    }
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    fn sample(api: Api, dev: Option<bool>) -> String {
        let mut s = String::new();
        let cmd = dev == Some(true);
        let gpu = if dev.is_none() {
            "llvmpipe (control)"
        } else {
            "V3D 7.1.10.2"
        };
        let secs = if dev.is_none() { 1 } else { 5 };
        if api == Api::Vk {
            let version = if cmd { 109457507 } else { 109060104 };
            let id = if cmd {
                "bcb165338ff47192a1d6d89d8c0b1d60"
            } else {
                "0123456789abcdef0123456789abcdef"
            };
            s.push_str(&format!("vkmark 2025.01\nVendor ID: 0x14E4\nDevice ID: 0x55701C33\nDevice Name: {gpu}\nDriver Version: {version}\nDevice UUID: {id}\n"));
        } else {
            let version = if cmd {
                "27.0.0-devel (git-5040b58efe)"
            } else {
                "26.2.8-1~bpo13+0~rpt1"
            };
            let es = if cmd { "3.2" } else { "3.1" };
            s.push_str(&format!("glmark2 2023.01\nGL_VENDOR: Broadcom\nGL_RENDERER: {gpu}\nGL_VERSION: OpenGL ES {es} Mesa {version}\nSurface Config: buf=32\nSurface Size: 1920x1080 windowed\n"));
        }
        for name in api.scenes() {
            let row = match *name {
                "shading:shading=phong" => format!("[shading] duration={secs}:shading=phong"),
                "bump:bump-render=normals" => format!("[bump] bump-render=normals:duration={secs}"),
                _ => format!("[{name}] duration={secs}"),
            };
            let time = if api == Api::Es { "10.050" } else { "10.000" };
            s.push_str(&format!("{row}: FPS: 100 FrameTime: {time} ms\n"));
        }
        s + &format!("{} Score: 100\n", api.label())
    }
    #[test]
    fn stock_uses_es31() {
        for arm in [false, true] {
            let a = sample(Api::Es, Some(arm));
            let b = if arm {
                a.replace("ES 3.2", "ES 3.1")
            } else {
                a.replace("ES 3.1", "ES 3.2")
            };
            Api::Es.platform(&a, arm, Some(CORRECTED)).unwrap();
            assert!(Api::Es.platform(&b, arm, Some(CORRECTED)).is_err());
        }
    }
    #[test]
    fn pinned_pairing() {
        let old = "bcb165338ff47192a1d6d89d8c0b1d60";
        let stock = "0123456789abcdef0123456789abcdef";
        let active = "abcdabcdabcdabcdabcdabcdabcdabcd";
        let mut logs: Vec<_> = (0..6)
            .map(|i| {
                sample(Api::Vk, Some(i >= 3))
                    .replace(old, active)
                    .replace("Score: 100", &format!("Score: {}", 100 + i))
            })
            .collect();
        let pins = Some([stock, active]);
        assert!(paired(Api::Vk, &logs, pins).is_ok());
        assert!(paired(Api::Vk, &logs, None).is_err());
        for invalid in [
            [active, stock],
            [active, active],
            [stock, old],
            [stock, ""],
            [stock, "00000000000000000000000000000000"],
        ] {
            assert!(paired(Api::Vk, &logs, Some(invalid)).is_err());
        }
        logs[5] = logs[5].replace(active, old);
        assert!(paired(Api::Vk, &logs, pins).is_err());
        for log in &mut logs {
            *log = log.replace(active, old);
        }
        assert!(paired(Api::Vk, &logs, Some([stock, old])).is_err());
        assert!(paired(Api::Vk, &logs, None).is_ok());
    }
    #[test]
    fn pairing() {
        for api in [Api::Es, Api::Vk] {
            let mut logs: Vec<_> = (0..6)
                .map(|i| {
                    sample(api, Some(i >= 3)).replace("Score: 100", &format!("Score: {}", 100 + i))
                })
                .collect();
            assert_eq!(paired(api, &logs, None).unwrap().len(), 6);
            assert!(paired(api, &logs[..5], None).is_err());
            logs.swap(0, 5);
            assert!(paired(api, &logs, None).is_err());
            logs.swap(0, 5);
            logs[1] = logs[1]
                .replace("buf=32", "buf=24")
                .replace("01234567", "f1234567");
            assert!(paired(api, &logs, None).is_err());
            logs[1] = logs[0].clone();
            assert!(paired(api, &logs, None).is_err());
        }
    }
    #[test]
    fn platform_match() {
        for api in [Api::Es, Api::Vk] {
            for cmd in [false, true] {
                let s = sample(api, Some(cmd));
                api.platform(&s, cmd, None).unwrap();
                assert!(api.platform(&s, !cmd, None).is_err());
                assert!(api.parse_run(&s, 5, false).is_ok());
                for bad in [
                    s.replace("V3D 7.1.10.2", "llvmpipe (control)"),
                    s.replace("10.0", "11.0"),
                    s.replace("duration=5", "duration=1"),
                ] {
                    assert!(api.parse_run(&bad, 5, false).is_err());
                }
            }
        }
    }
    #[test]
    fn window_modes() {
        for api in [Api::Vk, Api::Es] {
            let w = api.plan("/suite", 5, true).unwrap();
            let d = api.plan("/suite", 5, false).unwrap();
            let start = |xs: &[String]| xs.iter().position(|x| x == "--size").unwrap();
            assert_eq!(w[start(&w)..], d[start(&d)..]);
            assert!(!w
                .iter()
                .any(|a| matches!(a.as_str(), "--off-screen" | "headless")));
            let expected = if api == Api::Vk {
                "--winsys xcb --present-mode immediate"
            } else {
                "--frame-end swap --swap-mode immediate"
            };
            assert!(w.join(" ").contains(expected));
            assert!(!d.iter().any(|a| a == "immediate"));
        }
    }
    #[test]
    fn package() {
        for api in [Api::Vk, Api::Es] {
            let log = &sample(api, None);
            assert!(api.parse_run(log, 1, true).is_ok());
            assert!(api.parse_run(log, 1, false).is_err());
            assert!(api.parse_run(log, 5, true).is_err());
            assert!(api.plan("/bad/../path", 5, false).is_err());
            assert_eq!(
                api.plan("/suite", 5, false)
                    .unwrap()
                    .iter()
                    .filter(|s| *s == "-b")
                    .count(),
                api.scenes().len()
            );
            let first = log.lines().find(|s| s.starts_with('[')).unwrap();
            for bad in [
                log.replace(first, ""),
                log.replace(first, &format!("{first}\n{first}")),
                log.replace("FrameTime: ", "FrameTime: NaN"),
                log.replace("Score:", "FAIL:"),
                format!("{log}extra\n"),
            ] {
                assert!(api.parse_run(&bad, 1, true).is_err());
            }
        }
    }
    #[test]
    fn meter() {
        for cmd in [false, true] {
            let (state, driver, calls, mode) = if cmd {
                ("active", "27.0.0-devel (git-5040b58efe)", 3001, "true")
            } else {
                ("measuring", "26.2.8-1~bpo13+0~rpt1", 0, "<null>")
            };
            let s = &format!("Q_READY x11 640x360 lean
map maps/demo1.bsp: 112 surfaces, 0 lamps, adapter V3D 7.1.10.2
Q_CONFIG world_cache=false traced_sun=false shadow_atlas=8192 soft=1
Q_START {state} caps=V3DV Mesa Mesa {driver} vsync=0 cap=0 size=(640, 360) scale=1.0 taa=false
Q2_PROGRESS frames=1000
Q2_PROGRESS frames=2000
Q2_PROGRESS frames=3000
Q2_FPS frames=3000 gpu_ms=1.38 render_cpu_ms=0.33 picture_frames=0 wall_fps=500
Q_MEASURE n=3000 draws=3001 fps=500 p99us=5300 worstus=8000 over=0 hidden=0 taa=false missed=0 uncapped=true native=true calls={calls} throughput={mode}
Q_LAST \"adjustments\": 0, V3DV Mesa Mesa {driver}
");
            assert!(studio(s, cmd).is_ok());
            assert!(studio(s, !cmd).is_err());
            for bad in [
                "missed=1",
                "hidden=1",
                "native=false",
                "taa=true",
                "picture_frames=1",
                "scale=0.5",
                "throughput=false",
            ] {
                let key = bad.split_once('=').unwrap().0;
                let altered = s.replace(&format!("{key}="), bad);
                assert!(studio(&altered, cmd).is_err());
            }
            for bad in [
                s.replace("gpu_ms=", "gpu_ms=nan"),
                s.replace("demo1.bsp", "demo2.bsp"),
                s.replace("Q2_PROGRESS", "x"),
                s.replace("calls=", "calls=9"),
                format!("{s}{s}"),
            ] {
                assert!(studio(&bad, cmd).is_err());
            }
        }
    }
}
