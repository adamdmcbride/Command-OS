// SPDX-License-Identifier: MIT
// Evidence checks for isolated driver experiments. No device access.
use std::fs;

fn read(path: &str) -> String {
    fs::read_to_string(format!("evidence/{path}")).unwrap_or_else(|e| panic!("{path} {e}"))
}
fn line(path: &str, value: &str) {
    assert_eq!(read(path).trim_end(), value, "{path}");
}

fn samples(text: &str, observed: bool) -> bool {
    let mut events = Vec::new();
    for n in 1..=24 {
        events.push(format!("EXPECT {n} 4"));
        if observed {
            events.push("SAMPLES 4".into());
        }
        events.push(format!("END {n}"));
    }
    let mut drm = 0;
    for s in text.lines() {
        if s == "MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096" {
            drm += 1;
        }
    }
    drm == 1
        && events.iter().map(String::as_str).eq(text
            .lines()
            .filter(|s| *s != "MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096"))
}

fn main() {
    for case in [
        "bitref1",
        "bittrial1",
        "esbits1",
        "imnative6",
        "imsoft3",
        "imsoft4",
        "imcaps2",
        "zerotest1",
        "storecmp1",
    ] {
        line(&format!("{case}/rc"), "0");
    }
    for i in 1..=2 {
        let px = read(&format!("bitref1/{i}.out"));
        assert!(px.starts_with("STENCIL renderer=llvmpipe"));
        assert_eq!(
            px.lines().last(),
            Some("OFFSETS mode=pixels rows=841 checked_pixels=215296 bad_rows=0")
        );
        for (label, fixed) in [("obs", 648), ("obfixed", 756)] {
            line(&format!("bittrial1/{label}.{i}.check"),&format!("OFFSET_TRACE tokens=3363 mismatches=0 shim_param=1 shim_export=1\nOFFSET_PASS rows=841 clears=840 fixed={fixed} varying_controls=84 ordinary=1"));
        }
        for (arm, listed, good, bad) in [
            ("base", 0, 12, 55),
            ("fixed", 1, 36, 31),
            ("restored", 0, 12, 55),
        ] {
            let src = read(&format!("esbits1/{arm}.{i}.out"));
            assert!(src.starts_with("ES renderer=V3D 7.1.10.2 version=OpenGL ES 3.2"));
            assert!(src.ends_with(&format!(
                "listed={listed}\nCOMPILE accepted={good} rejected={bad} mismatches=0\n"
            )));
        }
        line(&format!("imcaps2/device{i}"),"IMAGE provider=V3D 7.1.10.2 checks=3184 formats=3 types=6 allocations=7 pitch=16 base=64");
        line(&format!("imcaps2/host{i}.rc"), "1");
        assert!(read(&format!("imcaps2/host{i}.err")).contains("create-buffer scenario=2 err=-5"));
        for arm in ["original", "mixed", "after"] {
            line(&format!("storecmp1/{arm}{i}.rc"), "1");
            line(&format!("storecmp1/{arm}{i}.out"),"buffer=0 status=0 object=1\nbuffer=1 status=0 object=1\nbuffer=2 status=-5 object=0\nbuffer=3 status=-5 object=0\nbuffer=4 status=-5 object=0");
        }
    }
    for job in ["imsoft3", "imsoft4"] {
        for arm in ["before", "rollback", "restored"] {
            line(
                &format!("{job}/{arm}.out"),
                "baseline extension and function absent",
            );
        }
        for arm in ["fixed", "repeat"] {
            let s = read(&format!("{job}/{arm}.out"));
            assert!(s.starts_with("IMAGE provider=llvmpipe"));
            assert!(s.ends_with("checks=3209 formats=3 types=6 allocations=8 pitch=1 base=1\n"));
        }
    }
    for arm in ["fixed", "again", "rollback", "restored"] {
        assert_eq!(
            read(&format!("imnative6/{arm}.deps")),
            read("imnative6/before.deps")
        );
    }
    for arm in ["fixed", "repeat"] {
        line(&format!("zerotest1/{arm}.out"),"ZERO_PLAN_PASS routes=16 bounds=165375 mask_pairs=720 large_divisor_counterexamples=4 indirect_nonzero_stride=refused");
    }
    line("esjoin1/rc", "0");
    line("imcaps3/rc", "0");
    for i in 1..=2 {
        for arm in ["joined", "observed", "repeat"] {
            assert!(read(&format!("esjoin1/{arm}.{i}.out"))
                .ends_with("COMPILE accepted=36 rejected=31 mismatches=0\nRECORD dispatches=24\n"));
            let trace = read(&format!("esjoin1/{arm}.{i}.err"));
            assert!(samples(&trace, arm == "observed"));
            for (k, event) in trace.lines().enumerate() {
                let bad = trace
                    .lines()
                    .enumerate()
                    .filter_map(|(j, s)| (j != k).then_some(s))
                    .collect::<Vec<_>>()
                    .join("\n");
                assert!(!samples(&bad, arm == "observed"));
                assert!(!samples(&format!("{trace}{event}\n"), arm == "observed"));
            }
        }
        assert_eq!(
            read(&format!("esjoin1/desktop{i}.check")),
            read("bittrial1/obfixed.1.check")
        );
        for (api, path) in [
            ("gl", "libgallium-27.0.0-devel.so"),
            ("gles2", "libgallium-27.0.0-devel.so"),
            ("vk", "zerotest1/private.so"),
            ("cl", "imnative6/out/libRusticlOpenCL.so.1"),
        ] {
            let init = read(&format!("imcaps3/{api}{i}.load"));
            assert_eq!(init.lines().filter(|l| l.ends_with(path)).count(), 1);
        }
    }
    for api in ["gl", "gles2", "vk", "cl"] {
        let prior = fs::read_to_string(format!("../registry/evidence/shim/{api}1.tsv")).unwrap();
        let after = read(&format!("imcaps3/{api}1.tsv"));
        let mut expected = prior.clone();
        if api == "cl" {
            for scope in ["extension", "platform"] {
                let next = if scope == "platform" {
                    "cl_khr_image2d_from_buffer"
                } else {
                    "cl_ext_image_unorm_int_2_101010"
                };
                let marker = format!("opencl\t{scope}\t{next}\t1");
                expected = expected.replace(
                    &marker,
                    &format!("opencl\t{scope}\tcl_ext_image_requirements_info\t1\n{marker}"),
                );
            }
            expected = expected
                .replace(
                    "CL_PLATFORM_EXTENSION_COUNT\t61\n",
                    "CL_PLATFORM_EXTENSION_COUNT\t62\n",
                )
                .replace("end\topencl\t164\n", "end\topencl\t166\n");
        }
        if api == "gles2" {
            let marker = "gles2\textension\tGL_EXT_shader_texture_lod\t1\n";
            expected = expected
                .replace(
                    marker,
                    &format!("{marker}gles2\textension\tGL_EXT_shader_texture_samples\t1\n"),
                )
                .replace("end\tgles2\t282\n", "end\tgles2\t283\n");
        }
        assert!(after == expected, "unexpected profile change {api}");
    }
    for (tool, tail) in [
        ("mixed", "checks=50 failures=0 packed=0"),
        ("copy", "checks=40 failures=0"),
        (
            "checks",
            "transfers=18 dimensions=10 mapped=1 events=5 failures=0",
        ),
    ] {
        let a = read(&format!("imsoft4/fixed.{tool}"));
        assert_eq!(a, read(&format!("imsoft4/repeat.{tool}")));
        assert!(a.trim_end().ends_with(tail));
    }
    println!("Receipts matched. Retained host-copy failures and indirect divisor limitation.");
}
