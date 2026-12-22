use super::{digest, file, host, plan, require, sha::sha256, text, uint, Path, Plan, Result};
use std::str::Lines;

pub const HEADER: &str = concat!(
    "mode\tpresents\twindow_s\tHz\tframe_p50_ms\tframe_p95_ms\tframe_p99_ms\tframe_max_ms\t",
    "inputs\tphoton_p50_ms\tphoton_p95_ms\tphoton_p99_ms\trgb_MAE\tpixels_delta_gt8_pct\t",
    "host_samples\tcpu_busy_pct\tavailable_min_KiB\tcma_min_KiB\tcma_fail_delta\ttemp_peak_C\t",
    "cpu_kHz_mean\tgpu_Hz_mean\tv3d_render_pct\tgpu_busy_pct_mean\n"
);

pub struct Readout {
    pub mode: String,
    pub digest: String,
    pub row: String,
    plan: Vec<u8>,
    host: String,
    sources: Vec<String>,
    terminal: String,
    boot: String,
    start: u64,
    end: u64,
}
fn fields<'a>(lines: &mut Lines<'a>, tag: &str, count: usize) -> Result<Vec<&'a str>> {
    let values = lines
        .next()
        .ok_or_else(|| format!("missing {tag}"))?
        .split('\t')
        .collect::<Vec<_>>();
    require(
        values.len() == count && values[0] == tag,
        &format!("expected {tag} with {count} fields"),
    )?;
    Ok(values)
}

// Nearest rank for tail percentiles, conventional median for even counts.
pub(crate) fn times(v: &mut [u64]) -> String {
    v.sort_unstable();
    let n = v.len();
    let p50 = (v[(n - 1) / 2] as f64 + v[n / 2] as f64) / 2e6;
    let p = |pct| v[(n * pct - 1) / 100] as f64 / 1e6;
    format!("{p50:.6}\t{:.6}\t{:.6}", p(95usize), p(99usize))
}

struct Observations {
    start: u64,
    end: u64,
    sources: Vec<String>,
    terminal: String,
    image: String,
    row: String,
}
fn measured(raw: &str, mode: &str, seal: &str, p: &Plan) -> Result<Observations> {
    let mut lines = raw.lines();
    let h = fields(&mut lines, "measured-v1", 4)?;
    require(
        h[1] == mode && h[2] == seal,
        "wrong session or host binding",
    )?;
    let count = uint(h[3])?;
    require(
        (101..=4_000_000).contains(&count),
        "need 101..4000000 real presentations",
    )?;
    let src = fields(&mut lines, "sources", 6)?;
    let sources = src[1..].iter().map(|s| s.to_string()).collect::<Vec<_>>();
    require(
        sources.iter().all(|s| digest(s))
            && sources
                .iter()
                .collect::<std::collections::BTreeSet<_>>()
                .len()
                == 5,
        "invalid or duplicated provenance digest",
    )?;
    let mut first = 0;
    let mut last = 0;
    let mut frames = Vec::new();
    for id in 1..=count {
        let r = fields(&mut lines, "present", 3)?;
        let t = uint(r[2])?;
        require(
            uint(r[1])? == id && t > last,
            "presentation gap, repeat or time reversal",
        )?;
        if id == 1 {
            first = t;
        } else {
            frames.push(t - last);
        }
        last = t;
    }
    let inputs = uint(p["input_count"])?;
    let (mut previous_input, mut previous_photon) = (0, 0);
    let mut delays = Vec::new();
    for id in 1..=inputs {
        let r = fields(&mut lines, "photon", 4)?;
        let input = uint(r[2])?;
        let photon = uint(r[3])?;
        require(
            uint(r[1])? == id
                && input > previous_input
                && photon > previous_photon
                && first <= input
                && input < photon
                && photon <= last,
            "missing, unordered or unpaired photon event",
        )?;
        delays.push(photon - input);
        previous_input = input;
        previous_photon = photon;
    }
    let shot = fields(&mut lines, "image", 4)?;
    require(
        shot[1] == p["checkpoint"] && (first..=last).contains(&uint(shot[2])?) && digest(shot[3]),
        "checkpoint or capture mismatch",
    )?;
    let end = fields(&mut lines, "finished", 4)?;
    require(
        digest(end[1]) && end[2..] == ["0", "restored"] && lines.next().is_none(),
        "incomplete replay, failed exit, missing restoration or extra data",
    )?;
    let seconds = (last - first) as f64 / 1e9;
    let hz = frames.len() as f64 / seconds;
    let frame_stats = times(&mut frames);
    let max_ms = *frames.last().unwrap() as f64 / 1e6;
    let row = format!(
        "{count}\t{seconds:.6}\t{hz:.4}\t{frame_stats}\t{max_ms:.6}\t{inputs}\t{}",
        times(&mut delays)
    );
    Ok(Observations {
        start: first,
        end: last,
        sources,
        terminal: end[1].into(),
        image: shot[3].into(),
        row,
    })
}

