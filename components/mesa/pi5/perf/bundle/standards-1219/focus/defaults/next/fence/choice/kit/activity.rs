// SPDX-License-Identifier: MIT
// Measure simultaneous endpoint intervals only. Never charge the remainder
// to a particular process and never sum different engines as wall time.
use std::{collections::BTreeMap, env, fs};
type Samples = BTreeMap<u64, BTreeMap<(u64, u64), u64>>;
fn parse(src: &str, engine: &str) -> Samples {
    let mut samples = Samples::new();
    let mut last = BTreeMap::new();
    let field = format!("drm-engine-{engine}:");
    for line in src.lines() {
        let parts: Vec<_> = line.split_whitespace().collect();
        let num = |s: &str| s.parse::<u64>().unwrap();
        let (tick, key, value) = match &parts[..] {
            ["ACTIVITY", tick, pid, "v3d", client, metric, value] if *metric == field => {
                let key = (num(pid), num(client));
                assert!(key.0 != 0 && key.1 != 0);
                (num(tick), key, num(value))
            }
            ["TOTAL", tick, metric, _, value] if *metric == engine => {
                (num(tick), (0, 0), num(value))
            }
            ["ACTIVITY", _, _, "v3d", _, _, _] | ["TOTAL", _, _, _, _] => continue,
            ["ACTIVITY" | "TOTAL", ..] => panic!("incomplete record"),
            _ => continue,
        };
        if let Some((t, v)) = last.insert(key, (tick, value)) {
            assert!(t < tick && v <= value);
        }
        assert!(samples
            .entry(tick)
            .or_default()
            .insert(key, value)
            .is_none());
    }
    samples
}
fn main() {
    let args: Vec<_> = env::args().collect();
    assert_eq!(
        args.len(),
        4,
        "usage: activity log/out first_tick last_tick"
    );
    let input = fs::read_to_string(&args[1]).unwrap();
    let begin: u64 = args[2].parse().unwrap();
    let end: u64 = args[3].parse().unwrap();
    assert!(end > begin);
    for engine in ["tfu", "render"] {
        let data = parse(&input, engine);
        let a = &data[&begin];
        let b = &data[&end];
        assert!(
            a.len() > 1 && a.keys().eq(b.keys()),
            "different endpoint populations"
        );
        let total = b[&(0, 0)] - a[&(0, 0)];
        let mut seen = BTreeMap::new();
        for (&(pid, id), &v) in a {
            if id == 0 {
                continue;
            }
            let delta = b[&(pid, id)] - v;
            if let Some(old) = seen.insert(id, delta) {
                assert_eq!(old, delta, "diverging client aliases");
                continue;
            }
            if delta != 0 {
                println!("{engine} pid={pid} client={id} ns={delta}");
            }
        }
        let sampled: u128 = seen.values().map(|&x| x as u128).sum();
        println!("{engine} ticks={begin}..{end} clients={} global_ns={total} sampled_ns={sampled} difference_ns={}",seen.len(),i128::from(total)-i128::try_from(sampled).unwrap());
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    const PLAYER: &str = "ACTIVITY 4 38876 v3d 194 drm-engine-tfu: 7\n";
    #[test]
    fn unrelated_engine_and_client() {
        let sample =
            format!("{PLAYER}ACTIVITY 4 719 v3d 3 drm-engine-render: 1\nTOTAL 4 tfu 4 22\n");
        let s = parse(&sample, "tfu");
        assert_eq!(s[&4].len(), 2);
        assert_eq!(s[&4][&(38876, 194)], 7);
        assert_eq!(s[&4][&(0, 0)], 22);
    }
    #[test]
    #[should_panic]
    fn duplicated() {
        parse(&PLAYER.repeat(2), "tfu");
    }
    #[test]
    #[should_panic]
    fn counter_decrease() {
        parse(
            &format!("{PLAYER}ACTIVITY 20 38876 v3d 194 drm-engine-tfu: 6"),
            "tfu",
        );
    }
    #[test]
    #[should_panic]
    fn truncated() {
        parse("TOTAL 20 tfu 4", "tfu");
    }
}
