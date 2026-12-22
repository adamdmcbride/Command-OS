//! Lab build only. Queries the standard kernel policy interfaces and
//! immediately withdraws out-of-range requests before starting any load.
use super::*;
use std::os::unix::process::CommandExt;
pub(super) fn range(w: &mut Watch) -> R<()> {
    let info = get("/sys/kernel/debug/dri/0/i915_rps_boost_info")?;
    check(
        info.contains("max soft:1100, hard:1100"),
        "unknown GPU hard limit",
    )?;
    for (file, request, stock) in [(cpu(0), 3000000, CPU_STOCK), (MAX.into(), 1150, GPU_STOCK)] {
        w.tick(true)?;
        let result = write_value(&file, request);
        if file == cpu(0) && result.is_ok() {
            sleep(Duration::from_millis(150));
        }
        let readback = num(&file);
        // An accepted CPUFreq request can be clamped without changing the
        // visible effective cap. Always reset the underlying QoS request.
        write_value(&file, stock)?;
        check(num(&file)? == stock, "reset failed")?;
        let got = readback?;
        println!(
            "BOUNDARY {file} request={request} write={result:?} effective={got} restored={stock}"
        );
        if let Err(e) = result {
            check(
                e.kind() == io::ErrorKind::InvalidInput,
                "unexpected write failure",
            )?;
        }
        check(got == stock, "unexpected policy range")?;
        matches_limits(profile("maximum")?)?;
    }
    Ok(())
}
pub(super) fn measure(w: &mut Watch, p: Profile) -> R<()> {
    let lib = "/opt/command-os/desktop-mesa27-joint-v";
    for kind in ["cpu", "gpu"] {
        let (temp, rpm) = w.tick(true)?;
        check(temp < 60000 && rpm >= 5700, "pulse start limits")?;
        let mut child = Command::new("/usr/bin/taskset")
            .args(["-c", "0", "/run/command-clock-test/pulse", kind])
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
        let start = Instant::now();
        let mut readings = Vec::new();
        let mut mapped = false;
        let outcome = (|| {
            loop {
                if let Some(status) = child.try_wait()? {
                    check(status.success(), &format!("{kind} exited {status}"))?;
                    break;
                }
                check(start.elapsed() < Duration::from_secs(3), "pulse timeout")?;
                let (t, r) = w.tick(true)?;
                check(t < 70000 && r >= 5500, "pulse safety stop")?;
                matches_limits(p)?;
                let value = if kind == "gpu" {
                    if !mapped {
                        let maps = fs::read_to_string(format!("/proc/{}/maps", child.id()))
                            .unwrap_or_default();
                        mapped=maps.contains("/opt/command-os/desktop-mesa27-joint-v/lib64/libgallium-27.0.0-devel.so");
                    }
                    num("/sys/class/drm/card0/gt_act_freq_mhz")?
                } else {
                    num(&policy(0, "cpuinfo_avg_freq"))?
                };
                if start.elapsed() >= Duration::from_millis(50) {
                    readings.push(value);
                }
                sleep(Duration::from_millis(10));
            }
            Ok::<(), io::Error>(())
        })();
        if outcome.is_err() {
            let _ = child.kill();
            let _ = child.wait();
        }
        outcome?;
        check(readings.len() >= 5, "insufficient hardware samples")?;
        if kind == "gpu" {
            check(mapped, "Joint V not mapped")?;
        }
        println!("SAMPLES {kind} {readings:?}");
        readings.sort_unstable();
        println!(
            "MEASURED {kind} n={} median={} max={} mapped_joint_v={mapped}",
            readings.len(),
            readings[readings.len() / 2],
            readings.last().unwrap()
        );
        sleep(Duration::from_millis(500));
    }
    Ok(())
}
