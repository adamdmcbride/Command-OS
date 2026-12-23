// SPDX-License-Identifier: MIT
//! Read after lift/compare.rs paired and the operator's receipt checks.
//! Report glmark2 scene means in microseconds. No extrapolated score.
use std::{env, fs, path::Path};
fn time(line: &str, scene: &str) -> Option<u32> {
    let mut opts = scene.split(':');
    let name = opts.next()?;
    let mut args = opts.collect::<Vec<_>>();
    args.sort_unstable();
    let s = line
        .strip_prefix(&format!("[{name}] {}: FPS: ", args.join(":")))?
        .strip_suffix(" ms")?;
    let (frames, duration) = s.split_once(" FrameTime: ")?;
    let fps = frames.parse::<u64>().ok()?;
    let (ms, frac) = duration.split_once('.')?;
    if frac.len() != 3 || !frac.bytes().all(|c| c.is_ascii_digit()) || fps == 0 || fps > 10000 {
        return None;
    }
    let us = ms
        .parse::<u32>()
        .ok()?
        .checked_mul(1000)?
        .checked_add(frac.parse().ok()?)?;
    // FPS and mean time can be rounded independently to whole units.
    if us == 0
        || fps.saturating_sub(1) * u64::from(us - 1) > 1_000_000
        || (fps + 1) * (u64::from(us) + 1) < 1_000_000
    {
        return None;
    }
    Some(us)
}
fn load(dir: &Path, prefix: &str, filename: &str, scenes: &[&str]) -> Vec<[u32; 3]> {
    let mut rows = vec![[0; 3]; scenes.len()];
    for j in 0..3 {
        let log =
            fs::read_to_string(dir.join(format!("{prefix}{}", j + 1)).join(filename)).unwrap();
        let mut lines = log.lines().filter(|s| s.contains("FrameTime:"));
        for (row, scene) in rows.iter_mut().zip(scenes) {
            row[j] = time(lines.next().unwrap(), scene).expect("wrong scene, settings or duration");
        }
        assert!(lines.next().is_none());
    }
    for r in &mut rows {
        r.sort_unstable();
    }
    rows
}
fn main() {
    let args = env::args().collect::<Vec<_>>();
    assert_eq!(args.len(), 2);
    let dir = Path::new(&args[1]);
    let scenes = include_str!("../es.argv")
        .lines()
        .filter(|s| s.ends_with(":duration=5"))
        .collect::<Vec<_>>();
    assert_eq!(scenes.len(), 11);
    let a = load(dir, "afesstock0", "stock.log", &scenes);
    let b = load(dir, "afesr23d", "command.log", &scenes);
    println!("scene\tstock_us\td_us\tdelta_us\tmin_delta_us\tmax_delta_us");
    for ((scene, a), b) in scenes.iter().zip(a).zip(b) {
        let delta = |x: usize, y: usize| i64::from(b[x]) - i64::from(a[y]);
        println!(
            "{}\t{}\t{}\t{}\t{}\t{}",
            scene.trim_end_matches(":duration=5"),
            a[1],
            b[1],
            delta(1, 1),
            delta(0, 2),
            delta(2, 0)
        );
    }
}
#[test]
fn validation() {
    let row = "[texture] duration=5: FPS: 636 FrameTime: 1.573 ms";
    let read = |s: &str| time(s, "texture:duration=5");
    assert_eq!(read(row), Some(1573));
    for (a, b) in [
        ("texture", "ideas"),
        ("5:", "4:"),
        ("636", "750"),
        (".573", ".57"),
        (" ms", " us"),
    ] {
        assert_eq!(read(&row.replace(a, b)), None);
    }
}
