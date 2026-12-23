use super::*;
#[derive(Serialize, Deserialize)]
struct Platform {
    board: String,
    boot: String,
    kernel: String,
    os: String,
    arm: String,
    loader: String,
    driver: String,
    case: String,
    client: String,
    gpu: String,
    settings: String,
    attempts: Vec<Attempt>,
}
pub fn execute(file: &str, arm: &str, dest: &str) -> R<()> {
    let p: Plan = serde_json::from_reader(File::open(file)?)?;
    let (d, os) = match arm {
        "original" => (&p.original, "Raspberry Pi OS"),
        "modified" => (&p.modified, "Command OS"),
        _ => return Err("Use original or modified".into()),
    };
    let kernel = fs::read_to_string("/proc/sys/kernel/osrelease")?
        .trim()
        .to_string();
    let boot = fs::read_to_string("/proc/sys/kernel/random/boot_id")?
        .trim()
        .to_string();
    let board = hash(Path::new("/proc/device-tree/serial-number"))?;
    if !(kernel.contains("+rpt-rpi-2712") && arm == "original"
        || kernel.contains("command-pi5") && arm == "modified")
        || p.benchmark != "vkpeak-bounded"
        || p.tier != "instant"
        || p.gpu != "V3D 7.1.10.2"
        || boot.len() != 36
    {
        return Err("Unexpected platform".into());
    }
    check_inputs(&p, Some(arm))?;
    fs::create_dir(dest)?;
    let root = Path::new(dest).canonicalize()?;
    let mut r = Platform {
        board,
        boot,
        kernel,
        os: os.into(),
        arm: arm.into(),
        loader: p.loader.sha256.clone(),
        driver: d.library.sha256.clone(),
        case: p.case.clone(),
        client: p.executable.sha256.clone(),
        gpu: p.gpu.clone(),
        settings: p.quality.clone(),
        attempts: vec![],
    };
    for i in 0..6 {
        let a = run(&p, d, arm, i, &root)?;
        let ok = a.status == "passed";
        eprintln!("{} {} {} {:?} {}", arm, i, a.status, a.score, a.detail);
        r.attempts.push(a);
        fs::write(root.join("platform.json"), serde_json::to_vec_pretty(&r)?)?;
        if !ok {
            return Err("Stopped after failed attempt".into());
        }
    }
    check_inputs(&p, Some(arm))?;
    if fs::read_to_string("/proc/sys/kernel/random/boot_id")?.trim() != r.boot {
        return Err("Boot changed".into());
    }
    Ok(())
}
impl Platform {
    fn median(&self) -> R<f64> {
        let mut v = Vec::new();
        if self.attempts.len() != 6
            || self.client != peak::SHA
            || self.board.len() != 64
            || self.boot.len() != 36
        {
            return Err("Incomplete comparison".into());
        }
        for (i, a) in self.attempts.iter().enumerate() {
            let n = a.score.ok_or("No score")?;
            if a.run != i
                || a.arm != self.arm
                || a.unit != "GFLOPS"
                || a.exit != Some(0)
                || a.status != "passed"
                || !a.driver_loaded
                || !a.loader_loaded
                || !a.gpu_verified
                || !n.is_finite()
                || n <= 0.
                || a.samples.is_empty()
                || a.samples
                    .iter()
                    .any(|x| !x.temp_c.is_some_and(|v| v > 0. && v < 75.))
            {
                return Err("Invalid run".into());
            }
            v.push(n);
        }
        v.sort_by(f64::total_cmp);
        Ok((v[2] + v[3]) * 0.5)
    }
}
pub fn compare(one: &str, two: &str) -> R<()> {
    let a: Platform = serde_json::from_reader(File::open(one)?)?;
    let b: Platform = serde_json::from_reader(File::open(two)?)?;
    if a.board != b.board
        || a.os != "Raspberry Pi OS"
        || b.os != "Command OS"
        || !a.kernel.contains("+rpt-rpi-2712")
        || !b.kernel.contains("command-pi5")
        || !matches!(a.case.as_str(), "fp32-scalar" | "fp32-vec4")
        || a.gpu != "V3D 7.1.10.2"
        || [&a.driver, &b.driver, &a.loader, &b.loader, &a.board]
            .iter()
            .any(|s| s.len() != 64 || !s.bytes().all(|c| c.is_ascii_hexdigit()))
        || a.kernel == b.kernel
        || a.boot == b.boot
        || a.arm != "original"
        || b.arm != "modified"
        || a.driver == b.driver
        || a.client != b.client
        || a.gpu != b.gpu
        || a.case != b.case
        || a.settings != b.settings
    {
        return Err("Incompatible comparison".into());
    }
    let x = a.median()?;
    let y = b.median()?;
    println!(
        "| {} | {} | {:.3} | {:.3} | {:+.2}% |",
        a.gpu,
        a.case,
        x,
        y,
        100. * (y / x - 1.)
    );
    Ok(())
}

fn host_times(raw: &str) -> R<[f64; 4]> {
    let mut rows = raw.lines();
    let mut samples: [Vec<u64>; 4] = Default::default();
    let mut take = |prefix: &str, field: &str, sum: bool| -> R<u64> {
        let line = rows.next().ok_or("Truncated host log")?;
        let suffix = line.strip_prefix(prefix).ok_or("Unexpected host record")?;
        if sum && !suffix.ends_with(" sum=2199022206976") {
            return Err("Read checksum failed".into());
        }
        let values = suffix
            .split_whitespace()
            .filter_map(|s| s.strip_prefix(field))
            .collect::<Vec<_>>();
        if values.len() != 1 {
            return Err("Missing or duplicate field".into());
        }
        let v = values[0].parse::<u64>()?;
        if v == 0 {
            return Err("Zero time".into());
        }
        Ok(v)
    };
    for _ in 0..3 {
        for i in 0..6 {
            samples[0].push(take(
                &format!("ROUNDTRIP {i} count=2048 "),
                "p50_ns=",
                false,
            )?);
        }
        samples[1].push(take("FILL bytes=16777216 ", "ns=", false)?);
        for i in 0..6 {
            for j in 0..2 {
                let idx = (i + j) % 2;
                let stride = [1, 4051][idx];
                samples[2 + idx].push(take(
                    &format!("READ {i} stride={stride} bytes=16777216 "),
                    "ns=",
                    true,
                )?);
            }
        }
        if take("HOST_WORK_PASS exchanges=12288 ", "bytes_read=", false)? != 201326592 {
            return Err("Byte count".into());
        }
    }
    if rows.next().is_some() {
        return Err("Extra host record".into());
    }
    Ok(samples.map(|mut v| {
        v.sort_unstable();
        let n = v.len();
        (v[(n - 1) / 2] as f64 + v[n / 2] as f64) / 2.
    }))
}
pub fn compare_host(a: &str, b: &str) -> R<()> {
    let a = host_times(&fs::read_to_string(a)?)?;
    let b = host_times(&fs::read_to_string(b)?)?;
    for (i, name) in [
        "Thread round trip p50",
        "16 MiB fill",
        "16 MiB sequential read",
        "16 MiB stride 4051 read",
    ]
    .iter()
    .enumerate()
    {
        println!(
            "| {name} | {:.1} | {:.1} | {:+.2}% |",
            a[i],
            b[i],
            100. * (b[i] / a[i] - 1.)
        );
    }
    Ok(())
}
