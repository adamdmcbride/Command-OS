// SPDX-License-Identifier: MIT
// read-points reference gl46|es32|gl45-control OUT ERR STATUS
// read-points device gl46|es32 OUT ERR STATUS DRM_ID BEGIN_US END_US
// ID and monotonic bounds come from the independent observer.
use std::{env, fmt::Write, fs, io::Read};

fn read(path: &str, limit: u64) -> Option<String> {
    let m = fs::symlink_metadata(path).ok()?;
    if !m.is_file() || m.len() > limit {
        return None;
    }
    let mut s = String::new();
    fs::File::open(path)
        .ok()?
        .take(limit + 1)
        .read_to_string(&mut s)
        .ok()?;
    (m.len() == s.len() as u64).then_some(s)
}

fn positive(s: &str) -> Option<u64> {
    if s.starts_with('0') || !s.bytes().all(|c| c.is_ascii_digit()) {
        return None;
    }
    s.parse().ok()
}

fn draws() -> String {
    let mut rows = String::new();
    let mut hash = 0x811c9dc5u32;
    for n in 1..=121u32 {
        let gs = (n - 1) % 6 >= 3;
        let points = 2 + (n - 1) % 3;
        let value = 16 + n * 14 + u32::from(gs);
        let primitives = points * if gs { 2 } else { 1 };
        let mut mix = |v: u32| hash = (hash ^ v).wrapping_mul(0x01000193);
        mix(primitives);
        for _ in 0..primitives * if gs { 3 } else { 1 } {
            mix(value);
        }
        for _ in 0..1024 {
            for c in if gs {
                [value, 33, 71, 255]
            } else {
                [3, 5, 7, 11]
            } {
                mix(c);
            }
        }
        writeln!(rows, "DRAW {n} hash={hash:08x}").unwrap();
    }
    assert_eq!(hash, 0x936cb519);
    rows
}

fn context(header: &str, mode: &str, api: &str) -> Option<()> {
    let tag = format!("CONTEXT {mode} {api} renderer=");
    let (renderer, rest) = header.strip_prefix(&tag)?.split_once(" version=")?;
    let (profile, suffix) = rest.split_once(" Mesa ")?;
    let (mesa, glsl) = suffix.split_once(" glsl=")?;
    match (api, profile, glsl) {
        ("es32", "OpenGL ES 3.2", "OpenGL ES GLSL ES 3.20")
        | ("gl46", "4.6 (Core Profile)", "4.60") => (),
        ("gl45-control", "4.5 (Core Profile)", "4.50")
        | ("gl45-control", "4.6 (Core Profile)", "4.60")
            if mode == "reference" =>
        {
            ()
        }
        _ => return None,
    }
    match mode {
        "device" => {
            (renderer == "V3D 7.1.10.2" && mesa == "27.0.0-devel (git-5040b58efe)").then_some(())
        }
        "reference" => (renderer == "llvmpipe (LLVM 19.1.7, 128 bits)"
            && mesa == "25.0.7-2+deb13u1")
            .then_some(()),
        _ => None,
    }
}

type Bounds = (u64, u64, u64);
fn resets(err: &str, (id, lo, hi): Bounds) -> Option<()> {
    if id == 0 || lo == 0 || lo >= hi {
        return None;
    }
    let mut last = lo;
    let mut lines = err.strip_suffix('\n')?.split('\n');
    for i in 0..364usize {
        let (stamp, phase) = if i == 363 {
            (121, "final_finish")
        } else {
            (i / 3 + 1, ["before", "finished", "readback"][i % 3])
        };
        let prefix = format!(
            "RESET_CHECK stamp={stamp} phase={phase} id={id} global=0 client=0 global2=0 mono_us="
        );
        let (a, b) = lines
            .next()?
            .strip_prefix(&prefix)?
            .strip_suffix(" ok=1")?
            .split_once(',')?;
        let (start, end) = (positive(a)?, positive(b)?);
        if start < last || end < start || end > hi {
            return None;
        }
        last = end;
    }
    lines.next().is_none().then_some(())
}

fn verify(
    mode: &str,
    api: &str,
    out: &str,
    err: &str,
    rc: &str,
    observed: Option<Bounds>,
    rows: &str,
) -> Option<()> {
    if rc != "0\n" {
        return None;
    }
    let (header, rest) = out.split_once('\n')?;
    context(header, mode, api)?;
    let body = match (mode, observed) {
        ("device", Some(bounds)) => {
            resets(err, bounds)?;
            rest.strip_prefix("READY\n")?
        }
        ("reference", None) if err.is_empty() => rest,
        _ => return None,
    };
    let trailer = format!("POINT_PASS {mode} {api} draws=121 pixels=123904 hash=936cb519\n");
    (body.strip_prefix(rows)? == trailer).then_some(())
}

