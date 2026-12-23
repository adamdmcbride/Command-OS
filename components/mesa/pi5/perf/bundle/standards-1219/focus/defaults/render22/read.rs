// SPDX-License-Identifier: MIT
// Reuse the reset receipt parser from voteguard-1216/receipt.rs.
// The observed DRM client ID and monotonic bounds come from outside the test.
use std::{env, fs, io::Read};
fn decimal(s: &str) -> Option<u64> {
    if s.is_empty() || s.starts_with('0') || !s.as_bytes().iter().all(|b| b.is_ascii_digit()) {
        return None;
    }
    s.parse().ok()
}
const DRAWS: usize = 121;
struct Bounds {
    per_draw: [u64; DRAWS],
    elapsed: u64,
}
fn rows(err: &str, id: u64, lo: u64, hi: u64) -> Option<Bounds> {
    let n = DRAWS;
    let mut per_draw = [0; DRAWS];
    if id == 0 || lo == 0 || hi <= lo || err.len() > 49152 || !err.ends_with('\n') {
        return None;
    }
    let mut it = err.split_terminator('\n');
    let mut last = lo;
    for k in 0..=3 * n {
        let draw = if k == 3 * n { n } else { k / 3 + 1 };
        let phase = if k == 3 * n {
            "final_finish"
        } else {
            ["before", "finished", "readback"][k % 3]
        };
        let prefix = format!(
            "RESET_CHECK stamp={draw} phase={phase} id={id} global=0 client=0 global2=0 mono_us="
        );
        let Some((a, b)) = it
            .next()
            .and_then(|l| l.strip_prefix(&prefix))
            .and_then(|s| s.strip_suffix(" ok=1"))
            .and_then(|s| s.split_once(','))
        else {
            return None;
        };
        let (Some(start), Some(end)) = (decimal(a), decimal(b)) else {
            return None;
        };
        if start < last || end < start || end > hi {
            return None;
        }
        // Reset and steady_clock both use CLOCK_MONOTONIC on the Linux target.
        // Checkpoints are truncated to microseconds. The wall and render
        // snapshots lie between the end of "before" and start of "finished".
        if k % 3 == 1 {
            per_draw[k / 3] = (start - last).checked_mul(1000)?.checked_add(999)?;
        }
        last = end;
    }
    if it.next().is_some() {
        return None;
    }
    Some(Bounds {
        per_draw,
        elapsed: (hi - lo).checked_mul(1000)?.checked_add(999)?,
    })
}

