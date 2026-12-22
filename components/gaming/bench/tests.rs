// Fabricated parser inputs live only in a test process and are never exported.
use super::*;
use sha::sha256;
struct Scratch(std::path::PathBuf);
impl Scratch {
    fn new() -> Self {
        static NEXT: std::sync::atomic::AtomicU32 = std::sync::atomic::AtomicU32::new(0);
        let id = NEXT.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
        let path = std::env::temp_dir().join(format!("command-bench-{}-{id}", std::process::id()));
        fs::create_dir(&path).unwrap();
        Self(path)
    }
}
impl Drop for Scratch {
    fn drop(&mut self) {
        fs::remove_dir_all(&self.0).unwrap();
    }
}

#[test]
fn known_sha256_vectors() {
    assert_eq!(
        sha256(&[b"a", b"bc"]),
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
    );
    assert_eq!(
        sha256(&[b"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"]),
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"
    );
    assert_eq!(
        sha256(&[&[b'a'; 1000000]]),
        "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"
    );
}

#[test]
fn counters_and_units() {
    assert_eq!(
        host::cpu("cpu 10 0 10 40 10 5 5 20 7 1\ncpu0 0").unwrap(),
        (50, 100)
    );
    assert!(host::cpu("cpu 1 2").is_err());
    // Archived ab246.log lines 12-14, SHA-256 869df43027751f8d382d617d8f3f8880e2f2fa4096b80489898ff0192285c27a.
    let archival = "CmaTotal:          65536 kB\nCmaFree:           31848 kB\ncma_alloc_fail 0\n";
    assert_eq!(host::counter(archival, "CmaTotal:", true).unwrap(), 65536);
    assert_eq!(host::counter(archival, "CmaFree:", true).unwrap(), 31848);
    assert_eq!(host::counter(archival, "cma_alloc_fail", false).unwrap(), 0);
    assert!(host::counter("CmaFree: 0 MB", "CmaFree:", true).is_err());
    assert!(host::counter(&(archival.repeat(2)), "CmaFree:", true).is_err());
    assert!(host::counter(archival, "MemAvailable:", true).is_err());
}

#[test]
fn linux_fixture() {
    let t = Scratch::new();
    let root = &t.0;
    for (p,v) in [
        ("proc/stat","cpu 10 0 10 40 10 5 5 20 7 1"),
        ("proc/meminfo","MemTotal: 16000000 kB\nMemAvailable: 12000000 kB\nCmaTotal: 65536 kB\nCmaFree: 31848 kB\n"),
        ("proc/vmstat","cma_alloc_fail 0"),("sys/class/thermal/thermal_zone0/temp","51200"),
        ("sys/class/devfreq/10020000.v3d/cur_freq","800000000"),
        ("sys/devices/system/cpu/cpufreq/policy0/scaling_cur_freq","2400000"),
        ("sys/class/drm/card1/device/gpu_stats","queue\ttimestamp\tjobs\truntime\nbin 900 3 110\nrender 900 9 720\n")
    ]{
        let path=root.join(p);
        fs::create_dir_all(path.parent().unwrap()).unwrap();
        fs::write(path,v).unwrap();
    }
    let line = || {
        host::Sensors::detect(root)
            .unwrap()
            .sample(root, 1000)
            .unwrap()
    };
    assert_eq!(line(),"1000\t50\t100\t16000000\t12000000\t65536\t31848\t0\t51200\t2400000\t800000000\t900\t720\tNA");
    let device = root.join("sys/class/drm/card1/device");
    fs::remove_file(device.join("gpu_stats")).unwrap();
    assert!(line().ends_with("\tNA\tNA\tNA"));
    fs::write(device.join("gpu_busy_percent"), "87").unwrap();
    assert!(line().ends_with("\tNA\tNA\t87"));
    fs::create_dir_all(root.join("sys/class/drm/card2/device")).unwrap();
    fs::write(
        root.join("sys/class/drm/card2/device/gpu_busy_percent"),
        "2",
    )
    .unwrap();
    assert!(host::Sensors::detect(root).is_err());
}

