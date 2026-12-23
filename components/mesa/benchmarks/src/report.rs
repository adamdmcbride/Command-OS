use super::*;
fn median(mut v: Vec<f64>) -> Option<f64> {
    if v.is_empty() || v.iter().any(|x| !x.is_finite() || *x <= 0.) {
        return None;
    }
    v.sort_by(f64::total_cmp);
    let n = v.len();
    Some((v[(n - 1) / 2] + v[n / 2]) / 2.)
}
fn delta(a: f64, b: f64) -> f64 {
    (b / a - 1.) * 100.
}
fn esc(s: &str) -> String {
    s.replace(['|', '\n', '\r'], " ")
}
fn score(v: Option<f64>) -> String {
    v.map_or("—".into(), |n| format!("{n:.3}"))
}
fn maximum(v: impl Iterator<Item = f64>) -> String {
    score(v.filter(|x| x.is_finite()).max_by(f64::total_cmp))
}
pub fn render(runs: &[Record]) -> String {
    let mut out=String::from("# Command Mesa · physical comparisons\n\nHigher is better for throughput and FPS. Each row uses independent per-driver medians. Negative changes are flagged even when small enough to be noise.\n\n| GPU and host | Route | Workload | Tier | Unit | Original | Modified | Change | Result |\n|---|---|---|---|---|---:|---:|---:|---|\n");
    let mut notes = String::new();
    for r in runs {
        let p = &r.plan;
        let all = &r.attempts;
        let units = all.first().map(|a| a.unit.as_str()).unwrap_or("");
        let valid = r.complete
            && !all.is_empty()
            && r.route == "native-vulkan"
            && p.original.library.sha256 != p.modified.library.sha256
            && all.iter().enumerate().all(|(i, a)| {
                a.run == i
                    && a.arm == ["original", "modified", "modified", "original"][i % 4]
                    && a.status == "passed"
                    && a.driver_loaded
                    && a.loader_loaded
                    && a.gpu_verified
                    && a.exit == Some(0)
                    && a.unit == units
                    && a.image == all[0].image
                    && (p.image.is_none() || a.image.is_some())
                    && (p.frame_ms.is_none() || a.frames.is_some())
            })
            && all.len() % 2 == 0;
        let enough = budget(&p.tier, p.endurance_hours).is_ok_and(|min| {
            matches!(p.benchmark.as_str(), "cts" | "willems-headless")
                || (min > 0
                    && all.len() % 4 == 0
                    && ["original", "modified"].iter().all(|arm| {
                        all.iter()
                            .filter(|a| a.arm == *arm)
                            .map(|a| a.wall_s)
                            .sum::<f64>()
                            >= min as f64
                    }))
        });
        let valid = valid
            && enough
            && all.iter().all(|a| {
                a.wall_s.is_finite()
                    && a.wall_s > 0.
                    && !a.samples.iter().any(|s| s.temp_c.is_some_and(|t| t >= 75.))
            });
        let query = |arm: &str| {
            if valid {
                median(
                    all.iter()
                        .filter(|a| a.arm == arm)
                        .map(|a| a.score.unwrap_or_default())
                        .collect(),
                )
            } else {
                None
            }
        };
        let a = query("original");
        let b = query("modified");
        let (change, label) = if let (Some(x), Some(y)) = (a, b) {
            let v = delta(x, y);
            (
                format!("{v:+.2}%"),
                if v < 0. {
                    "regression"
                } else if v > 0. {
                    "gain"
                } else {
                    "tie"
                },
            )
        } else {
            (
                "—".into(),
                if valid && matches!(p.benchmark.as_str(), "cts" | "willems-headless") {
                    "passed"
                } else {
                    "unscored"
                },
            )
        };
        out += &format!(
            "| {} ({}) | {} {} | {} · {} · {} → {} | {} | {} | {} | {} | {} | {} |\n",
            esc(&p.gpu),
            esc(&p.host),
            esc(&r.system),
            esc(&r.route),
            esc(&p.benchmark),
            esc(&p.case),
            esc(&p.original.label),
            esc(&p.modified.label),
            esc(&p.tier),
            esc(units),
            score(a),
            score(b),
            change,
            label
        );
        notes += &format!(
            "\n## {} · {}\n\n{} → {}. {} at {}.\n\n",
            esc(&p.gpu),
            esc(&p.case),
            esc(&p.original.label),
            esc(&p.modified.label),
            esc(&p.quality),
            esc(&p.resolution)
        );
        for arm in ["original", "modified"] {
            let rows = all.iter().filter(|a| a.arm == arm).collect::<Vec<_>>();
            let counts = ["passed", "failed", "unsupported", "skipped", "crashed"]
                .map(|s| format!("{} {}", rows.iter().filter(|a| a.status == s).count(), s));
            let samples = || rows.iter().flat_map(|a| a.samples.iter());
            notes += &format!(
                "* {arm} — {}. {:.2} s of process wall time, including startup and validation.\n",
                counts.join(", "),
                rows.iter().map(|a| a.wall_s).sum::<f64>()
            );
            notes+=&format!("  * Sample maxima were {} °C, {} MiB RSS, {} CPU %, {} GPU % and {} W. A dash indicates missing telemetry.\n",maximum(samples().filter_map(|s|s.temp_c)),maximum(samples().filter_map(|s|s.rss_kib.map(|n|n as f64/1024.))),maximum(samples().filter_map(|s|s.cpu_pct)),maximum(samples().filter_map(|s|s.gpu_pct)),maximum(samples().filter_map(|s|s.watts)));
            for a in rows {
                if !a.detail.is_empty() {
                    notes += &format!("  * {} · {}\n", a.run, esc(&a.detail))
                }
                if let Some(f) = &a.frames {
                    notes += &format!(
                        "  * {} frames, {:.3} ms mean, {:.3} ms p99, {} FPS 1% low\n",
                        f.count,
                        f.avg_ms,
                        f.p99_ms,
                        score(f.low1_fps)
                    )
                }
            }
        }
        if all.windows(2).any(|w| w[0].image != w[1].image) {
            notes += "\nImage hash mismatch. Comparison withheld.\n"
        }
        if p.benchmark == "vkpeak-bounded" {
            notes+="\nFixed work with upstream shaders. The score is the median of per-process peaks. This diagnostic excludes rendering, frame rate, image quality and full vkpeak qualification.\n"
        }
        notes += &format!(
            "\nDriver hashes `{}` → `{}`. Loader `{}`. Client `{}`.\n",
            p.original.library.sha256,
            p.modified.library.sha256,
            p.loader.sha256,
            p.executable.sha256
        );
    }
    out + &notes
}
#[test]
fn math() {
    assert_eq!(median(vec![1., 4., 2., 3.]), Some(2.5));
    assert_eq!(median(vec![0.]), None);
    assert!((delta(20., 19.) + 5.).abs() < 1e-6);
}
