// Lab only. The child is unprivileged. RAPL counters cover the whole package,
// including the desktop. Record individual intervals for comparisons.
use super::*;
use std::os::unix::process::CommandExt;
fn sample() -> R<[u64; 3]> {
    let mut v = [0; 3];
    for (i, suffix) in ["", ":0", ":1"].iter().enumerate() {
        v[i] = get(&format!("{BASE}{suffix}/energy_uj"))?
            .parse()
            .map_err(io::Error::other)?;
    }
    Ok(v)
}
fn safety(w: &mut Watch, n: Option<u32>) -> R<(u32, u32)> {
    let (temp, rpm) = w.tick(true)?;
    check(temp < 73000 && rpm >= 5550, "pulse temperature or fan stop")?;
    check(
        num(&sensor("applesmc", "fan1_min")?)? == 6199,
        "cooling control lost",
    )?;
    matches_limits(profile("maximum")?)?;
    verify(n)?;
    for lane in [16, 47, 56, 57, 58, 60, 63, 65] {
        for file in ["pause", "cancel-current"] {
            check(
                !Path::new(&format!(
                    "/home/deck/command-hardware-test/iris{lane}/{file}"
                ))
                .try_exists()?,
                "cancelled",
            )?;
        }
    }
    Ok((temp, rpm))
}
pub(crate) fn experiment(w: &mut Watch, policy: &mut Policy, seconds: u64) -> R<()> {
    let n = policy.current;
    check(
        seconds == 4 || (seconds == 30 && matches!(n, Some(15 | 20))),
        "unsupported load",
    )?;
    check(
        get(&format!("{BASE}:0/name"))? == "core" && get(&format!("{BASE}:1/name"))? == "uncore",
        "unexpected RAPL domains",
    )?;
    let range = 262143328850u64;
    for suffix in ["", ":0", ":1"] {
        check(
            get(&format!("{BASE}{suffix}/max_energy_range_uj"))? == range.to_string(),
            "counter range mismatch",
        )?;
    }
    let mut cool = 0;
    for _ in 0..200 {
        let (t, _) = safety(w, n)?;
        if t <= 51000 {
            cool += 1;
        } else {
            cool = 0
        }
        if cool >= 10 {
            break;
        }
        sleep(Duration::from_millis(50));
    }
    check(cool >= 10, "cooldown timeout")?;
    let (initial, rpm) = safety(w, n)?;
    let idle = sample()?;
    let t0 = Instant::now();
    for _ in 0..10 {
        sleep(Duration::from_millis(50));
        safety(w, n)?;
    }
    let e0 = sample()?;
    let idle_w = delta(idle[0], e0[0], range) as f64 / t0.elapsed().as_micros() as f64;
    println!("BEGIN temp_mC={initial} fan={rpm} idle_w={idle_w:.2}");
    check(idle_w < 12.0, "background demand high")?;
    let lib = "/opt/command-os/desktop-mesa27-joint-v";
    let start = Instant::now();
    let mut child = Command::new("/usr/bin/taskset")
        .args([
            "-c",
            "0,1",
            "/run/command-power-test/pulse",
            if seconds == 30 { "long" } else { "gpu" },
        ])
        .current_dir("/")
        .env_clear()
        .uid(1000)
        .gid(1000)
        .env("HOME", "/nonexistent")
        .env("MESA_SHADER_CACHE_DISABLE", "true")
        .env(
            "LD_LIBRARY_PATH",
            format!("{lib}/lib64:/opt/command-os/graphics/lib"),
        )
        .env("LIBGL_DRIVERS_PATH", format!("{lib}/lib64/dri"))
        .env("__EGL_VENDOR_LIBRARY_FILENAMES", format!("{lib}/egl.json"))
        .spawn()?;
    let mut peak = initial;
    let mut mapped = false;
    let mut last = (0u64, e0);
    let mut count = 0;
    let mut longest = 0;
    let mut fast_peak = 0.0_f64;
    let result = (|| {
        loop {
            let state = child.try_wait()?;
            let (t, r) = safety(w, policy.current)?;
            policy.update(t, start.elapsed())?;
            peak = peak.max(t);
            let now = sample()?;
            let us = start.elapsed().as_micros() as u64;
            let dt = us - last.0;
            longest = longest.max(dt);
            let pw = delta(last.1[0], now[0], range) as f64 / dt as f64;
            if dt >= 35000 {
                fast_peak = fast_peak.max(pw);
            }
            let gpu = num("/sys/class/drm/card0/gt_act_freq_mhz")?;
            println!(
                "ROW {us} {t} {r} {gpu} {} {} {} {pw:.2}",
                now[0], now[1], now[2]
            );
            if let Some(s) = state {
                check(
                    s.success()
                        && mapped
                        && us >= seconds * 1000000
                        && us < seconds * 1000000 + 1500000
                        && count >= seconds * 15
                        && longest < 150000,
                    "child or driver mismatch",
                )?;
                let power = std::array::from_fn::<_, 3, _>(|i| {
                    delta(e0[i], now[i], range) as f64 / us as f64
                });
                println!("SUMMARY elapsed_us={us} package_w={:.3} core_w={:.3} uncore_w={:.3} energy_j={:.3} max_interval_w={fast_peak:.2} peak_mC={peak} max_gap_us={longest} joint_v={mapped}",power[0],power[1],power[2],power[0]*us as f64/1e6);
                break;
            }
            check(
                us < seconds * 1000000 + 1500000 && dt < 150000,
                "sampling deadline",
            )?;
            if !mapped {
                mapped = fs::read_to_string(format!("/proc/{}/maps", child.id()))
                    .unwrap_or_default()
                    .contains(
                        "/opt/command-os/desktop-mesa27-joint-v/lib64/libgallium-27.0.0-devel.so",
                    );
            }
            last = (us, now);
            count += 1;
            sleep(Duration::from_millis(count * 50).saturating_sub(start.elapsed()));
        }
        check(
            w.throttle == counters()? && w.oom0 == oom()? && w.sid == seat()?,
            "postflight changed",
        )
    })();
    if result.is_err() {
        let _ = child.kill();
        let _ = child.wait();
    }
    result
}