fn hash(v: &str) -> String {
    sha256(&[v.as_bytes()])
}
const RGB: [u8; 6] = [5, 10, 15, 50, 100, 150];
const CAPTURE: [u8; 6] = [5, 10, 15, 59, 100, 150];
const PROCS: [&str; 4] = [
    "kwin_wayland:1:9",
    "Hyprland:2:10",
    "gamescope-wl:3:11,kwin_wayland:4:12",
    "gamescope:5:13",
];

fn fixture(dir: &Path, i: usize, edit: impl FnOnce(&mut String, &mut String)) -> String {
    let mode = MODES[i];
    let mut config = String::new();
    for key in [
        "machine",
        "build",
        "driver",
        "workload",
        "replay",
        "inputs",
        "settings",
        "instruments",
    ] {
        config.push_str(&format!("{key}={}\n", hash(key)));
    }
    config.push_str(&format!("reference={}\ncache=warm\nwidth=2\nheight=1\nrefresh_mHz=60000\nquality=high\nlimiter=game60\nscaling=1:1\nclocks=default\nframe_method=fixture-present\nlatency_method=fixture-photon\nimage_method=fixture-rgb\ncheckpoint=tick300\ninput_count=2\n",sha256(&[&RGB])));
    let mut samples=format!("linux-v1\t{mode}\t7aa8e30f-f225-11ee-9375-88de00d00000\t10\t{}\n7.4\tcpu-thermal\tNA\tNA\t/sys/class/drm/card0/device/gpu_stats\n{}\n",PROCS[i],host::COLUMNS);
    let sec = 10 + i * 20;
    for n in 0..=10 {
        samples.push_str(&format!(
            "{}000000000\t{}\t{}\t16000000\t12000000\t65536\t31848\t0\t51000\tNA\tNA\t{}\t{}\tNA\n",
            sec + n,
            50 * n,
            100 * n,
            1000 * n,
            750 * n
        ));
    }
    edit(&mut config, &mut samples);
    let seal = sha256(&[config.as_bytes(), samples.as_bytes()]);
    let mut records = format!("measured-v1\t{mode}\t{seal}\t101\nsources");
    for key in ["route", "frames", "events", "image", "exit"] {
        fs::write(dir.join(format!("{key}.proof")), format!("{mode}-{key}")).unwrap();
        records.push_str(&format!("\t{}", hash(&format!("{mode}-{key}"))));
    }
    records.push('\n');
    let base = (sec as u64 + 1) * 1_000_000_000;
    for frame in 1..=101 {
        records.push_str(&format!(
            "present\t{frame}\t{}\n",
            base + 60_000_000 * (frame - 1)
        ));
    }
    for id in 1..=2 {
        let ns = base + id * 100_000_000;
        records.push_str(&format!("photon\t{id}\t{ns}\t{}\n", ns + id * 10_000_000));
    }
    records.push_str(&format!(
        "image\ttick300\t{base}\t{}\nfinished\t{}\t0\trestored\n",
        sha256(&[&CAPTURE]),
        hash("terminal")
    ));
    fs::write(dir.join("plan.txt"), config).unwrap();
    fs::write(dir.join("host.tsv"), samples).unwrap();
    fs::write(dir.join("complete.sha256"), format!("{seal}\n")).unwrap();
    fs::write(dir.join("observed.tsv"), &records).unwrap();
    fs::write(dir.join("capture.rgb"), CAPTURE).unwrap();
    fs::write(dir.join("reference.rgb"), RGB).unwrap();
    records
}