struct Sample {
    t: u64,
    busy: u64,
    total: u64,
    memory: u64,
    avail: u64,
    cma: u64,
    free: u64,
    fail: u64,
    temp: i32,
    cpu: Option<u64>,
    gpu: Option<u64>,
    stamp: Option<u64>,
    active: Option<u64>,
    load: Option<u64>,
}
fn maybe(s: &str) -> Result<Option<u64>> {
    if s == "NA" {
        Ok(None)
    } else {
        Ok(Some(uint(s)?))
    }
}
fn sample(s: &str, sensor: &[&str]) -> Result<Sample> {
    let r = s.split('\t').collect::<Vec<_>>();
    require(r.len() == 14, "bad host sample width")?;
    let a = Sample {
        t: uint(r[0])?,
        busy: uint(r[1])?,
        total: uint(r[2])?,
        memory: uint(r[3])?,
        avail: uint(r[4])?,
        cma: uint(r[5])?,
        free: uint(r[6])?,
        fail: uint(r[7])?,
        temp: r[8].parse()?,
        cpu: maybe(r[9])?,
        gpu: maybe(r[10])?,
        stamp: maybe(r[11])?,
        active: maybe(r[12])?,
        load: maybe(r[13])?,
    };
    require(
        a.t > 0
            && a.busy <= a.total
            && a.memory > 0
            && a.avail <= a.memory
            && a.cma > 0
            && a.cma <= a.memory
            && a.free <= a.cma
            && (-40000..=150000).contains(&a.temp)
            && a.load.unwrap_or(0) <= 100,
        "implausible host sample",
    )?;
    let v3d = sensor[4].ends_with("/gpu_stats");
    let busy = sensor[4].ends_with("/gpu_busy_percent");
    require(
        (v3d || busy || sensor[4] == "NA")
            && a.stamp.is_some() == v3d
            && a.active.is_some() == v3d
            && a.load.is_some() == busy
            && a.cpu.is_some() == (sensor[2] != "NA")
            && a.gpu.is_some() == (sensor[3] != "NA"),
        "source or sensor coverage changed",
    )?;
    Ok(a)
}
fn valid_delta(a: u64, b: u64, c: u64, d: u64) -> bool {
    b > a && d >= c && d - c <= b - a
}
fn resources(
    lines: Lines<'_>,
    duration: u64,
    sensor: &str,
    start: u64,
    end: u64,
) -> Result<(String, String)> {
    let sources = sensor.split('\t').collect::<Vec<_>>();
    require(
        sources.len() == 5 && sources.iter().all(|s| !s.is_empty()),
        "missing kernel or sensor identity",
    )?;
    let rows = lines
        .map(|s| sample(s, &sources))
        .collect::<Result<Vec<_>>>()?;
    require(
        (10..=3600).contains(&duration) && rows.len() == duration as usize + 1,
        "partial host capture",
    )?;
    let first = &rows[0];
    require(
        start >= first.t && end <= rows.last().unwrap().t,
        "workload exceeds host capture",
    )?;
    for (i, w) in rows.windows(2).enumerate() {
        let (a, b) = (&w[0], &w[1]);
        require(
            b.t > a.t
                && (b.t - first.t).abs_diff((i + 1) as u64 * 1_000_000_000) <= 250_000_000
                && valid_delta(a.total, b.total, a.busy, b.busy)
                && a.memory == b.memory
                && a.cma == b.cma
                && b.fail >= a.fail,
            "host clock, memory or counter drift",
        )?;
        if let (Some(t), Some(u), Some(v), Some(x)) = (a.stamp, b.stamp, a.active, b.active) {
            require(valid_delta(t, u, v, x), "invalid V3D queue delta")?;
        }
    }
    let active = rows
        .iter()
        .filter(|r| (start..=end).contains(&r.t))
        .collect::<Vec<_>>();
    require(
        active.len() >= 5,
        "need at least five host samples during replay",
    )?;
    let a = active[0];
    let b = active.last().unwrap();
    let pct = |x: u64, y: u64| 100.0 * x as f64 / y as f64;
    let cpu = pct(b.busy - a.busy, b.total - a.total);
    let mean = |f: fn(&Sample) -> Option<u64>| {
        if f(a).is_none() {
            return "NA".to_owned();
        }
        format!(
            "{:.3}",
            active.iter().map(|s| f(s).unwrap() as f64).sum::<f64>() / active.len() as f64
        )
    };
    let render = match (a.stamp, b.stamp, a.active, b.active) {
        (Some(t), Some(u), Some(v), Some(x)) => format!("{:.3}", pct(x - v, u - t)),
        _ => "NA".into(),
    };
    let min_avail = active.iter().map(|r| r.avail).min().unwrap();
    let min_free = active.iter().map(|r| r.free).min().unwrap();
    let peak = active.iter().map(|r| r.temp).max().unwrap() as f64 / 1000.;
    // Include both edge intervals for failures, even if a failure just precedes the first in-window sample.
    let before = rows.iter().rfind(|r| r.t <= start).unwrap();
    let after = rows.iter().find(|r| r.t >= end).unwrap();
    let key = format!("{sensor}\t{}\t{}", a.memory, a.cma);
    let row = format!(
        "{}\t{cpu:.3}\t{min_avail}\t{min_free}\t{}\t{peak:.3}\t{}\t{}\t{render}\t{}",
        active.len(),
        after.fail - before.fail,
        mean(|s| s.cpu),
        mean(|s| s.gpu),
        mean(|s| s.load)
    );
    Ok((key, row))
}