fn run(a: &[String]) -> Option<()> {
    let bounds = match a.get(1)?.as_str() {
        "device" if a.len() == 9 => Some((positive(&a[6])?, positive(&a[7])?, positive(&a[8])?)),
        "reference" if a.len() == 6 => None,
        _ => return None,
    };
    verify(
        &a[1],
        &a[2],
        &read(&a[3], 8192)?,
        &read(&a[4], 65536)?,
        &read(&a[5], 2)?,
        bounds,
        &draws(),
    )?;
    let (id, checks) = match bounds {
        Some((id, _, _)) => (id, 364),
        None => (0, 0),
    };
    println!("POINT_RECEIPT_OK {} {} draws=121 pixels=123904 hash=936cb519 checkpoints={checks} client={id}",a[1],a[2]);
    Some(())
}
fn main() {
    if run(&env::args().collect::<Vec<_>>()).is_none() {
        eprintln!("POINT_REFUSED expected reference API OUT ERR STATUS or device API OUT ERR STATUS DRM_ID BEGIN_US END_US");
        std::process::exit(1);
    }
}

#[test]
fn altered_rows() {
    let rows = draws();
    assert!(rows.starts_with("DRAW 1 hash=3090228d\nDRAW 2 hash=54846fc2\n"));
    let mut err = String::new();
    for stamp in 1..=121usize {
        for (p, name) in ["before", "finished", "readback", "final_finish"]
            .iter()
            .enumerate()
        {
            if p == 3 && stamp != 121 {
                continue;
            }
            let t = 1000 + 10 * stamp + 2 * p;
            writeln!(err,"RESET_CHECK stamp={stamp} phase={name} id=7 global=0 client=0 global2=0 mono_us={t},{} ok=1",t+1).unwrap();
        }
    }
    let obs = Some((7, 1000, 2217));
    let out=format!("CONTEXT device gl46 renderer=V3D 7.1.10.2 version=4.6 (Core Profile) Mesa 27.0.0-devel (git-5040b58efe) glsl=4.60\nREADY\n{rows}POINT_PASS device gl46 draws=121 pixels=123904 hash=936cb519\n");
    let valid = |o: &str, e: &str| verify("device", "gl46", o, e, "0\n", obs, &rows).is_some();
    assert!(valid(&out, &err));
    for row in out.split_inclusive('\n') {
        assert!(!valid(&out.replacen(row, "", 1), &err));
        assert!(!valid(&out.replacen(row, &row.repeat(2), 1), &err));
        if row.starts_with("DRAW ") {
            let mut bad = row.as_bytes().to_vec();
            let index = bad.len() - 2;
            bad[index] = if bad[index] == b'0' { b'1' } else { b'0' };
            assert!(!valid(
                &out.replacen(row, std::str::from_utf8(&bad).unwrap(), 1),
                &err
            ));
        }
    }
    for row in err.split_inclusive('\n') {
        assert!(!valid(&out, &err.replacen(row, "", 1)));
        assert!(!valid(&out, &err.replacen(row, &row.repeat(2), 1)));
        for field in ["global=0", "client=0", "global2=0", "ok=1", "id=7"] {
            assert!(!valid(
                &out,
                &err.replacen(row, &row.replace(field, "wrong"), 1)
            ));
        }
    }
    assert!(!valid(&out.replace("7.1.10.2", "7.1.10.3"), &err));
    assert!(!valid(&out, &err.replace("1012,1013", "1010,1013")));
    assert!(!valid(&out, &err.replace("1012,1013", "1014,1013")));
    assert!(!valid(&out, &format!("{err}\n")));
    assert!(verify("device", "gl46", &out, &err, "1\n", obs, &rows).is_none());
    assert!(verify(
        "device",
        "gl46",
        &out,
        &err,
        "0\n",
        Some((7, 1000, 2216)),
        &rows
    )
    .is_none());
    let es = out
        .replace("gl46", "es32")
        .replace("4.6 (Core Profile)", "OpenGL ES 3.2")
        .replace("glsl=4.60", "glsl=OpenGL ES GLSL ES 3.20");
    assert!(verify("device", "es32", &es, &err, "0\n", obs, &rows).is_some());
    let sw = es
        .replace("device", "reference")
        .replace("V3D 7.1.10.2", "llvmpipe (LLVM 19.1.7, 128 bits)")
        .replace("27.0.0-devel (git-5040b58efe)", "25.0.7-2+deb13u1")
        .replace("READY\n", "");
    assert!(verify("reference", "es32", &sw, "", "0\n", None, &rows).is_some());
    assert!(verify("reference", "es32", &sw, &err, "0\n", None, &rows).is_none());
    assert!(verify("device", "es32", &sw, &err, "0\n", obs, &rows).is_none());
}
