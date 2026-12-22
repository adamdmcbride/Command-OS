// SPDX-License-Identifier: MIT
// Build with rustc --test beside the selected, unmodified CPU reader.
// The test binary has no live client mode.
#[cfg(not(test))]
compile_error!("this software-only comparison requires rustc --test");
include!("point_read.rs");

#[test]
fn compare_zink() {
    let name = env!("WORKLOAD");
    let (kind, digest) = match name {
        "point" => ("POINT", "936cb519"),
        "index" => ("INDEX", "936cb519"),
        "store" => ("STORE", "0ce74f6b"),
        _ => panic!("unrecognized workload"),
    };
    let rows = draws();
    let renderer = "zink Vulkan 1.4(llvmpipe (LLVM 19.1.7, 128 bits) (MESA_LLVMPIPE))";
    for (suffix, api, version, language) in [
        ("gl", "gl46", "4.6 (Core Profile)", "4.60"),
        ("es", "es32", "OpenGL ES 3.2", "OpenGL ES GLSL ES 3.20"),
    ] {
        let expected = format!(
            "CONTEXT zink {api} renderer={renderer} version={version} Mesa 25.0.7-2+deb13u1 glsl={language}\n{rows}\
             {kind}_PASS zink {api} draws=121 pixels=123904 hash={digest}\n"
        );
        for n in [1, 2] {
            let path = format!("{name}.{suffix}.{n}");
            let out = read(&path, 8192).expect("missing output");
            assert_eq!(read(&format!("{path}.err"), 0).as_deref(), Some(""));
            assert_eq!(out, expected);
            assert!(verify("device", api, &out, "", "0\n", Some((1, 1, 2)), &rows).is_none());
            assert!(verify("reference", api, &out, "", "0\n", None, &rows).is_none());
        }
    }
}