#[test]
fn four_way_or_no_comparison() {
    let t = Scratch::new();
    let mut args = Vec::new();
    for (i, m) in MODES.iter().enumerate() {
        let dir = t.0.join(m);
        fs::create_dir(&dir).unwrap();
        fixture(&dir, i, |_, _| {});
        let r = report::read(&dir).unwrap();
        args.extend([dir.display().to_string(), r.digest]);
        if i < 3 {
            assert!(report::compare(&args).is_err());
        }
    }
    let table = report::compare(&args).unwrap();
    for m in MODES {
        assert!(table.contains(&format!("{m}\t101\t6.000000\t16.6667\t60.000000\t60.000000\t60.000000\t60.000000\t2\t15.000000\t20.000000\t20.000000\t1.500000\t50.000000\t7\t50.000\t12000000\t31848\t0\t51.000\tNA\tNA\t75.000\tNA\n")));
    }
    let mut dup = args.clone();
    dup[6] = dup[0].clone();
    dup[7] = dup[1].clone();
    assert!(report::compare(&dup).is_err());
    let dir = Path::new(&args[6]).to_owned();
    for (old, new) in [
        ("cache=warm", "cache=cold"),
        ("quality=high", "quality=low"),
        ("refresh_mHz=60000", "refresh_mHz=50000"),
        ("clocks=default", "clocks=other"),
        ("limiter=game60", "limiter=all"),
        ("scaling=1:1", "scaling=FSR"),
        ("input_count=2", "input_count=1"),
    ] {
        fixture(&dir, 3, |p, _| *p = p.replace(old, new));
        if let Ok(r) = report::read(&dir) {
            args[7] = r.digest;
            assert!(report::compare(&args).is_err());
        }
    }
    for key in [
        "machine",
        "build",
        "driver",
        "workload",
        "replay",
        "inputs",
        "settings",
        "instruments",
    ] {
        fixture(&dir, 3, |p, _| {
            *p = p.replace(&hash(key), &hash("different"))
        });
        args[7] = report::read(&dir).unwrap().digest;
        assert!(report::compare(&args).is_err());
    }
    let data = fixture(&dir, 3, |_, _| {});
    for (from, to) in [
        (hash("terminal"), hash("other")),
        (hash("gamescope-events"), hash("kde-events")),
    ] {
        fs::write(dir.join("observed.tsv"), data.replace(&from, &to)).unwrap();
        if from == hash("gamescope-events") {
            fs::write(dir.join("events.proof"), "kde-events").unwrap();
        }
        args[7] = report::read(&dir).unwrap().digest;
        assert!(report::compare(&args).is_err());
    }
    fs::write(dir.join("observed.tsv"), data).unwrap();
    assert!(report::read(&dir).is_err());
    fs::write(dir.join("events.proof"), "gamescope-events").unwrap();
    assert!(report::read(&dir).is_ok());
    assert!(report::compare(&args).is_err());
}

#[test]
fn reject_bad_evidence() {
    let t = Scratch::new();
    let dir = &t.0;
    let data = fixture(dir, 0, |_, _| {});
    for (old, new) in [
        ("measured-v1", "synthetic"),
        ("measured-v1\tkde", "measured-v1\tomarchy"),
        ("\t101\nsources", "\t100\nsources"),
        ("sources", "missing"),
        ("present\t4\t", "present\t5\t"),
        ("present\t1\t11000000000", "present\t1\t18000000000"),
        ("photon\t1\t", "photon\t2\t"),
        ("11110000000", "11100000000"),
        ("11220000000", "99999999999"),
        ("tick300", "tick301"),
        ("\t0\trestored", "\t1\trestored"),
        ("restored\n", "restored\nextra\n"),
    ] {
        let v = data.replacen(old, new, 1);
        assert_ne!(v, data);
        fs::write(dir.join("observed.tsv"), v).unwrap();
        assert!(report::read(dir).is_err(), "accepted {old}");
    }
    for name in [
        "complete.sha256",
        "host.tsv",
        "observed.tsv",
        "plan.txt",
        "reference.rgb",
        "capture.rgb",
        "route.proof",
        "frames.proof",
        "events.proof",
        "image.proof",
        "exit.proof",
    ] {
        fixture(dir, 0, |_, _| {});
        fs::remove_file(dir.join(name)).unwrap();
        assert!(report::read(dir).is_err());
    }
    fixture(dir, 0, |_, _| {});
    fs::write(dir.join("capture.rgb"), RGB).unwrap();
    assert!(report::read(dir).is_err());
    for (old, new) in [
        ("10000000000\t0\t0", "10000000000\t0\t100"),
        ("kwin_wayland:1:9", "kwin_wayland:1:9,Hyprland:3:4"),
        ("31848", "70000"),
        ("51000", "999999"),
        ("750\tNA", "1001\tNA"),
        ("750\tNA", "NA\tNA"),
        ("linux-v1", "mock"),
        ("\t10\tkwin", "\t11\tkwin"),
    ] {
        fixture(dir, 0, |_, s| {
            assert!(s.contains(old));
            *s = s.replacen(old, new, 1)
        });
        assert!(report::read(dir).is_err(), "accepted {old}");
    }
}

