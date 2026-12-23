use super::*;

// Validate a private Pi operator log against the runner's machine-readable record.
// Measurements get no credit for startup, dropped pairs or an unobserved compute queue.
pub fn verify(r: &Record, log: &str) -> R<String> {
    let p = &r.plan;
    if r.schema != 1
        || r.system != "linux-aarch64"
        || r.route != "native-vulkan"
        || p.gpu != "V3D 7.1.10.2"
        || p.benchmark != "vkpeak-bounded"
        || p.executable.sha256 != peak::SHA
        || p.args != ["0", &p.case]
        || p.original.library.sha256 == p.modified.library.sha256
        || !r.complete
        || r.attempts.is_empty()
    {
        return Err("Expected completed native Pi fixed-work record".into());
    }
    for marker in [
        "FAN_MAX",
        "BENCH_EXIT 0",
        "SCRATCH_CLEAR",
        "DONE",
        "LEASES_CLOSED 2 CLEAR 1",
    ] {
        if log.lines().filter(|&l| l == marker).count() != 1 {
            return Err(format!("Missing or duplicate {marker}").into());
        }
    }
    if !log
        .lines()
        .any(|l| l.starts_with("RESTORED step_wise ") && l.ends_with(" 0"))
        || log.lines().any(|l| {
            l.starts_with("KERNEL_ROWS ") && !l.ends_with(" FAULTS 0")
                || l.starts_with("cma_alloc_fail ") && l != "cma_alloc_fail 0"
        })
    {
        return Err("Fault or missing fan restoration".into());
    }
    let csd = log
        .lines()
        .filter(|l| l.starts_with("csd\t"))
        .map(|l| -> R<(u64, u64)> {
            let mut fields = l.split_whitespace().skip(2);
            Ok((
                fields.next().ok_or("jobs")?.parse()?,
                fields.next().ok_or("duration")?.parse()?,
            ))
        })
        .collect::<R<Vec<_>>>()?;
    if csd.len() != 2
        || csd[1].0.checked_sub(csd[0].0) != Some(12 * r.attempts.len() as u64)
        || csd[1].1 <= csd[0].1
    {
        return Err("Unexpected CSD work".into());
    }
    let raw = log
        .lines()
        .filter(|l| l.starts_with("PAIR ") || l.starts_with("fp32-"))
        .collect::<Vec<_>>();
    let drivers = log
        .lines()
        .filter_map(|l| l.strip_prefix("driver       = "))
        .collect::<Vec<_>>();
    if raw.len() != 7 * r.attempts.len() || drivers.len() != r.attempts.len() {
        return Err("Raw record count".into());
    }
    for (i, a) in r.attempts.iter().enumerate() {
        let original = matches!(i % 4, 0 | 3);
        let (arm, d) = if original {
            ("original", &p.original)
        } else {
            ("modified", &p.modified)
        };
        let observed = peak::score(&p.case, &(raw[i * 7..i * 7 + 7].join("\n") + "\n"))
            .ok_or("Bad timing pair")?;
        if a.run != i
            || a.arm != arm
            || a.status != "passed"
            || a.exit != Some(0)
            || !a.driver_loaded
            || !a.loader_loaded
            || !a.gpu_verified
            || a.score != Some(observed)
            || a.unit != "GFLOPS"
            || drivers[i] != d.driver_info
            || a.samples.is_empty()
            || a.samples
                .iter()
                .any(|s| !s.temp_c.is_some_and(|v| v > 0. && v < 75.))
        {
            return Err(format!("Unverified attempt {i}").into());
        }
    }
    Ok(format!(
        "{} · {} vs {} · {} verified launches · {} compute jobs · {:.2} ms CSD runtime",
        p.case,
        p.original.label,
        p.modified.label,
        r.attempts.len(),
        csd[1].0 - csd[0].0,
        (csd[1].1 - csd[0].1) as f64 / 1e6
    ))
}

pub fn cases(list: &str, qpa: &str) -> R<String> {
    let expected = list.lines().collect::<Vec<_>>();
    if expected.is_empty()
        || expected
            .iter()
            .any(|c| !c.starts_with("dEQP-VK.") || c.contains('*'))
        || expected
            .iter()
            .collect::<std::collections::HashSet<_>>()
            .len()
            != expected.len()
        || qpa.lines().filter(|l| *l == "#beginSession").count() != 1
        || qpa.trim_end().lines().last() != Some("#endSession")
    {
        return Err("Invalid case list or truncated QPA".into());
    }
    let mut rows = String::from("case\tstatus\n");
    let mut i = 0;
    let mut open = None;
    let mut status = None;
    let mut xml = false;
    for l in qpa.lines() {
        if let Some(case) = l.strip_prefix("#beginTestCaseResult ") {
            if open.is_some() || expected.get(i) != Some(&case) {
                return Err("Unexpected case sequence".into());
            }
            open = Some(case);
        } else if let Some(s) = l.strip_prefix("<TestCaseResult CasePath=\"") {
            if xml || s.split_once('"').map(|p| p.0) != open || open.is_none() {
                return Err("Wrong XML case".into());
            }
            xml = true;
        } else if let Some(s) = l.trim().strip_prefix("<Result StatusCode=\"") {
            if !xml || status.is_some() {
                return Err("Unexpected result".into());
            }
            status = Some(match s.split_once('"').ok_or("Invalid result")?.0 {
                "Pass" => "passed",
                "NotSupported" => "unsupported",
                "Waiver" => "skipped",
                "Crash" | "Timeout" => "crashed",
                "Fail"
                | "InternalError"
                | "ResourceError"
                | "QualityWarning"
                | "CompatibilityWarning" => "failed",
                _ => return Err("Unknown CTS status".into()),
            });
        } else if l == "#endTestCaseResult" {
            rows += &format!(
                "{}\t{}\n",
                open.take().ok_or("No case")?,
                status.take().ok_or("No result")?
            );
            xml = false;
            i += 1;
        }
    }
    if i != expected.len() || open.is_some() {
        return Err("Incomplete CTS run".into());
    }
    Ok(rows)
}

#[test]
fn cts_integrity() {
    let good="#beginSession\n#beginTestCaseResult dEQP-VK.a\n<TestCaseResult CasePath=\"dEQP-VK.a\">\n <Result StatusCode=\"Pass\">OK</Result>\n</TestCaseResult>\n#endTestCaseResult\n#endSession";
    assert!(cases("dEQP-VK.a", good).unwrap().contains("passed"));
    assert!(cases("dEQP-VK.a", &good.replace("Pass", "NotSupported"))
        .unwrap()
        .contains("unsupported"));
    assert!(cases("dEQP-VK.a", &good.replace("Pass", "Fail"))
        .unwrap()
        .contains("failed"));
    assert!(cases("dEQP-VK.a", &good.replace("#endSession", "")).is_err());
    assert!(cases("dEQP-VK.b", good).is_err());
    assert!(cases("dEQP-VK.a", &good.replacen("VK.a", "VK.b", 1)).is_err());
    assert!(cases("dEQP-VK.a", &good.repeat(2)).is_err());
}
