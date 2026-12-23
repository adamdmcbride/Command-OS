// SPDX-License-Identifier: MIT
//! Sampled engine occupancy. Samples do not carry scene boundaries.
use std::{collections::BTreeMap, env, fs, path::Path};

#[derive(Default)]
struct Sample {
    time: u64,
    tick: u32,
    pids: [u32; 4],
    render: BTreeMap<(usize, u32), u64>,
    global: Option<u64>,
}
fn parse(text: &str) -> Option<Vec<Sample>> {
    let mut out = Vec::new();
    for line in text.lines() {
        let mut parts = line.split_ascii_whitespace();
        let tag = parts.next().unwrap_or("");
        if !matches!(tag, "SAMPLE" | "TOTAL" | "ACTIVITY") {
            continue;
        }
        let tick = parts.next()?.parse().ok()?;
        if tag == "SAMPLE" {
            let (s, f) = parts.next()?.split_once('.')?;
            if f.len() != 2
                || !f.bytes().all(|x| x.is_ascii_digit())
                || tick != 4 + 16 * out.len() as u32
            {
                return None;
            }
            let time = format!("{s}{f}").parse().ok()?;
            let mut pids = [0; 4];
            for pid in &mut pids {
                *pid = parts.next()?.parse().ok()?;
            }
            for i in 0..4 {
                if pids[i] == 0 || pids[..i].contains(&pids[i]) {
                    return None;
                }
            }
            out.push(Sample {
                tick,
                time,
                pids,
                ..Default::default()
            });
        } else {
            let row = out.last_mut()?;
            if row.tick != tick {
                return None;
            }
            if tag == "TOTAL" {
                if parts.next()? != "render" {
                    continue;
                }
                let _jobs: u64 = parts.next()?.parse().ok()?;
                if row.global.replace(parts.next()?.parse().ok()?).is_some() {
                    return None;
                }
            } else {
                let p: u32 = parts.next()?.parse().ok()?;
                let j = row.pids.iter().position(|x| *x == p)?;
                if parts.next()? != "v3d" {
                    return None;
                }
                let id: u32 = parts.next()?.parse().ok()?;
                if parts.next()? != "drm-engine-render:" {
                    continue;
                }
                if id == 0 || row.render.keys().any(|(_, x)| *x == id) {
                    return None;
                }
                row.render.insert((j, id), parts.next()?.parse().ok()?);
            }
        }
        if parts.next().is_some() {
            return None;
        }
    }
    Some(out)
}
fn intervals(v: &[Sample]) -> Option<Vec<[f64; 6]>> {
    let mut output = vec![];
    for w in v.windows(2) {
        let a = &w[0];
        let b = &w[1];
        if a.time >= b.time || a.pids != b.pids || a.render.keys().ne(b.render.keys()) {
            return None;
        }
        let dt = (b.time - a.time) as f64 / 100.;
        let mut values = [0.; 6];
        values[0] = dt;
        let mut seen = [false; 4];
        for (k, n) in &b.render {
            seen[k.0] = true;
            values[k.0 + 1] += n.checked_sub(a.render[k])? as f64 / (dt * 1e6);
        }
        values[5] = b.global?.checked_sub(a.global?)? as f64 / (dt * 1e6);
        if seen.contains(&false) || values[5] > 1050. || values[1..5].iter().any(|n| *n > 1050.) {
            return None;
        }
        output.push(values);
    }
    Some(output)
}
fn main() {
    let root = env::args().nth(1).unwrap();
    println!("run\tfrom_tick\tto_tick\tseconds\tclient_ms_s\tgamescope_ms_s\txwayland_ms_s\tkwin_ms_s\tglobal_ms_s");
    let (prefix, arms) = match env::args().skip(2).collect::<Vec<_>>().as_slice() {
        [] => ("afesr22", &["a", "b", "c"][..]),
        [mode] if mode == "paired" => ("afesr23", &["c", "d"][..]),
        _ => panic!("expected operator root and optional paired"),
    };
    for arm in arms {
        for n in 1..=3 {
            let name = format!("{prefix}{arm}{n}");
            let text = fs::read_to_string(Path::new(&root).join(&name).join("log/out")).unwrap();
            assert!(text.ends_with("LOCKS_CLOSED acquired=1 result=0\n"));
            let samples = parse(&text).expect("bad sample");
            assert_eq!(samples.len(), 12);
            for (j, row) in intervals(&samples)
                .expect("unstable counters")
                .iter()
                .enumerate()
            {
                print!("{name}\t{}\t{}", samples[j].tick, samples[j + 1].tick);
                for x in row {
                    print!("\t{x:.3}");
                }
                println!();
            }
        }
    }
}
#[test]
fn rejects_bad() {
    let first="SAMPLE 4 100.00 11 22 33 44\nACTIVITY 4 11 v3d 15 drm-engine-render: 10\nTOTAL 4 render 1 100\n";
    assert!(parse(first).is_some());
    for bad in [
        first.replace(" 11 22", " 11 11"),
        first.replace("TOTAL 4", "TOTAL 5"),
        first.to_string() + "ACTIVITY 4 22 v3d 15 drm-engine-render: 10\n",
        first.to_string() + "TOTAL 4 render 1 100\n",
    ] {
        assert!(parse(&bad).is_none());
    }
    let mut v = parse(&format!(
        "{}{}",
        first,
        first.replace(" 4 ", " 20 ").replace("100.00", "104.00")
    ))
    .unwrap();
    assert!(intervals(&v).is_none());
    for s in &mut v {
        for i in 1..4 {
            s.render.insert((i, i as u32), 10);
        }
    }
    assert!(intervals(&v).is_some());
    v[1].render.insert((3, 3), 9);
    assert!(intervals(&v).is_none());
}