#[test]
fn process_census() {
    let t = Scratch::new();
    let proc = t.0.join("proc");
    let add = |id: u32, name: &str, state: &str, start: u32| {
        let path = proc.join(id.to_string());
        fs::create_dir_all(&path).unwrap();
        fs::write(
            path.join("stat"),
            format!("{id} ({name}) {state} {}{start} 99", "0 ".repeat(18)),
        )
        .unwrap();
    };
    add(91, "kwin_wayland", "S", 10);
    add(95, "job (s)", "R", 17);
    assert_eq!(host::processes(&t.0, "kde").unwrap(), "kwin_wayland:91:10");
    add(94, "Hyprland", "S", 13);
    for m in MODES {
        assert!(host::processes(&t.0, m).is_err());
    }
    add(94, "gamescope-wl", "R", 15);
    assert_eq!(
        host::processes(&t.0, "kde-gamescope").unwrap(),
        "gamescope-wl:94:15,kwin_wayland:91:10"
    );
    add(94, "gamescope-wl", "Z", 15);
    assert!(host::processes(&t.0, "kde-gamescope").is_err());
}

#[test]
fn real_percentiles_not_mean_frame_time() {
    let mut seq = (1..=100).rev().map(|n| n * 1_000_000).collect::<Vec<_>>();
    assert_eq!(report::times(&mut seq), "50.500000\t95.000000\t99.000000");
    assert_eq!(
        report::times(&mut [3_100_000]),
        "3.100000\t3.100000\t3.100000"
    );
}

#[test]
fn explicit_unavailable_gpu_and_seal() {
    let t = Scratch::new();
    let dir = &t.0;
    fixture(dir, 0, |_, s| {
        *s = s
            .replace("/sys/class/drm/card0/device/gpu_stats", "NA")
            .lines()
            .enumerate()
            .map(|(i, line)| {
                if i <= 2 {
                    format!("{line}\n")
                } else {
                    format!(
                        "{}\tNA\tNA\tNA\n",
                        line.split('\t').take(11).collect::<Vec<_>>().join("\t")
                    )
                }
            })
            .collect();
    });
    assert!(report::read(dir)
        .unwrap()
        .row
        .ends_with("\tNA\tNA\tNA\tNA\n"));
    let data = fs::read_to_string(dir.join("host.tsv")).unwrap();
    fs::write(dir.join("host.tsv"), data.replace("51000", "51001")).unwrap();
    assert!(report::read(dir).is_err());
    fixture(dir, 0, |p, _| p.push_str("quality=high\n"));
    assert!(report::read(dir).is_err());
    fixture(dir, 0, |p, _| {
        *p = p.replace("quality=high", "quality=unknown")
    });
    assert!(report::read(dir).is_err());
}
