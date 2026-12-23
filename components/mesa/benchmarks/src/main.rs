use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::{
    env,
    fs::{self, File},
    io::{self, Write},
    path::{Path, PathBuf},
    process::{Command, Stdio},
    thread,
    time::{Duration, Instant},
};
mod audit;
mod headless;
mod metrics;
mod peak;
mod platform;
mod report;
type R<T> = Result<T, Box<dyn std::error::Error>>;
#[derive(Serialize, Deserialize, Debug)]
#[serde(deny_unknown_fields)]
struct Binary {
    path: PathBuf,
    sha256: String,
}
#[derive(Serialize, Deserialize, Debug)]
#[serde(deny_unknown_fields)]
struct Driver {
    label: String,
    icd: Binary,
    library: Binary,
    #[serde(default)]
    driver_info: String,
}
#[derive(Serialize, Deserialize, Debug)]
#[serde(deny_unknown_fields)]
struct Plan {
    host: String,
    gpu: String,
    tier: String,
    benchmark: String,
    case: String,
    quality: String,
    resolution: String,
    executable: Binary,
    loader: Binary,
    original: Driver,
    modified: Driver,
    args: Vec<String>,
    timeout_s: u64,
    #[serde(default)]
    cwd: Option<PathBuf>,
    #[serde(default)]
    image: Option<String>,
    #[serde(default)]
    frame_ms: Option<String>,
    #[serde(default)]
    score_prefix: Option<String>,
    #[serde(default)]
    device_marker: Option<String>,
    #[serde(default)]
    assets: Vec<Binary>,
    #[serde(default)]
    endurance_hours: Option<u64>,
}
#[derive(Serialize, Deserialize, Debug)]
struct Attempt {
    arm: String,
    run: usize,
    status: String,
    detail: String,
    wall_s: f64,
    score: Option<f64>,
    unit: String,
    gpu_verified: bool,
    driver_loaded: bool,
    loader_loaded: bool,
    exit: Option<i32>,
    frames: Option<metrics::Frames>,
    image: Option<String>,
    samples: Vec<metrics::Sample>,
}
#[derive(Serialize, Deserialize)]
struct Record {
    schema: u64,
    route: String,
    system: String,
    plan: Plan,
    attempts: Vec<Attempt>,
    complete: bool,
}
fn hash(p: &Path) -> R<String> {
    let mut h = Sha256::new();
    io::copy(&mut File::open(p)?, &mut h)?;
    Ok(format!("{:x}", h.finalize()))
}
impl Binary {
    fn verify(&self) -> R<PathBuf> {
        if !self.path.is_absolute() || !self.path.is_file() || hash(&self.path)? != self.sha256 {
            return Err(format!("Unverified file {}", self.path.display()).into());
        }
        Ok(self.path.canonicalize()?)
    }
}
fn budget(t: &str, h: Option<u64>) -> R<u64> {
    Ok(match t {
        "probe" => 0,
        "instant" => 5,
        "quick" => 30,
        "standard" => 180,
        "extended" => 1200,
        "endurance" => match h.unwrap_or(2) {
            v @ 2..=8 => v * 3600,
            _ => return Err("Expected 2 to 8 hours".into()),
        },
        _ => return Err("Unknown tier. Full conformance is excluded.".into()),
    })
}
fn check(p: &Plan) -> R<()> {
    check_inputs(p, None)
}
fn check_inputs(p: &Plan, side: Option<&str>) -> R<()> {
    budget(&p.tier, p.endurance_hours)?;
    if p.timeout_s == 0
        || p.timeout_s > 3600
        || [&p.host, &p.gpu, &p.case, &p.quality, &p.resolution]
            .iter()
            .any(|s| s.trim().is_empty())
    {
        return Err("Missing run settings".into());
    }
    if p.original.library.sha256 == p.modified.library.sha256 {
        return Err("Driver binaries must differ".into());
    }
    for (arm, d) in [("original", &p.original), ("modified", &p.modified)] {
        if side.is_some_and(|s| s != arm) {
            continue;
        }
        let manifest = d.icd.verify()?;
        let j: serde_json::Value = serde_json::from_reader(File::open(&manifest)?)?;
        let s = j["ICD"]["library_path"].as_str().ok_or("Bad ICD")?;
        if manifest.parent().unwrap().join(s).canonicalize()? != d.library.verify()? {
            return Err("ICD does not name pinned library".into());
        }
    }
    for file in [&p.executable, &p.loader]
        .into_iter()
        .chain(p.assets.iter())
    {
        file.verify()?;
    }
    if p.cwd.is_some() && p.benchmark == "cts" {
        return Err("CTS requires a private output directory".into());
    }
    for file in [&p.frame_ms, &p.image].into_iter().flatten() {
        if Path::new(file).components().count() != 1
            || !matches!(
                Path::new(file).components().next(),
                Some(std::path::Component::Normal(_))
            )
        {
            return Err("Expected local output filename".into());
        }
    }
    let exe = p
        .executable
        .path
        .file_name()
        .unwrap()
        .to_string_lossy()
        .to_lowercase();
    match p.benchmark.as_str() {
        "willems-headless" if headless::accepted(p) => {}
        "vkpeak-bounded"
            if cfg!(all(target_os = "linux", target_arch = "aarch64"))
                && p.gpu == "V3D 7.1.10.2"
                && p.executable.sha256 == peak::SHA
                && p.args == ["0", &p.case]
                && matches!(p.case.as_str(), "fp32-scalar" | "fp32-vec4")
                && p.timeout_s <= 15
                && !p.original.driver_info.is_empty()
                && !p.modified.driver_info.is_empty() => {}
        "vkpeak"
            if !p.gpu.contains("V3D")
                && exe.starts_with("vkpeak")
                && p.args == ["0", &p.case]
                && p.case != "all"
                && !p.case.contains(',') => {}
        "cts"
            if exe.starts_with("deqp-vk")
                && [
                    include_str!("../smoke4.txt"),
                    include_str!("../local7.txt"),
                    include_str!("../descriptor5.txt"),
                ]
                .iter()
                .any(|list| list.lines().any(|case| case == p.case))
                && p.args
                    == [
                        format!("--deqp-case={}", p.case),
                        "--deqp-log-filename=case.qpa".into(),
                    ] => {}
        "q2rtx"
            if exe.starts_with("q2rtx")
                && p.args.windows(3).any(|a| a == ["+set", "timedemo", "1"])
                && p.args.windows(3).any(|a| a == ["+set", "vid_vsync", "0"]) => {}
        "khronos-samples"
            if p.args.iter().any(|a| a == "--benchmark")
                && p.args.windows(2).any(|a| {
                    a[0] == "--stop-after-frame" && a[1].parse::<u32>().is_ok_and(|v| v > 0)
                })
                && p.score_prefix.as_ref().is_some_and(|x| !x.is_empty()) => {}
        "willems"
            if p.frame_ms.as_deref() == Some("frames.csv")
                && p.args.iter().any(|a| a == "--benchmark")
                && p.args.iter().any(|a| a == "--benchframetimes")
                && p.args
                    .windows(2)
                    .any(|a| a == ["--benchfilename", "{out}/frames.csv"])
                && !p.args.iter().any(|a| a == "--vsync" || a == "-vs") => {}
        _ => return Err("No private adapter for this workload or invalid arguments".into()),
    }
    Ok(())
}
fn text(p: PathBuf) -> String {
    fs::read(p)
        .ok()
        .map(|b| String::from_utf8_lossy(&b).into_owned())
        .unwrap_or_default()
}
fn has_library(lines: &str, path: &Path) -> bool {
    let Ok(expected) = path.canonicalize() else {
        return false;
    };
    lines
        .lines()
        .filter(|l| l.starts_with("dyld[") || l.starts_with("dyld:"))
        .any(|l| {
            l.find('/').is_some_and(|i| {
                Path::new(l[i..].trim()).canonicalize().ok().as_ref() == Some(&expected)
            })
        })
}
fn read_score(p: &Plan, s: &str) -> Option<(f64, String)> {
    let mut values = s.lines().filter_map(|l| -> Option<(f64, String)> {
        let (v, unit) = match p.benchmark.as_str() {
            "vkpeak" => {
                let (k, v) = l.split_once('=')?;
                if k.trim() != p.case {
                    return None;
                }
                let mut it = v.split_whitespace();
                (it.next()?.parse().ok()?, it.next()?.to_string())
            }
            "q2rtx" => {
                if !l.contains("frames,") || !l.contains(" fps") {
                    return None;
                }
                (
                    l.split_once(" fps")?
                        .0
                        .split_whitespace()
                        .last()?
                        .trim_start_matches('(')
                        .parse()
                        .ok()?,
                    "FPS".to_string(),
                )
            }
            _ => (
                l.trim()
                    .strip_prefix(p.score_prefix.as_deref()?)?
                    .trim()
                    .parse()
                    .ok()?,
                "FPS".into(),
            ),
        };
        if !f64::is_finite(v) || v <= 0. {
            return None;
        }
        Some((v, unit))
    });
    let first = values.next()?;
    if values.next().is_some() {
        return None;
    }
    Some(first)
}
fn run(p: &Plan, d: &Driver, arm: &str, n: usize, folder: &Path) -> R<Attempt> {
    let dir = folder.join(format!("{n:03}-{arm}"));
    fs::create_dir(&dir)?;
    let mut c = Command::new(&p.executable.path);
    c.current_dir(p.cwd.as_deref().unwrap_or(&dir)).env_clear();
    for key in [
        "PATH",
        "USER",
        "LOGNAME",
        "SystemRoot",
        "SYSTEMROOT",
        "WINDIR",
        "COMSPEC",
        "DISPLAY",
        "XAUTHORITY",
        "XDG_RUNTIME_DIR",
        "WAYLAND_DISPLAY",
    ] {
        if let Some(v) = env::var_os(key) {
            c.env(key, v);
        }
    }
    for key in [
        "HOME",
        "USERPROFILE",
        "TMP",
        "TEMP",
        "TMPDIR",
        "XDG_CONFIG_HOME",
        "XDG_CACHE_HOME",
        "XDG_DATA_HOME",
    ] {
        c.env(key, &dir);
    }
    c.env("LC_ALL", "C")
        .env("VK_DRIVER_FILES", &d.icd.path)
        .env("VK_LOADER_LAYERS_DISABLE", "~implicit~")
        .env("SDL_VULKAN_LIBRARY", &p.loader.path);
    let lib = p.loader.path.parent().unwrap();
    if cfg!(target_os = "macos") {
        c.env("DYLD_LIBRARY_PATH", lib)
            .env("DYLD_PRINT_LIBRARIES", "1");
    } else if cfg!(target_os = "linux") {
        c.env(
            "LD_LIBRARY_PATH",
            env::join_paths([lib, d.library.path.parent().unwrap()])?,
        );
    }
    let fixed = p.benchmark == "vkpeak-bounded";
    let scene = p.benchmark == "willems-headless";
    let mut acknowledged = false;
    c.env("MESA_SHADER_CACHE_DISABLE", "true");
    c.args(
        p.args
            .iter()
            .map(|a| a.replace("{out}", &dir.to_string_lossy())),
    )
    .stdin(if fixed || scene {
        Stdio::piped()
    } else {
        Stdio::null()
    })
    .stdout(File::create(dir.join("stdout"))?)
    .stderr(File::create(dir.join("stderr"))?);
    let start = Instant::now();
    let mut child = c.spawn()?;
    let mut timed = false;
    let mut samples = vec![];
    let mut paths = std::collections::BTreeSet::new();
    let mut next = 0.;
    let result = loop {
        if let Some(s) = child.try_wait()? {
            break s;
        }
        let sec = start.elapsed().as_secs_f64();
        if sec >= p.timeout_s as f64 {
            timed = true;
            let _ = child.kill();
            break child.wait()?;
        }
        if sec < 0.5 || sec >= next || fixed {
            metrics::modules(child.id(), &mut paths);
        }
        if sec >= next {
            let s = metrics::sample(child.id(), sec);
            let hot = s.temp_c.is_some_and(|x| x >= 75.);
            samples.push(s);
            next = sec + 0.5;
            if hot {
                let _ = child.kill();
                break child.wait()?;
            }
        }
        if scene
            && !acknowledged
            && text(dir.join("stdout")).contains("Finished. Press enter to terminate")
        {
            metrics::modules(child.id(), &mut paths);
            let live = peak::verified(child.id(), &paths, d, p);
            acknowledged = live
                && child
                    .stdin
                    .take()
                    .is_some_and(|mut pipe| pipe.write_all(b"\n").is_ok());
            if !acknowledged {
                let _ = child.kill();
                break child.wait()?;
            }
        }
        if fixed && !acknowledged {
            let stderr = text(dir.join("stderr"));
            if stderr.contains("READY ") && stderr.ends_with('\n') {
                let before = metrics::sample(child.id(), start.elapsed().as_secs_f64());
                let safe = before.temp_c.is_some_and(|x| x > 0. && x < 75.);
                samples.push(before);
                if !safe {
                    let _ = child.kill();
                    break child.wait()?;
                }
                if !peak::ready(&stderr, &p.case, &d.driver_info)
                    || !peak::verified(child.id(), &paths, d, p)
                    || child
                        .stdin
                        .take()
                        .is_none_or(|mut pipe| pipe.write_all(b"G").is_err())
                {
                    let _ = child.kill();
                    break child.wait()?;
                }
                acknowledged = true;
            }
        }
        thread::sleep(Duration::from_millis(20));
    };
    let wall_s = start.elapsed().as_secs_f64();
    let err = text(dir.join("stderr"));
    let out = text(dir.join("stdout"));
    if !paths.is_empty() {
        fs::write(
            dir.join("modules"),
            paths.iter().cloned().collect::<Vec<_>>().join("\n"),
        )?
    }
    let loaded = |b: &Binary| {
        has_library(&err, &b.path)
            || paths.contains(
                &b.path
                    .canonicalize()
                    .unwrap_or_default()
                    .to_string_lossy()
                    .to_string(),
            )
    };
    let driver_loaded = loaded(&d.library);
    let other = if arm == "original" {
        &p.modified.library
    } else {
        &p.original.library
    };
    let wrong = other.path.is_absolute() && loaded(other);
    let loader_loaded = loaded(&p.loader);
    let log = match p.benchmark.as_str() {
        "cts" => text(dir.join("case.qpa")),
        "q2rtx" => text(dir.join("quake2rtx/baseq2/logs/console.log")),
        _ => String::new(),
    };
    let all = format!("{out}\n{err}\n{log}");
    let csv = if p.benchmark == "willems" {
        metrics::willems(&text(dir.join("frames.csv")), &p.gpu)
    } else {
        None
    };
    let gpu_verified = if fixed {
        acknowledged && peak::ready(&err, &p.case, &d.driver_info)
    } else if scene {
        acknowledged && out.lines().any(|line| line == format!("GPU: {}", p.gpu))
    } else if p.benchmark == "willems" {
        csv.is_some()
    } else if p.benchmark == "vkpeak" {
        err.lines().any(|l| {
            l.split_once('=')
                .is_some_and(|(k, v)| k.trim() == "device" && v.trim() == p.gpu)
        })
    } else {
        all.contains(&p.gpu) && p.device_marker.as_ref().is_none_or(|x| all.contains(x))
    };
    let mut status = "passed";
    let mut detail = "";
    let mut score = None;
    let mut unit = String::new();
    if samples.iter().any(|s| s.temp_c.is_some_and(|x| x >= 75.)) {
        status = "failed";
        detail = "thermal stop"
    } else if timed {
        status = "failed";
        detail = "timeout"
    } else if fixed && !acknowledged {
        status = "failed";
        detail = "pre-dispatch GPU or driver check failed"
    } else if result.code().is_none() || result.code().is_some_and(|x| x < 0) {
        status = "crashed";
        detail = "abnormal process exit"
    } else if !result.success()
        || all.contains("VK_ERROR_DEVICE_LOST")
        || all.contains("SHADER ERROR:")
    {
        status = "failed";
        detail = "execution error"
    } else if !driver_loaded || !loader_loaded || wrong || !gpu_verified {
        status = "failed";
        detail = "unverified GPU or driver route"
    } else if scene {
        if !err.is_empty() || !headless::correct(&p.case, &dir, &out) {
            status = "failed";
            detail = "unexpected output or diagnostics"
        }
    } else if fixed {
        score = peak::score(&p.case, &out);
        unit = "GFLOPS".into();
        if score.is_none() {
            status = "failed";
            detail = "invalid fixed-work result"
        }
    } else if p.benchmark == "cts" {
        let rows = audit::cases(&p.case, &log).unwrap_or_default();
        match rows.split_whitespace().last() {
            Some("passed") => {}
            Some("unsupported") => status = "unsupported",
            Some("skipped") => status = "skipped",
            Some("crashed") => status = "crashed",
            _ => {
                status = "failed";
                detail = "invalid or failing QPA"
            }
        }
    } else if let Some(f) = &csv {
        score = Some(f.fps);
        unit = "FPS".into();
    } else if let Some((v, u)) = read_score(p, if p.benchmark == "q2rtx" { &log } else { &out }) {
        score = Some(v);
        unit = u;
    } else {
        status = "failed";
        detail = "no unique positive metric"
    }
    let image = p.image.as_ref().and_then(|f| hash(&dir.join(f)).ok());
    let frames = csv.or_else(|| {
        p.frame_ms
            .as_ref()
            .and_then(|f| metrics::frames(&text(dir.join(f))))
    });
    if status == "passed"
        && ((p.image.is_some() && image.is_none()) || (p.frame_ms.is_some() && frames.is_none()))
    {
        status = "failed";
        detail = "missing image or frame data"
    }
    Ok(Attempt {
        run: n,
        arm: arm.into(),
        wall_s,
        score,
        unit,
        status: status.into(),
        detail: detail.into(),
        exit: result.code(),
        driver_loaded,
        loader_loaded,
        gpu_verified,
        samples,
        image,
        frames,
    })
}

