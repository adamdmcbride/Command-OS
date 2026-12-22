use std::fs;
#[allow(dead_code)]
mod check {
    include!("audit.rs");
    pub fn grouped(n: i32) -> BTreeMap<String, String> {
        let mut cases = BTreeMap::new();
        for group in 0..8 {
            let file = format!("r20/small{n}/set{group:02}");
            let log = super::read(&format!("{file}.load"));
            assert!(log.contains(&format!(
                "calling init: {}/pack{n}.so",
                std::env::var("HSW_PROBE_DIR")
                    .expect("set HSW_PROBE_DIR to the recorded library directory")
            )));
            assert!(log.contains("stopped=0 status=0"));
            let (initial, end) = super::field(&log, "oom=").split_once(',').unwrap();
            assert_eq!(initial, end);
            let free = super::field(&log, "minimum_available_KiB=")
                .parse::<u64>()
                .unwrap();
            let peak = super::field(&log, "scope_peak_bytes=")
                .parse::<u64>()
                .unwrap();
            assert!(free >= 2097152 && peak < 1073741824);
            let batch = verify(&super::read(&file), &super::read(&format!("{file}.qpa"))).unwrap();
            for (id, status) in batch {
                assert!(cases.insert(id, status).is_none());
            }
        }
        cases
    }
    pub fn extra(file: &str) -> BTreeMap<String, String> {
        let log = super::read(&format!("{file}.load"));
        let abi = if file.contains("32/") { 32 } else { 64 };
        assert!(log.contains(&format!(
            "calling init: {}/pack{abi}.so",
            std::env::var("HSW_PROBE_DIR")
                .expect("set HSW_PROBE_DIR to the recorded library directory")
        )));
        assert!(log.contains("oom=35,35 stopped=0 status=0"));
        verify(&super::read(file), &super::read(&format!("{file}.qpa"))).unwrap()
    }
    pub fn qpa(file: &str) -> BTreeMap<String, String> {
        verify(
            &fs::read_to_string("../intel-1219/renewed/core.txt").unwrap(),
            &fs::read_to_string(file).unwrap(),
        )
        .unwrap()
    }
}
fn read(f: &str) -> String {
    fs::read_to_string(f).unwrap()
}
fn field<'a>(text: &'a str, prefix: &str) -> &'a str {
    text.split_once(prefix)
        .expect(prefix)
        .1
        .split_whitespace()
        .next()
        .unwrap()
}
fn races(names: &[String]) {
    assert!(names.len() >= 2);
    let mut ref_state = None;
    println!("trial fps seconds wall_s CPU_s start_C mean_C peak_C mean_MHz n");
    for name in names {
        {
            let args = read(&format!("{name}/affinity.txt"));
            assert_eq!(
                args.trim(),
                if name.contains('H') {
                    "taskset\n-c\n0,1,2"
                } else {
                    ""
                }
            );
            assert!(read(&format!("{name}/race.log")).contains("oom=35,35 stopped=0 status=0"));
        }
        let p = name;
        let log = read(&format!("{p}/race.log"));
        let summary = read(&format!("{p}/summary.txt"));
        let args = read(&format!("{p}/arguments.txt"));
        assert_eq!(args,"--render-driver=vulkan\n--screensize=800x600\n--track=lighthouse\n--seed=5100\n--kart=tux\n--ai=gavroche,wilber\n--numkarts=3\n--profile-time=2\n");
        assert!(
            log.contains("Vulkan renderer: Intel(R) Iris(R) Graphics 5100")
                && log.contains("Using the fixed pipeline")
        );
        assert!(summary.contains("rejected=0") && summary.contains("aborted=0 status=0"));
        let (before, after) = field(&summary, "throttle=").split_once(',').unwrap();
        assert_eq!(before, after);
        let expected = match name.chars().next().unwrap() {
            'A' | 'N' => "b8ba4b23b577f30e619614fe65f47079d22961ad9139d26799b3db9b5e1ff012",
            'S' => "0013465ff3db5184b2a2403d98238b3d22c9c928b8599f6afb654a4b04a4019d",
            'E' => "8dd36f55c61f93cf486b997179a2a4d872366f7ef8142d1ea8905d9153e9ac2d",
            'P' | 'U' => "320602cbfc0de0cd1f3a3690c35bdbf13897f43092db5669729215049672dc72",
            'F' => "53bbd296568414be7c6cb71079dffffe25157391a0a7fd1a0289fcc16026017b",
            'V' => "3ea0c11a1e389f9c76fe8b9b45935f9ac1f1bd79e7fe6425967959eb24ebd038",
            'D' | 'B' | 'C' => "ca4ef138018170c4fdc8c71f12d66c3ad5a1055bceac5043ede7246c81dd0c17",
            _ => panic!("profile"),
        };
        let sums = read(&format!("{p}/sums"));
        assert!(sums.lines().next().unwrap().starts_with(expected));
        assert_eq!(
            sums.lines()
                .next()
                .unwrap()
                .split_whitespace()
                .nth(1)
                .unwrap(),
            field(&summary, "loaded=")
        );
        let mut state = vec![sums.lines().last().unwrap().to_string()];
        for kart in ["tux", "gavroche", "wilber"] {
            let key = format!("profile: {kart} Skidding ");
            let lines: Vec<_> = log
                .lines()
                .filter_map(|l| l.split_once(&key).map(|s| s.1))
                .collect();
            assert_eq!(lines.len(), 1);
            state.push(lines[0].to_string());
        }
        if let Some(ref s) = ref_state {
            assert_eq!(s, &state);
        } else {
            ref_state = Some(state);
        }
        let seconds = field(&log, "Number of frames: 845 time ")
            .trim_end_matches(',')
            .parse::<f64>()
            .unwrap();
        let fps = field(&log, "Average FPS: ").parse::<f64>().unwrap();
        assert!((fps * seconds - 845.).abs() < 0.01);
        let mut ts = vec![];
        let mut freq = vec![];
        for line in read(&format!("{p}/metrics.tsv")).lines().skip(1) {
            let row: Vec<i64> = line
                .split_whitespace()
                .map(|x| x.parse().unwrap())
                .collect();
            assert!(
                row.len() == 4 && row[1] > 0 && row[1] < 90000 && row[2] >= 0 && row[3] >= 5700
            );
            ts.push(row[1] as f64 / 1000.0);
            freq.push(row[2] as f64);
        }
        let avg = |v: &Vec<f64>| v.iter().sum::<f64>() / v.len() as f64;
        let peak = ts.iter().copied().fold(0., f64::max);
        assert_eq!(
            peak * 1000.,
            field(&summary, "peak=").parse::<f64>().unwrap()
        );
        println!(
            "{name} {fps:.4} {seconds:.4} {} {} {:.1} {:.2} {peak:.0} {:.1} {}",
            field(&summary, "wall_s="),
            field(&summary, "cpu_s="),
            ts[0],
            avg(&ts),
            avg(&freq),
            ts.len()
        );
    }
}

