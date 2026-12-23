// SPDX-License-Identifier: MIT
use std::fs;
fn read(job: &str, file: &str) -> String {
    let path = format!("evidence/{job}/{file}");
    fs::read_to_string(&path).unwrap_or_else(|_| panic!("missing {path}"))
}
fn eq(job: &str, one: &str, two: &str) {
    let a = read(job, one);
    assert!(
        !a.trim().is_empty() && a == read(job, two),
        "{job} {one} {two}"
    );
}
fn width(job: &str, file: &str, n: usize, ref_pixels: bool) {
    let stream = read(job, file);
    let mut rows = stream.lines();
    let renderer = rows.next().unwrap();
    assert!(renderer.starts_with(if ref_pixels {
        "WIDTH llvmpipe"
    } else {
        "WIDTH V3D 7.1.10.2 4.6"
    }));
    for id in ["886c", "8e83", "886d", "8e86"] {
        assert_eq!(rows.next().unwrap(), format!("LIMIT {id} {n}"));
    }
    for count in [1, 16, 17, 24, 31, 32, 16] {
        assert_eq!(
            rows.next().unwrap(),
            format!("LINK {count} {}", usize::from(count * 4 <= n))
        );
    }
    let end = format!(
        "RESULT draws={} pixels={} errors=0",
        if n == 64 { 6 } else { 14 },
        if ref_pixels { 896 } else { 0 }
    );
    assert_eq!(rows.next(), Some(end.as_str()));
    assert!(rows.next().is_none());
}
fn main() {
    let w = "widetest1";
    for j in [w, "wideref1", "domainsync1", "zeroarm2", "cllimits1"] {
        assert_eq!(read(j, "rc"), "0\n")
    }
    for arm in ["base", "wide", "trace", "restored"] {
        let a = format!("{arm}.1.out");
        eq(w, &a, &format!("{arm}.2.out"));
        width(
            w,
            &a,
            if matches!(arm, "base" | "restored") {
                64
            } else {
                128
            },
            false,
        );
    }
    for n in 1..=2 {
        let mut want = vec!["MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096".to_owned()];
        for width in [4, 64, 68, 96, 124, 128, 64] {
            for _ in 0..2 {
                want.push(format!(
                    "WIDTH tess={width} bin=0 tcs={} tes=1",
                    (width + 7) / 8
                ));
                want.push("MESA: error: Export failed".to_owned());
            }
        }
        assert_eq!(read(w, &format!("trace.{n}.err")), want.join("\n") + "\n");
    }
    eq("wideref1", "1.out", "2.out");
    width("wideref1", "1.out", 128, true);
    let v = "domainsync1";
    for (arm, expected) in [
        ("base_trace", "110011"),
        ("fixed_trace", "1100111010010110100101"),
    ] {
        assert_eq!(read(v, &format!("{arm}.wind")), format!("{expected}\n"));
        let wind = read(v, &format!("{arm}.err"))
            .lines()
            .filter_map(|s| s.strip_prefix("WIND "))
            .map(|s| s.split_whitespace().next().unwrap().to_owned())
            .collect::<String>();
        assert_eq!(wind, expected);
    }
    eq(v, "fixed.out", "repeat.out");
    eq(v, "before.out", "restored.out");
    assert_eq!(
        read(v, "fixed.out"),
        "ORIGIN_RECORDED dynamic=1 submissions=0\n"
    );
    eq("zeroarm2", "fixed.gpu", "repeat.gpu");
    assert_eq!(
        read("zeroarm2", "fixed.gpu"),
        "ZERO_GPU_MODEL_PASS records=2880 patches=8640 skipped=576 refused=20\n"
    );
    eq("zeroarm2", "fixed.out", "repeat.out");
    assert!(read("zeroarm2", "fixed.out").contains("bounds=165375 mask_pairs=720"));
    let c = "cllimits1";
    for arm in ["before", "fixed", "rollback", "repeat", "restored"] {
        let mode = if matches!(arm, "fixed" | "repeat") {
            "fixed"
        } else {
            "parent"
        };
        assert!(read(c, &format!("{arm}.limits"))
            .ends_with(&format!("mode={mode} rows=28 differences=13 failures=0\n")));
        assert!(
            read(c, &format!("{arm}.out")).contains("checks=3209 formats=3 types=6 allocations=8")
        );
        for ext in ["copy", "mixed", "kernel", "checks"] {
            eq(c, &format!("{arm}.{ext}"), &format!("before.{ext}"));
        }
    }
    assert!(read(c, "fixed.copy").ends_with("checks=40 failures=0\n"));
    assert!(read(c, "fixed.mixed").ends_with("checks=50 failures=0 packed=0\n"));
    assert_eq!(
        read(c, "fixed.kernel")
            .lines()
            .filter(|s| s.starts_with("CL31_WORDS "))
            .count(),
        10
    );
    let egl = "eglsync2";
    eq(egl, "1.out", "2.out");
    assert_eq!(read(egl,"1.out"),"direction=GL-ES fences=3 server_waits=3 client_waits=2 reads=2 pixels=1054 rejects=18\ndirection=ES-GL fences=3 server_waits=3 client_waits=2 reads=2 pixels=1054 rejects=18\nEGL_CORE_SYNC_PASS fences=6 server_waits=6 client_waits=4 reads=4 pixels=2108 rejects=36\n");
    for j in [egl, "clnat1"] {
        assert_eq!(read(j, "rc"), "0\n")
    }
    for arm in ["before", "fixed", "again", "rollback", "restored"] {
        let mode = if matches!(arm, "fixed" | "again") {
            "fixed"
        } else {
            "parent"
        };
        for file in ["limits", "req"] {
            assert!(read("clnat1", &format!("{arm}.{file}.err")).is_empty());
        }
        assert_eq!(
            read("clnat1", &format!("{arm}.limits")),
            format!("LIMITS provider=V3D 7.1.10.2 mode={mode} rows=28 differences=15 failures=0\n")
        );
        assert_eq!(read("clnat1",&format!("{arm}.req")),"IMAGE provider=V3D 7.1.10.2 checks=3184 formats=3 types=6 allocations=7 pitch=16 base=64\n");
    }
    let k = read(".", "kernel.txt");
    assert!(k.contains(" T v3d_mmu_stage_pages\n"));
    assert!(k.ends_with("KERNEL_RANGE_OBJECT_PASS\nKERNEL_CLEAN rc=0\n"));
    assert_eq!(
        k.matches("RANGE_PASS spans=75350 refused=26 pte=4096 access=ro,rw")
            .count(),
        2
    );
    assert_eq!(read("widecombo1", "rc"), "7\n");
    assert!(read("widecombo1", "base.out").contains("SEPARATE linked=16 refused=4 errors=12"));
    let j = "widecombo2";
    assert_eq!(read(j, "rc"), "0\n");
    eq(j, "fixed.out", "repeat.out");
    eq(j, "fixed.es", "repeat.es");
    eq(j, "base.out", "restored.out");
    let warning = "MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096\n";
    for a in ["base", "fixed", "trace", "repeat", "restored"] {
        let old = matches!(a, "base" | "restored");
        let o = read(j, &format!("{a}.out"));
        assert!(o.contains("SEPARATE linked=16 refused=4 errors=0\n"));
        assert_eq!(o.lines().filter(|l| l.starts_with("SEPARATE ")).count(), 21);
        assert!(o.ends_with(if old {
            "RESULT draws=6 pixels=0 errors=0\n"
        } else {
            "RESULT draws=14 pixels=0 errors=0\n"
        }));
        let es = read(j, &format!("{a}.es"));
        assert!(es.ends_with(if old {
            "COMPILE accepted=12 rejected=55 mismatches=0\nRECORD dispatches=0\n"
        } else {
            "COMPILE accepted=36 rejected=31 mismatches=0\nRECORD dispatches=24\n"
        }));
        let stderr = read(j, &format!("{a}.err"));
        assert!(stderr.starts_with(warning));
        assert!(!stderr.contains("Export failed") && !stderr.contains("Could not prepare"));
        eq(j, "base.deps", &format!("{a}.deps"));
    }
    let mut expected = String::from(warning);
    for i in 1..=24 {
        expected.push_str(&format!("EXPECT {i} 4\nSAMPLES 4\nEND {i}\n"));
    }
    assert_eq!(read(j, "trace.es.err"), expected);
    assert_eq!(
        read(j, "trace.err"),
        read("widetest1", "trace.1.err").replace("MESA: error: Export failed\n", "")
    );
    for a in ["fixed", "repeat"] {
        let s = read(j, &format!("{a}.negative"));
        assert_eq!(s.matches("Export failed").count(), 14);
        assert_eq!(
            s.matches("Could not prepare V3D binning dependencies")
                .count(),
            13
        );
    }
    println!("CHECKED GL/ES/EGL and queue controls, CL queries, Vulkan winding and addressing model, kernel staging");
}
