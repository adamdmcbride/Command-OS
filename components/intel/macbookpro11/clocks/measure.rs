use std::{env, fs};
fn main() {
    println!(
        "file,frames,skips,fps,ms_p99,W,C_mean,C_min,C_max,fan_mean,GT_avgMHz,cap_minW,cap_maxW"
    );
    for path in env::args().skip(1) {
        let raw = fs::read_to_string(&path).unwrap();
        let mut frames = vec![];
        let mut skips = 0;
        let mut samples = vec![];
        for line in raw.lines() {
            let a = line.split_whitespace().collect::<Vec<_>>();
            match a.first() {
                Some(&"f") => {
                    if a[3] == "2" {
                        skips += 1
                    } else {
                        frames.push(a[2].parse::<u64>().unwrap())
                    }
                }
                Some(&"s") => samples.push(
                    a[1..]
                        .iter()
                        .map(|x| x.parse::<f64>().unwrap())
                        .collect::<Vec<_>>(),
                ),
                _ => {}
            }
        }
        let mut intervals: Vec<_> = frames.windows(2).map(|p| p[1] - p[0]).collect();
        assert!(frames.len() > 2 && samples.len() > 2);
        intervals.sort_unstable();
        let fps = intervals.len() as f64 * 1e6 / (*frames.last().unwrap() - frames[0]) as f64;
        let p99 = intervals[(intervals.len() * 99).div_ceil(100) - 1] as f64 * 0.001;
        let last = samples.last().unwrap();
        let delta = |i: usize| last[i] - samples[0][i];
        let mean = |i: usize| samples.iter().map(|x| x[i]).sum::<f64>() / samples.len() as f64;
        let min = |i: usize| samples.iter().map(|x| x[i]).reduce(f64::min).unwrap();
        let max = |i: usize| samples.iter().map(|x| x[i]).reduce(f64::max).unwrap();
        let watts = delta(8).rem_euclid(262143328850.) / delta(1) * 1e-6;
        println!(
            "{path},{},{skips},{fps:.2},{p99:.2},{watts:.2},{:.1},{},{},{:.0},{:.0},{},{}",
            frames.len(),
            mean(2) / 1000.,
            min(2) / 1000.,
            max(2) / 1000.,
            mean(3),
            mean(4),
            min(0) * 1e-6,
            max(0) * 1e-6
        );
    }
}
