// SPDX-License-Identifier: MIT
// Accept only the isolated mock-submit and reference logs. Never infer FPS.
use std::{env, fs, path::Path};
const PARAM: &str = "MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096\n";
const START: &str = "TILE_OVERLAP width=1920 height=1080 tile=64x32";
fn file(p: &Path, n: &str) -> String {
    fs::read_to_string(p.join(n)).unwrap()
}
fn trace(line: &str) -> Option<(u32, u32)> {
    let rest = line
        .strip_prefix(START)?
        .strip_prefix(" draws=1 geom=")?
        .strip_suffix(" load=0 store=4\n")?;
    let (g, r) = rest.split_once(" render=")?;
    let (g, r) = (g.parse::<u32>().ok()?, r.parse::<u32>().ok()?);
    if (1..=200000).contains(&g) && r > 0 && rest == format!("{g} render={r}") {
        Some((g, r))
    } else {
        None
    }
}
fn blocks() -> String {
    let mut s = String::from(PARAM);
    for n in [20, 20, 10] {
        s += &format!(
            "{START} draws={n} geom={} render={} load=0 store=4\n",
            n * 33,
            n * 6
        );
    }
    s
}
fn main() {
    let args: Vec<_> = env::args().collect();
    assert_eq!(args.len(), 3);
    let p = Path::new(&args[1]);
    let q = Path::new(&args[2]);
    for d in [p, q] {
        assert_eq!(file(d, "rc"), "0\n");
    }
    let chain = file(p, "chain");
    for needle in ["ALL_REVERSED", "MATRIX_PASS"] {
        assert_eq!(chain.lines().filter(|s| *s == needle).count(), 1);
    }
    let mut count = 0;
    for mode in [
        "full",
        "terrain",
        "jellyfish",
        "bump-normals",
        "light-refract",
        "shadow",
        "ideas-logo",
        "light-basic",
        "desktop",
        "pulsar",
        "effect2d",
        "nodiv",
        "nonorm",
        "flat",
    ] {
        let mut peer = None;
        for precision in ["mediump", "highp"] {
            let k = format!("{precision}.{mode}");
            for tag in ["compact", "observe", "overlap"] {
                assert_eq!(
                    file(p, &format!("{tag}.{k}.out")),
                    format!("COMPILED V3D 7.1.10.2 {precision} {mode}\n")
                );
            }
            let base = file(p, &format!("compact.{k}.err"));
            assert!(base.starts_with(PARAM));
            assert_eq!(base.lines().count(), 4);
            for (s, stage) in base
                .lines()
                .skip(1)
                .zip(["FRAGMENT", "VERTEX", "VERTEX_BIN"])
            {
                assert!(s.starts_with(&format!(
                    "MESA: info: SHADER-DB-GLSL1 - MESA_SHADER_{stage} shader: "
                )));
            }
            assert_eq!(file(p, &format!("overlap.{k}.err")), base);
            let observed = file(p, &format!("observe.{k}.err"));
            let row = trace(observed.strip_prefix(&base).unwrap()).unwrap();
            if let Some(ref expected) = peer {
                assert_eq!(expected, &(base.clone(), row));
            }
            // The reference's two precision declarations must agree.
            peer = Some((base, row));
            count += 1;
        }
    }
    for tag in ["compact", "overlap", "observe"] {
        let output = file(q, &format!("{tag}.out"));
        assert_eq!(output,"PROVIDER V3D 7.1.10.2\nFRAME 0 rgba=0\nFRAME 1 rgba=0\nFRAME 2 rgba=0\nSUBMISSIONS_ONLY\n");
        assert_eq!(
            file(q, &format!("{tag}.err")),
            if tag == "observe" {
                blocks()
            } else {
                PARAM.to_owned()
            }
        );
    }
    assert_eq!(file(q, "reference.err"), "");
    assert_eq!(file(q,"reference.out"),"PROVIDER llvmpipe (LLVM 19.1.7, 128 bits)\nFRAME 0 rgba=2073600\nFRAME 1 rgba=2073600\nFRAME 2 rgba=2073600\nREFERENCE_OK\n");
    assert!(file(q, "chain")
        .lines()
        .any(|s| s == "STORE_PASS checks=218057"));
    println!("PASS probes={count} overlap_jobs=3 cpu_pixels=6220800 hardware=0");
}
#[test]
fn invalid() {
    let ok = format!("{START} draws=1 geom=318 render=219 load=0 store=4\n");
    assert_eq!(trace(&ok), Some((318, 219)));
    for (a, b) in [
        ("64x32", "64x64"),
        ("318", "200001"),
        ("318", "0318"),
        ("219", "0"),
        ("load=0", "load=4"),
        ("store=4", "store=5"),
        ("draws=1", "draws=0"),
    ] {
        assert_eq!(trace(&ok.replace(a, b)), None);
    }
    assert_eq!(trace(&ok.repeat(2)), None);
}