fn image(dir: &Path, p: &Plan, expected: &str) -> Result<String> {
    let bytes = uint(p["width"])? * uint(p["height"])? * 3;
    let a = file(&dir.join("reference.rgb"), bytes)?;
    let b = file(&dir.join("capture.rgb"), bytes)?;
    require(
        a.len() as u64 == bytes
            && b.len() == a.len()
            && sha256(&[&a]) == p["reference"]
            && sha256(&[&b]) == expected,
        "wrong RGB size, reference or capture",
    )?;
    let mut error = 0_u64;
    let mut changed = 0_u64;
    for (x, y) in a.chunks_exact(3).zip(b.chunks_exact(3)) {
        let mut delta = 0;
        for i in 0..3 {
            let e = x[i].abs_diff(y[i]);
            error += u64::from(e);
            delta = delta.max(e);
        }
        changed += u64::from(delta > 8);
    }
    Ok(format!(
        "{:.6}\t{:.6}",
        error as f64 / bytes as f64,
        300. * changed as f64 / bytes as f64
    ))
}

pub fn read(dir: &Path) -> Result<Readout> {
    let config = file(&dir.join("plan.txt"), 16384)?;
    let p = plan(&config)?;
    let raw = file(&dir.join("host.tsv"), 2_000_000)?;
    let seal = sha256(&[&config, &raw]);
    require(
        file(&dir.join("complete.sha256"), 65)? == format!("{seal}\n").as_bytes(),
        "collector incomplete or host plan drift",
    )?;
    let mut lines = text(&raw)?.lines();
    let h = fields(&mut lines, "linux-v1", 5)?;
    let mode = h[1];
    host::check_mode(mode, h[4])?;
    require(
        h[2].len() == 36
            && h[2].bytes().enumerate().all(|(i, b)| {
                if [8, 13, 18, 23].contains(&i) {
                    b == b'-'
                } else {
                    b.is_ascii_hexdigit()
                }
            }),
        "invalid boot UUID",
    )?;
    let sensors = lines.next().ok_or("missing sensor row")?;
    require(lines.next() == Some(host::COLUMNS), "wrong host columns")?;
    let external = file(&dir.join("observed.tsv"), 160_000_000)?;
    let events = measured(text(&external)?, mode, &seal, &p)?;
    for (key, pin) in ["route", "frames", "events", "image", "exit"]
        .iter()
        .zip(&events.sources)
    {
        let proof = file(&dir.join(format!("{key}.proof")), 16 * 1024 * 1024)?;
        require(
            &sha256(&[&proof]) == pin,
            &format!("changed {key} provenance"),
        )?;
    }
    let (host, usage) = resources(lines, uint(h[3])?, sensors, events.start, events.end)?;
    let quality = image(dir, &p, &events.image)?;
    let row = format!("{mode}\t{}\t{quality}\t{usage}\n", events.row);
    Ok(Readout {
        mode: mode.into(),
        digest: sha256(&[seal.as_bytes(), &external]),
        row,
        plan: config,
        host,
        sources: events.sources,
        terminal: events.terminal,
        boot: h[2].into(),
        start: events.start,
        end: events.end,
    })
}

pub fn compare(args: &[String]) -> Result<String> {
    let mut runs = Vec::<Readout>::new();
    require(args.len() == 8, "need exactly four approved runs")?;
    for (mode, pair) in super::MODES.iter().zip(args.chunks_exact(2)) {
        let r = read(Path::new(&pair[0])).map_err(|e| format!("{mode}: {e}"))?;
        require(
            *mode == r.mode && r.digest == pair[1],
            "wrong mode, changed evidence or missing review pin",
        )?;
        for other in &runs {
            require(
                other.plan == r.plan && other.host == r.host && other.terminal == r.terminal,
                "unmatched plan, system or final replay state",
            )?;
            require(
                other.boot != r.boot || r.start > other.end || other.start > r.end,
                "overlapping trials on one boot",
            )?;
            require(
                !r.sources.iter().any(|s| other.sources.contains(s)),
                "reused run-specific provenance",
            )?;
        }
        runs.push(r);
    }
    let mut out = format!(
        "MATCHED_DESCRIPTIVE_ONLY\tplan_sha256={}\n",
        sha256(&[&runs[0].plan])
    );
    for r in &runs {
        out.push_str(&format!("reviewed\t{}\t{}\n", r.mode, r.digest));
    }
    out.push_str(HEADER);
    for r in runs {
        out.push_str(&r.row);
    }
    Ok(out)
}