#[cfg(live_w)]
const MODES: [&str; 6] = ["full", "mulw", "unit", "nonorm", "rawmul", "flat"];
#[cfg(not(live_w))]
const MODES: [&str; 6] = ["full", "nodiv", "unit", "nonorm", "both", "flat"];
type Times = [[u64; 12]; 6];
fn parse(text: &str, dev: Option<(u64, u64, &str, &Bounds)>) -> [Times; 2] {
    assert!(text.len() < 32768 && text.ends_with('\n') && !text.contains('\r'));
    let mut lines = text.lines();
    if let Some((id, _, version, _)) = dev {
        assert!(version.starts_with("OpenGL ES 3.") && version.contains(" Mesa "));
        assert_eq!(lines.next().unwrap(), format!("V3D client={id}"));
        assert_eq!(
            lines.next().unwrap(),
            format!("RENDERER V3D 7.1.10.2 / {version}")
        );
    } else {
        let s = lines.next().unwrap();
        assert!(s.starts_with("RENDERER ANGLE (") && s.contains("SwiftShader"));
    }
    if cfg!(live_w) {
        assert_eq!(lines.next(), Some("LIVE_W"));
    }
    assert_eq!(lines.next(), Some("READY"));
    let mut hash = [0u64; 6];
    let mut values = [[[0u64; 12]; 6]; 2];
    let mut total = 0u64;
    let mut wall_total = 0u64;
    for i in 1..=DRAWS {
        let k = if i == 1 { 0 } else { i - 2 };
        let round = k / 6;
        let pos = k % 6;
        let mode = match (round % 12 >= 6, cfg!(live_w)) {
            (false, _) => (round + pos) % 6,
            (true, true) => 5 - (round + pos) % 6,
            (true, false) => (round + 5 - pos) % 6,
        };
        let read = usize::from(i <= 7 || i > 115);
        let row = lines.next().unwrap();
        let s = row.strip_prefix(&format!("DRAW {i} hash=")).unwrap();
        let (h, t) = s
            .split_once(&format!(" mode={} complete={read} wall=", MODES[mode]))
            .unwrap();
        let key = u64::from_str_radix(h, 16).unwrap();
        assert!(key != 0 && h == format!("{key:016x}"));
        if hash[mode] == 0 {
            hash[mode] = key;
        }
        assert_eq!(hash[mode], key);
        let (w, r) = t.split_once(" render=").unwrap();
        let wall = decimal(w).unwrap();
        let gpu = if dev.is_some() {
            decimal(r).unwrap()
        } else {
            assert_eq!(r, "0");
            0
        };
        assert!(wall < 40_000_000_000 && gpu < 40_000_000_000);
        if let Some((_, _, _, bounds)) = dev {
            let limit = bounds.per_draw[i - 1];
            assert!(
                wall <= limit && gpu <= limit,
                "draw {i} outside its checkpoints"
            );
        }
        wall_total += wall;
        total += gpu;
        // Drop the first draw, seven warm-up rounds, and the final
        // bulk readback round. All 72 included draws read a single pixel.
        if (7..19).contains(&round) {
            assert_eq!(read, 0);
            assert_eq!(values[0][mode][round - 7], 0);
            values[0][mode][round - 7] = wall;
            values[1][mode][round - 7] = gpu;
        }
    }
    assert!(hash[0] == hash[1] && hash[0] == hash[2] && hash[3] == hash[4]);
    assert!(hash[0] != hash[3] && hash[0] != hash[5] && hash[3] != hash[5]);
    assert_eq!(lines.next(), Some("OFFSCREEN_PASS 121"));
    assert_eq!(lines.next(), None);
    if let Some((_, delta, _, bounds)) = dev {
        assert!(wall_total <= bounds.elapsed && delta <= bounds.elapsed);
        assert!(total > 0 && total <= delta);
    }
    values
}
fn mid(mut a: [i64; 12]) -> f64 {
    a.sort_unstable();
    (a[5] + a[6]) as f64 / 2.
}
fn interaction(times: &Times) -> f64 {
    mid(std::array::from_fn(|i| {
        (times[0][i] as i64 - times[1][i] as i64) - (times[3][i] as i64 - times[4][i] as i64)
    }))
}
fn main() {
    let a: Vec<_> = env::args().collect();
    let mut raw = String::new();
    std::io::stdin()
        .take(32769)
        .read_to_string(&mut raw)
        .unwrap();
    if a.len() == 2 && a[1] == "software" {
        parse(&raw, None);
        println!("SOFTWARE_ONLY 121");
        return;
    }
    assert!(
        a.len() == 8 && a[1] == "hardware",
        "hardware STDERR ID LO_US HI_US RENDER_DELTA_NS VERSION <STDOUT"
    );
    let id = decimal(&a[3]).unwrap();
    let lo = decimal(&a[4]).unwrap();
    let hi = decimal(&a[5]).unwrap();
    let delta = decimal(&a[6]).unwrap();
    let mut checks = String::new();
    fs::File::open(&a[2])
        .unwrap()
        .take(49153)
        .read_to_string(&mut checks)
        .unwrap();
    let limits = rows(&checks, id, lo, hi).expect("invalid reset stream");
    let values = parse(&raw, Some((id, delta, &a[7], &limits)));
    for (times, clock) in values.iter().zip(["wall", "render"]) {
        for (mode, v) in MODES.iter().zip(times) {
            println!("{clock} {mode} median_ns={}", mid(v.map(|x| x as i64)));
        }
        for (left, right) in [(0, 1), (0, 2), (0, 3), (3, 4), (0, 5)] {
            let differences =
                std::array::from_fn(|i| times[left][i] as i64 - times[right][i] as i64);
            println!(
                "{clock} {}-{} median_paired_ns={}",
                MODES[left],
                MODES[right],
                mid(differences)
            );
        }
        println!("{clock} division_interaction_ns={}", interaction(times));
    }
    if cfg!(live_w) {
        println!("PROTOCOL LIVE_W");
    }
    println!("VALIDATED draws=121 reset=364 rounds=12");
}
#[cfg(test)]
mod tests {
    #[cfg(live_w)]
    const FIXTURE: &str = include_str!("livew/software.txt");
    #[cfg(not(live_w))]
    const FIXTURE: &str = include_str!("software.txt");
    use super::*;
    #[test]
    fn guarded() {
        let raw = FIXTURE;
        let ver = "OpenGL ES 3.2 Mesa fixture";
        let test = format!(
            "V3D client=7\nRENDERER V3D 7.1.10.2 / {ver}\n{}",
            raw.split_once('\n').unwrap().1
        )
        .replace(" render=0", " render=8");
        let limits = Bounds {
            per_draw: [1000; DRAWS],
            elapsed: 200000,
        };
        let good = Some((7, 968, ver, &limits));
        assert_eq!(parse(&test, good)[1], [[8; 12]; 6]);
        let too_much = Some((7, 200001, ver, &limits));
        assert!(std::panic::catch_unwind(|| parse(&test, too_much)).is_err());
        let gpu_over = test.replacen("render=8", "render=1001", 1);
        assert!(
            std::panic::catch_unwind(|| parse(&gpu_over, Some((7, 2000, ver, &limits)))).is_err()
        );
        for pair in [
            ("DRAW 32 ", "DRAW 12 "),
            ("complete=1", "complete=0"),
            ("mode=unit", "mode=flat"),
            ("render=8", "render=0"),
            ("render=8", "render=9"),
            ("client=7", "client=3"),
            ("READY", ""),
            ("wall=1 ", "wall=1001 "),
            ("V3D 7.1", "V3D 4.2"),
            ("hash=f", "hash=1"),
            ("121\n", "122\n"),
        ] {
            let mutant = test.replacen(pair.0, pair.1, 1);
            assert_ne!(mutant, test);
            assert!(std::panic::catch_unwind(|| parse(&mutant, good)).is_err());
        }
    }
    #[test]
    fn checkpoints() {
        let mut text = String::new();
        for i in 0..364 {
            let draw = std::cmp::min(121, i / 3 + 1);
            let phase = if i == 363 {
                "final_finish"
            } else {
                ["before", "finished", "readback"][i % 3]
            };
            text+=&format!("RESET_CHECK stamp={draw} phase={phase} id=7 global=0 client=0 global2=0 mono_us={},{} ok=1\n",i*2+1,i*2+2);
        }
        let limits = rows(&text, 7, 1, 800).unwrap();
        assert_eq!(limits.per_draw, [1999; DRAWS]);
        assert!(rows(&text.replacen("global2=0", "global2=1", 1), 7, 1, 800).is_none());
        assert!(rows(&text, 8, 1, 800).is_none());
        assert!(rows(&text, 7, 1, 700).is_none());
        assert!(rows(&text, 7, 1, u64::MAX).is_none());
        assert!(rows(&text.replacen("3,4", "1,4", 1), 7, 1, 800).is_none());
    }
    #[test]
    fn refuse_wrong_protocol() {
        let other = if cfg!(live_w) {
            FIXTURE.replacen("LIVE_W\n", "", 1)
        } else {
            FIXTURE.replacen("READY", "LIVE_W\nREADY", 1)
        };
        assert!(std::panic::catch_unwind(|| parse(&other, None)).is_err());
    }
    #[test]
    fn balanced_window() {
        let raw: String = FIXTURE
            .lines()
            .enumerate()
            .map(|(i, row)| format!("{}\n", row.replace("wall=1 ", &format!("wall={i} "))))
            .collect();
        let times = &parse(&raw, None)[0];
        let start = 45 + u64::from(cfg!(live_w));
        for arm in times {
            let mut counts = [0; 6];
            for (round, &t) in arm.iter().enumerate() {
                // Draws 44 to 115 inclusive, offset by the optional LIVE_W marker.
                assert_eq!((t - start) / 6, round as u64);
                counts[((t - start) % 6) as usize] += 1;
            }
            assert_eq!(counts, [2; 6]);
            for other in times {
                if other != arm {
                    assert_eq!(arm.iter().zip(other).filter(|(l, r)| l < r).count(), 6);
                }
            }
        }
        let mut fixture = [[1; 12]; 6];
        fixture[0] = [20; 12];
        fixture[1] = [8; 12];
        fixture[3] = [17; 12];
        fixture[4] = [9; 12];
        fixture[0][7] = 1000;
        assert_eq!(interaction(&fixture), 4.);
        fixture.swap(0, 3);
        fixture.swap(1, 4);
        assert_eq!(interaction(&fixture), -4.);
    }
}