fn save(dst: &Path, r: &Record) -> R<()> {
    let tmp = dst.join("receipt.tmp");
    fs::write(&tmp, serde_json::to_vec_pretty(r)?)?;
    fs::rename(tmp, dst.join("receipt.json"))?;
    Ok(())
}
fn execute(source: &str, dst: &str) -> R<()> {
    let p: Plan = serde_json::from_reader(File::open(source)?)?;
    check(&p)?;
    let duration = budget(&p.tier, p.endurance_hours)? as f64;
    fs::create_dir(dst)?;
    let root = Path::new(dst).canonicalize()?;
    let mut r = Record {
        schema: 1,
        route: "native-vulkan".into(),
        system: format!("{}-{}", env::consts::OS, env::consts::ARCH),
        plan: p,
        attempts: vec![],
        complete: false,
    };
    let mut spent = [0., 0.];
    let mut n = 0;
    loop {
        let i = [0, 1, 1, 0][n % 4];
        let p = &r.plan;
        let (d, arm) = if i == 0 {
            (&p.original, "original")
        } else {
            (&p.modified, "modified")
        };
        let a = run(p, d, arm, n, &root)?;
        spent[i] += a.wall_s;
        eprintln!(
            "{} {} {} {:?} {} {}",
            arm, n, a.status, a.score, a.unit, a.detail
        );
        let bad = !matches!(a.status.as_str(), "passed" | "unsupported" | "skipped");
        let hot = a.samples.iter().any(|s| s.temp_c.is_some_and(|x| x >= 75.));
        r.attempts.push(a);
        save(&root, &r)?;
        n += 1;
        if bad || hot {
            return Err("Stopped on a failed run or thermal limit".into());
        }
        if n % 2 == 0
            && (p.benchmark == "cts"
                || duration == 0.
                || (n % 4 == 0 && spent[0].min(spent[1]) >= duration))
        {
            break;
        }
    }
    check(&r.plan)?;
    r.complete = true;
    save(&root, &r)?;
    fs::write(root.join("leaderboard.md"), report::render(&[r]))?;
    Ok(())
}
fn main() -> R<()> {
    let args = env::args().skip(1).collect::<Vec<_>>();
    match args.as_slice() {
        [op,profile,side,dir] if op=="platform"=>platform::execute(profile,side,dir),
        [op,first,second] if op=="compare-platforms"=>platform::compare(first,second),
        [op,first,second] if op=="compare-host"=>platform::compare_host(first,second),
        [op,record,log] if op=="audit-pi"=>{
            println!("{}",audit::verify(&serde_json::from_reader(File::open(record)?)?,&fs::read_to_string(log)?)?);Ok(())
        }
        [op,list,qpa] if op=="cases"=>{
            print!("{}",audit::cases(&fs::read_to_string(list)?,&fs::read_to_string(qpa)?)?);Ok(())
        }
        [op, plan, dst] if op == "run" => execute(plan, dst),
        [op, plan] if op == "check" => check(&serde_json::from_reader(File::open(plan)?)?),
        [op, items @ ..] if op == "report" && !items.is_empty() => {
            let mut runs = vec![];
            for p in items {
                let r: Record = serde_json::from_reader(File::open(p)?)?;
                if r.schema != 1 {
                    return Err("Unknown schema".into());
                }
                runs.push(r)
            }
            print!("{}", report::render(&runs));
            Ok(())
        }
        [op] if op == "catalog" => {
            print!("{}", include_str!("../catalog.tsv"));
            Ok(())
        }
        _ => Err("Use catalog | check PLAN | run PLAN NEW_DIR | report RECEIPT... | audit-pi RECEIPT LOG | cases LIST QPA | platform PLAN original|modified NEW_DIR | compare-platforms PI_JSON COMMAND_JSON | compare-host PI_LOG COMMAND_LOG".into()),
    }
}
#[test]
fn tiers() {
    assert_eq!(budget("endurance", Some(8)).unwrap(), 28800);
    assert!(budget("endurance", Some(9)).is_err());
    assert!(budget("conformance", None).is_err());
}
