// SPDX-License-Identifier: MIT
// Exact ARM64 sliced software reference. No result for unsliced hardware.
use std::{env, fs, io::Read};
fn expected(es: bool, full: bool) -> String {
    let (profile, api) = if es {
        (
            "OpenGL ES 3.2 Mesa 26.2.8-1~bpo13+0~rpt1 OpenGL ES GLSL ES 3.20",
            "es",
        )
    } else {
        ("4.6 (Core Profile) Mesa 26.2.8-1~bpo13+0~rpt1 4.60", "gl")
    };
    let mut lines = format!(
        "PROFILE zink Vulkan 1.4(llvmpipe (LLVM 19.1.7, 128 bits) (MESA_LLVMPIPE)) {profile}\n"
    );
    for id in ["9122", "886c", "8e83", "886d", "8e86"] {
        lines += &format!("LIMIT {id} 128\n");
    }
    lines += "LIMIT 8c8a 64\n";
    if full {
        return lines;
    }
    for width in [15, 16, 17, 30, 31, 32, 15, -17i32] {
        let swap = i32::from(width < 0);
        let width = width.abs();
        for first in (0..width - 1).step_by(15) {
            let stride = 4 * (1 + (width - 1 - first).min(15));
            let words = 6 * stride;
            let mismatches = if first == 0 { swap * 48 } else { 0 };
            lines += &format!("CAPTURE width={width} first={first} stride={stride} primitives=2 words={words} guards=128 swap={swap} mismatches={mismatches}\n");
        }
    }
    lines + &format!("PASS {api} draws=28 words=4296 guards=1792 negative=1\n")
}
fn verify(root: &str, name: &str, expected: &str) -> Result<(), String> {
    let mut data = String::new();
    fs::File::open(format!("{root}/{name}"))
        .and_then(|f| f.take(16384).read_to_string(&mut data))
        .map_err(|e| format!("{name} {e}"))?;
    if data != expected {
        return Err(format!("Unexpected contents in {name}"));
    }
    Ok(())
}
fn main() -> Result<(), String> {
    let args: Vec<_> = env::args().collect();
    if args.len() != 2 {
        return Err("Expected one saved ARM64 output directory".into());
    }
    let root = &args[1];
    for api in ["gl", "es"] {
        let es = api == "es";
        verify(root, &format!("{api}.full"), &expected(es, true))?;
        verify(root, &format!("{api}.full.err"), "REFUSED 156 value>=128\n")?;
        for n in [1, 2] {
            verify(root, &format!("{api}.{n}.out"), &expected(es, false))?;
            verify(root, &format!("{api}.{n}.err"), "")?;
        }
    }
    println!(
        "SLICED_REFERENCE profiles=2 runs=4 draws=112 words=17184 guards=7168 single_record=held"
    );
    Ok(())
}