fn gates() {
    for n in [32, 64] {
        for (v, bad) in [("after", 0)] {
            let t = read(&format!("r20/{v}{n}.log"));
            assert!(t.contains("8086:a2e"));
            let mut failures = 0;
            let mut count = 0;
            for row in t.lines().filter(|s| s.starts_with("sync2=")) {
                assert_eq!(field(row, "trial=").parse::<usize>().unwrap(), count % 6);
                assert_eq!(field(row, "sync2=").parse::<usize>().unwrap(), count / 6);
                let f = field(row, "failures=").parse::<usize>().unwrap();
                assert_eq!(f, if bad == 0 { 0 } else { 2 - count % 3 });
                failures += f;
                count += 1;
            }
            assert_eq!((count, failures), (12, bad));
            println!("{n} {v} {count} trials {failures} missing progress markers");
        }
        let old = read(&format!("r20/legacy{n}.log"));
        assert_eq!(old.lines().filter(|s| s.ends_with(" ok")).count(), 24);
        println!("{n} legacy 24 passed");
    }
}
fn cts() {
    let prior = check::qpa("../next-frame/hw/async64.qpa");
    for n in [64, 32] {
        let cases = check::grouped(n);
        assert!(cases.keys().eq(prior.keys()));
        let pass = cases.values().filter(|r| *r == "Pass").count();
        let skip = cases.values().filter(|r| *r == "NotSupported").count();
        println!("{n} total={} pass={pass} unsupported={skip}", cases.len());
        for (id, s) in &cases {
            if prior[id] != *s {
                println!("{id} {} -> {s}", prior[id]);
            }
        }
        assert_eq!(pass + skip, 734);
        assert!(prior
            .iter()
            .all(|(id, s)| s != "Pass" || cases[id] == "Pass"));
    }
}
fn highground(names: &[String]) {
    assert!(names.len() >= 2);
    let miza = names[0].contains("mz");
    let baseline = read("../frame-cost/Fw5/project.sha256");
    let mut saves = vec![];
    println!("run wall_s cpu_s peak_C");
    for name in names {
        let get = |f: &str| read(&format!("{name}/{f}"));
        let log = get("race.log");
        let summary = get("summary.txt");
        let loaded = field(&summary, "loaded=");
        let game_driver = get("sums");
        let expected = match name.as_bytes()[0] {
            b'S' => "../frame-cost/Sp",
            b'P' => "PH20",
            b'F' => "F6",
            b'E' => "Ep",
            _ => panic!(),
        };
        assert_eq!(
            game_driver.lines().next(),
            read(&format!("{expected}/sums")).lines().next()
        );
        assert_eq!(
            loaded,
            game_driver
                .lines()
                .next()
                .unwrap()
                .split_whitespace()
                .last()
                .unwrap()
        );
        assert!(log.contains(&format!(
            "Using \"Intel(R) Iris(R) Graphics 5100 (HSW GT3)\" with driver: \"{loaded}\""
        )));
        assert!(
            log.contains("Using device extensions: VK_KHR_swapchain")
                && log.contains("oom=35,35 stopped=0 status=0")
        );
        assert_eq!(baseline, get("project.sha256"));
        assert!(get("level.txt").contains(if miza { "Sk-MizaMaze" } else { "Sk-HighGround" }));
        assert_eq!(
            get("arguments.txt").replace(name, "Fw5"),
            read("../frame-cost/Fw5/arguments.txt").replace(
                "highground.json",
                if miza { "miza.json" } else { "highground.json" }
            )
        );
        assert!(summary.contains("aborted=0 status=0 throttle=890,890"));
        println!(
            "{name} {} {} {:.1}",
            field(&summary, "wall_s="),
            field(&summary, "cpu_s="),
            field(&summary, "peak=").parse::<f64>().unwrap() / 1000.
        );
        saves.push(get("save.sha256"));
    }
    let mut same = vec![];
    for row in saves[0].lines() {
        if saves.iter().all(|s| s.lines().any(|r| r == row)) {
            same.push(row.split_whitespace().last().unwrap());
        }
    }
    assert!(same.contains(&"game.map"));
    println!(
        "identical save members {} of {}: {}",
        same.len(),
        saves[0].lines().count(),
        same.join(", ")
    );
}
fn buffers() {
    for n in [32, 64] {
        for mode in [0, 1] {
            let name = format!("r20/round{n}-{mode}");
            let log = read(&format!("{name}.log"));
            let trace = read(&format!("{name}.load"));
            assert!(log.contains("8086:a2e"));
            assert!(trace.contains(&format!(
                "calling init: {}/pack{n}.so",
                std::env::var("HSW_PROBE_DIR")
                    .expect("set HSW_PROBE_DIR to the recorded library directory")
            )));
            assert!(trace.contains("oom=35,35 stopped=0 status=0"));
            let count = if mode == 1 { 1536 } else { 1023 };
            assert!(log.contains(&format!("live={count} verified_words={}", count * 3 * 1024)));
            assert!(trace.contains(&format!("HSW_PACK enabled={mode}")));
            let expect = if mode == 1 {
                "packed=2880 failures=0 peak_live=6291456 peak_end=6356992"
            } else {
                "packed=0 failures=1 peak_live=4190208 peak_end=67047424"
            };
            assert!(trace.contains(expect));
            println!(
                "{n} pack={mode} {count} buffers verified {} words {expect}",
                count * 3 * 1024
            );
        }
    }
}
fn optional() {
    use std::collections::{BTreeMap, BTreeSet};
    let mut first = None;
    for n in [32, 64] {
        let baseline = check::grouped(n);
        let mut more = BTreeMap::new();
        let mut eligible = BTreeSet::new();
        for (key, expected) in [("bias", 12), ("v1", 11), ("heap", 4)] {
            let path = if key == "heap" {
                format!("r20/retry{n}/{key}")
            } else {
                format!("r20/opt{n}/{key}")
            };
            let data = check::extra(&path);
            assert_eq!(data.len(), expected);
            let mut pass = 0;
            for (id, s) in data {
                assert_eq!(baseline[&id], "NotSupported");
                assert!(eligible.insert(id.clone()));
                if s == "Pass" {
                    pass += 1;
                    more.insert(id, key);
                } else {
                    println!("{id} {s}");
                    assert_eq!(s, "NotSupported");
                }
            }
            println!("{n} group={key} passed={pass}/{expected}");
        }
        if let Some(ref f) = first {
            assert_eq!(f, &more);
        } else {
            first = Some(more.clone());
        }
        let untested = baseline
            .iter()
            .filter(|(_, s)| *s == "NotSupported")
            .count()
            - more.len();
        println!(
            "{n} supplemental passes={} remaining unsupported={untested}",
            more.len()
        );
        for (id, s) in baseline {
            if s == "NotSupported" && !more.contains_key(&id) {
                println!("remaining{n} {id}");
            }
        }
    }
}
fn main() {
    let args: Vec<_> = std::env::args().collect();
    match args[1].as_str() {
        "race" => races(&args[2..]),
        "war" => highground(&args[2..]),

        "events" => gates(),
        "cts" => cts(),
        "optional" => optional(),
        "buffers" => buffers(),
        _ => panic!("unknown mode"),
    }
}
