use super::*;
pub const SHA: &str = "9e979790aec99812953a988d3c03d2c922e7e51b5e136084747394c2126ea791";
pub fn ready(log: &str, case: &str, expected: &str) -> bool {
    // vkpeak prints a blank line after the supervisor acknowledges READY.
    let rows: Vec<_> = log.strip_suffix("\n\n").unwrap_or(log).lines().collect();
    rows.len() == 3
        && rows[0] == "device       = V3D 7.1.10.2"
        && !expected.is_empty()
        && rows[1] == format!("driver       = {expected}")
        && rows[2] == format!("READY {case} invocations=65536 loop=16 pairs=6")
}
#[cfg(not(target_os = "linux"))]
pub fn verified(_: u32, _: &std::collections::BTreeSet<String>, _: &Driver, _: &Plan) -> bool {
    false
}
#[cfg(target_os = "linux")]
pub fn verified(
    pid: u32,
    paths: &std::collections::BTreeSet<String>,
    d: &Driver,
    p: &Plan,
) -> bool {
    use std::os::unix::fs::MetadataExt;
    let maps = text(format!("/proc/{pid}/maps").into());
    let mapped = |b: &Binary| {
        let Ok(path) = b.verify() else { return false };
        let Ok(md) = path.metadata() else {
            return false;
        };
        let Some(name) = path.to_str() else {
            return false;
        };
        paths.contains(name)
            && maps.lines().any(|l| {
                l.ends_with(name)
                    && l.split_whitespace()
                        .nth(4)
                        .and_then(|n| n.parse::<u64>().ok())
                        == Some(md.ino())
            })
    };
    let render = fs::read_dir(format!("/proc/{pid}/fd")).is_ok_and(|ls| {
        ls.flatten()
            .any(|f| fs::read_link(f.path()).is_ok_and(|x| x == Path::new("/dev/dri/renderD128")))
    });
    render
        && mapped(&d.library)
        && mapped(&p.loader)
        && paths.iter().filter(|s| s.contains("libvulkan")).count() == 2
}
pub fn score(case: &str, log: &str) -> Option<f64> {
    let n = match case {
        "fp32-scalar" => 1.0,
        "fp32-vec4" => 4.0,
        _ => return None,
    };
    let mut rows = log.lines();
    let mut peak = 0.0_f64;
    for i in 0..6 {
        let row = rows.next()?;
        let mut words = row.split_whitespace().skip(2);
        let a = words.next()?.parse::<f64>().ok()?;
        let b = words.next()?.parse::<f64>().ok()?;
        if !(a > 0. && b > 0. && a <= 125. && b <= 125.) || row != format!("PAIR {i} {a:.9} {b:.9}")
        {
            return None;
        }
        peak = peak.max((512. / a).max(513. / b) * 65536. * n / 1e6);
    }
    let row = rows.next()?;
    let v = row.split_whitespace().nth(2)?.parse::<f64>().ok()?;
    (v > 0.
        && (v - peak).abs() < 0.00501
        && row == format!("{case:<12} = {v:.2} GFLOPS")
        && rows.next().is_none()
        && log.ends_with('\n'))
    .then_some(v)
}
#[test]
fn fixed() {
    let case = "fp32-scalar";
    let mut s = (0..6)
        .map(|i| format!("PAIR {i} 1.000000000 1.000000000\n"))
        .collect::<String>();
    s.push_str("fp32-scalar  = 33.62 GFLOPS\n");
    assert_eq!(score(case, &s), Some(33.62));
    for wrong in [
        s.replace("PAIR 3", "PAIR 4"),
        s.replace("33.62", "33.65"),
        s.replace("1.000", "130.000"),
        s.replace("1.000", "NaN"),
        s.repeat(2),
    ] {
        assert_eq!(score(case, &wrong), None)
    }
    assert_eq!(score("fp32-vec4", &s), None);
    let r="device       = V3D 7.1.10.2\ndriver       = V3DV\nREADY fp32-scalar invocations=65536 loop=16 pairs=6\n";
    assert!(ready(r, case, "V3DV"));
    assert!(!ready(r, case, "other"));
    assert!(!ready(&r.replace("V3D ", "lvp "), case, "V3DV"));
    assert!(ready(&format!("{r}\n"), case, "V3DV"));
    assert!(!ready(&format!("{r}\nwarning\n"), case, "V3DV"));
}
