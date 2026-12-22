//! Check a trace against the corresponding uninstrumented Iris71 records.
//! Verification success includes two expected buffer failures.
#[path = "../iris67/cases.rs"]
#[allow(dead_code)]
pub(crate) mod cases;
#[path = "../iris68/verify.rs"]
#[allow(dead_code)]
pub(crate) mod hardware;
use std::{env, fs, path::Path};

pub(crate) const TARGET: &str = include_str!("../iris69/tests/sweep-skips.txt");

pub(crate) fn read(root: &Path, name: &str) -> Result<String, String> {
    let path = root.join(name);
    fs::read_to_string(&path).map_err(|e| format!("{}: {e}", path.display()))
}

pub(crate) fn shader(qpa: &str) -> Result<&str, String> {
    const BEGIN: &str = "<SpirVAssemblySource>";
    const END: &str = "</SpirVAssemblySource>";
    if qpa.matches(BEGIN).count() != 1 || qpa.matches(END).count() != 1 {
        return Err("expected one assembly listing".into());
    }
    let (_, tail) = qpa.split_once(BEGIN).unwrap();
    tail.split_once(END)
        .map(|(s, _)| s)
        .ok_or_else(|| "invalid SPIR-V record".into())
}

// These local IDs describe the pinned CTS build only. Compare the whole listing
// to the previous run as well, so the loop, traversal and flag bits stay intact.
pub(crate) fn sizes(level: u32, text: &str) -> Result<(u64, u64), String> {
    if !(13..=15).contains(&level) {
        return Err("unexpected level".into());
    }
    let rays = 1u64 << (level * 2);
    let required = [
        "OpExecutionMode %4 LocalSize 128 1 1",
        "OpDecorate %30 ArrayStride 16",
        "OpDecorate %33 Binding 1",
        "OpDecorate %75 ArrayStride 4",
        "OpDecorate %78 Binding 2",
        &format!("%22 = OpConstant %6 {rays}"),
        "%49 = OpConstant %6 1024",
        "%24 = OpULessThan %23 %21 %22",
        "%38 = OpAccessChain %37 %33 %35 %36",
        "%82 = OpAccessChain %81 %78 %35 %79",
        "%84 = OpIAdd %6 %83 %49",
        "OpRayQueryInitializeKHR %44 %48 %49 %50 %51 %52 %54 %55",
    ];
    if text.contains("Shader64BitIndexingEXT")
        || required
            .iter()
            .any(|line| !text.lines().any(|s| s == *line))
    {
        return Err("shader access pattern changed".into());
    }
    Ok((rays * 16, rays * 4))
}

// watch.cpp keeps the child's status in the library record. Its own status
// is 5 on a clean, mapped, non-rendering probe without active i915 samples.
pub(crate) fn no_activity(log: &str) -> bool {
    log.contains(" active_samples=0\n")
        && log.contains(" i915_ns=0 ")
        && log.contains(" loaded=1 lvp=0 gl=0 ")
        && log.contains(" exit=0 timed_stop=0 killed=0")
}

fn verify(
    root: &Path,
    baseline: &Path,
    group: &str,
    previous: &str,
    bits: u32,
    level: u32,
    status: &str,
) -> Result<(), String> {
    let name = format!("{group}-{bits}");
    let dir = root.join(&name);
    let id = TARGET.replace("level_15", &format!("level_{level}"));
    let qpa = read(&dir, "results.qpa")?;
    let log = read(&dir, "run.log")?;
    let code = if status == "ResourceError" { "1" } else { "0" };
    let watch_code = if status == "NotSupported" && no_activity(&log) {
        "5"
    } else {
        code
    };
    let driver = format!("lab69/z/graphics/lib{bits}/libcommand_hasvk27.so");
    if read(&dir, "bin.sums")? != read(baseline, &format!("boundary-{bits}/bin.sums"))?
        || read(&dir, "exit.status")?.trim() != watch_code
        || !log.contains(&format!("/{driver} loaded=1 lvp=0 gl=0"))
        || !log.contains(&format!("exit={code} timed_stop=0 killed=0"))
        || !log.contains("thermal_stop=0")
        || !qpa.contains("#sessionInfo vendorID 0x8086\n")
        || !qpa.contains("#sessionInfo deviceID 0xa2e\n")
        || !qpa.trim_end().ends_with("#endSession")
        || !qpa.contains("vulkan-cts-1.4.7.1-0-g0d18b347943e5e843529a05c95220e27fe30c538")
        || qpa.contains("Bounded replay")
        || cases::verify(&id, &qpa)?.get(id.trim()).map(String::as_str) != Some(status)
    {
        return Err(format!("wrong case, process, binaries or result in {name}"));
    }
    let trace = events(&log, bits)?;
    if status == "NotSupported" {
        if !trace.is_empty()
            || !qpa.contains("Requires a higher supported 4 state subdivision level")
            || qpa.contains("OpRayQueryInitializeKHR")
        {
            return Err(format!("unexpected support gate in {name}"));
        }
    } else {
        let original = read(baseline, &format!("{previous}-{bits}/results.qpa"))?;
        let body = shader(&qpa)?;
        if body != shader(&original)? {
            return Err(format!("shader drift in {name}"));
        }
        let (origins, modes) = sizes(level, body)?;
        if status == "Pass" {
            hardware::verify(&log, &driver, &["Test run totals:".into()])?;
            successful(&trace, origins, modes)?;
        } else {
            if !qpa.contains("vk.createBuffer(") || !qpa.contains("VK_ERROR_OUT_OF_DEVICE_MEMORY") {
                return Err(format!("unexpected CTS error in {name}"));
            }
            rejected(&trace, origins)?;
        }
    }
    println!("{name} level {level} {status}");
    Ok(())
}

fn main() -> Result<(), String> {
    let args: Vec<_> = env::args_os().collect();
    if args.len() != 3 {
        return Err("usage: check LAB72 LAB71".into());
    }
    let root = Path::new(&args[1]);
    let old = Path::new(&args[2]);
    offline(root)?;
    checkpoint(root)?;
    for bits in [64, 32] {
        physical_compiler(root, bits)?;
        verify(root, old, "gate", "standard", bits, 15, "NotSupported")?;
        verify(root, old, "edge", "boundary", bits, 13, "Pass")?;
        let game = root.join(format!("project-{bits}"));
        if read(&game, "exit.status")?.trim() != "0"
            || read(&game, "shader.sums")? != read(old, &format!("project-{bits}/shader.sums"))?
            || read(root, "project.sums")? != read(old, "project.sums")?
        {
            return Err(format!("Project 4 files changed on {bits}"));
        }
        hardware::verify(
            &read(&game, "run.log")?,
            &format!("lab69/z/graphics/lib{bits}/libcommand_hasvk27.so"),
            &[
                "PASS 200 frames, 13107200 pixels, 13107200 fill words,".into(),
                "hash a3c2b1aa51212b25".into(),
            ],
        )?;
        println!("Project 4 {bits} passed");
    }
    verify(root, old, "over", "over", 64, 14, "ResourceError")?;
    verify(root, old, "target", "larger", 64, 15, "ResourceError")?;
    println!("Level 15 remains unresolved.");
    Ok(())
}

pub(crate) fn events(log: &str, bits: u32) -> Result<Vec<&str>, String> {
    let instance = format!("instance abi={bits}");
    let mut seen = false;
    let mut trace = Vec::new();
    for event in log.lines().filter_map(|l| l.strip_prefix("iris72 ")) {
        if event == instance {
            seen = true;
        } else if !seen || event.starts_with("instance ") {
            return Err("missing or wrong ABI before API call".into());
        } else {
            trace.push(event);
        }
    }
    if !seen {
        return Err("no API trace".into());
    }
    Ok(trace)
}

pub(crate) fn rejected(trace: &[&str], origins: u64) -> Result<(), String> {
    let (last, prefix) = trace.split_last().ok_or("no allocation event")?;
    let failure = format!("buffer bytes={origins} usage=32 rc=-2");
    let map_bytes = origins / 64;
    let setup = [
        format!("buffer bytes={} usage=8519680 rc=0", map_bytes + 1024),
        format!("buffer bytes={} usage=16908288 rc=0", map_bytes + 256),
        format!("buffer bytes={} usage=1179648 rc=0", map_bytes + 160),
    ];
    if *last != failure || prefix != setup {
        return Err(format!(
            "expected only a rejected {origins} byte storage buffer after setup, saw {trace:?}"
        ));
    }
    Ok(())
}
pub(crate) fn successful(trace: &[&str], origins: u64, modes: u64) -> Result<(), String> {
    let expected = [
        &format!("buffer bytes={origins} usage=32 rc=0")[..],
        &format!("buffer bytes={modes} usage=32 rc=0"),
        "storage binding=1 offset=0 whole=1",
        "storage binding=2 offset=0 whole=1",
        "dispatch groups=8,1,1",
        "submit count=1 rc=0",
    ];
    if trace != expected {
        return Err(format!(
            "expected one complete level-13 dispatch, saw {trace:?}"
        ));
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn missing_layer_or_mixed_abi() {
        for log in [
            "",
            "iris72 instance abi=32",
            "iris72 instance abi=64\niris72 instance abi=32",
        ] {
            assert!(events(log, 64).is_err());
        }
    }
    #[test]
    fn precise_failure_boundary() {
        let stop = "buffer bytes=17179869184 usage=32 rc=-2";
        let setup = [
            "buffer bytes=268436480 usage=8519680 rc=0",
            "buffer bytes=268435712 usage=16908288 rc=0",
            "buffer bytes=268435616 usage=1179648 rc=0",
            stop,
        ];
        assert!(rejected(&setup, 16 << 30).is_ok());
        assert!(rejected(&setup[..3], 16 << 30).is_err());
        assert!(rejected(&[stop], 16 << 30).is_err());
        for other in ["dispatch groups=8,1,1", "submit count=1 rc=0", stop] {
            assert!(rejected(&[other, stop], 16 << 30).is_err());
            assert!(rejected(&[stop, other], 16 << 30).is_err());
        }
        assert!(rejected(&[stop], 4 << 30).is_err());
        assert!(rejected(&["buffer bytes=17179869184 usage=32 rc=-1"], 16 << 30).is_err());
    }
    #[test]
    fn no_truncated_or_repeated_shader() {
        let s = "<SpirVAssemblySource>example</SpirVAssemblySource>";
        assert_eq!(shader(s), Ok("example"));
        assert!(shader(&s.repeat(2)).is_err());
        assert!(shader(&s[..s.len() - 1]).is_err());
    }
    #[test]
    fn require_the_entire_submission() {
        let mut events = vec![
            "buffer bytes=1073741824 usage=32 rc=0",
            "buffer bytes=268435456 usage=32 rc=0",
            "storage binding=1 offset=0 whole=1",
            "storage binding=2 offset=0 whole=1",
            "dispatch groups=8,1,1",
            "submit count=1 rc=0",
        ];
        assert!(successful(&events, 1 << 30, 1 << 28).is_ok());
        events.pop();
        assert!(successful(&events, 1 << 30, 1 << 28).is_err());
    }
}

// This is a check on the specific offline HasVK build, not an instruction decoder.
// Require the loop bound, the 32-bit byte-address calculation and the surface
// read using that same register in order for all three compiles.
fn codegen(log: &str) -> Result<(), String> {
    let sections: Vec<_> = log
        .split("Native code for unnamed compute shader")
        .skip(1)
        .collect();
    if sections.len() != 3 {
        return Err("need three compiler listings".into());
    }
    for (index, section) in sections.iter().enumerate() {
        let rays = 1u64 << (26 + 2 * index);
        let bound = format!("cmp.ge.f0.0(8) null<1>UD g76<8,8,1>UD 0x{rays:08x}UD");
        let mut lines = section
            .lines()
            .map(|l| l.split_whitespace().collect::<Vec<_>>().join(" "));
        for prefix in [
            "SIMD8 shader:",
            &bound,
            "shl(8) g83<1>D g76<8,8,1>D 0x00000004UD",
            "send(8) g3<1>UW g83<8,8,1>UD 0x02306802",
            "dp data 1 MsgDesc: (untyped surface read, Surface = 2, SIMD8,",
            "shl(8) g36<1>D g76<8,8,1>D 0x00000002UD",
            "send(8) null<1>UW g36<8,8,1>UD 0x04026e03",
            "dp data 1 MsgDesc: (DC untyped surface write, Surface = 3, SIMD8,",
            "add(8) g76<1>D g76<8,8,1>D 1024D",
        ] {
            if !lines.any(|l| l.starts_with(prefix)) {
                return Err(format!("missing level {} instruction {prefix}", 13 + index));
            }
        }
        println!(
            "M5 offline level {} reads {rays} origins with {} distinct 32-bit start offsets",
            13 + index,
            rays.min(1 << 28)
        );
    }
    Ok(())
}
fn offline(root: &Path) -> Result<(), String> {
    let listing = read(root, "offline/compiler.txt")?;
    codegen(&listing)?;
    let validated = read(root, "validation.log")?;
    let log = read(root, "offline/compile.log")?;
    if !log.starts_with(
        "M5 QEMU x86_64 Mesa intel_stub_gpu offline compiler only\nabi=64 gpu=8086:0a2e\n",
    ) || log.lines().count() != 5
        || validated.lines().count() != 3
    {
        return Err("missing M5 compiler header or records".into());
    }
    for level in 13..=15 {
        if !validated
            .lines()
            .any(|s| s == format!("shaders/{level}.spv words=502 validated=1 same_instructions=1"))
            || !log.lines().any(|s| {
                s == format!("../shaders/{level}.spv words=502 pipeline_created=1 dispatch=0")
            })
        {
            return Err(format!("missing level {level} validation"));
        }
    }
    Ok(())
}
#[cfg(test)]
mod addressing {
    #[test]
    fn stride_wraps_at_four_gibibytes() {
        let offset = |ray: u32| ray.wrapping_shl(4);
        let last = (1u32 << 30) - 1;
        assert_eq!(offset((1 << 28) - 1), 0xfffffff0);
        assert_eq!(offset(1 << 28), offset(0));
        assert_eq!(last.checked_mul(4), Some(0xfffffffc));
        assert_eq!(last.checked_mul(16), None);
        for quarter in 0..4 {
            assert_eq!(offset(quarter << 28), 0);
            assert_eq!(offset((quarter << 28) + 1), 16);
        }
    }
}

fn checkpoint(root: &Path) -> Result<(), String> {
    let dir = root.join("regular-64");
    let log = read(&dir, "run.log")?;
    if read(&dir, "exit.status")?.trim() != "143"
        || !log.contains("Stop for disk reserve or cancel request")
        || !log.contains("loaded=0 lvp=0 gl=0")
        || !log.contains("exit=143 timed_stop=1 killed=0")
        || dir.join("results.qpa").exists()
    {
        return Err("expected a stopped preflight with no CTS result".into());
    }
    Ok(())
}
fn physical_compiler(root: &Path, bits: u32) -> Result<(), String> {
    let dir = root.join(format!("compiler-{bits}"));
    let log = read(&dir, "run.log")?;
    if read(&dir, "exit.status")?.trim() != "5"
        || !no_activity(&log)
        || !log.contains(&format!(
            "lab69/z/graphics/lib{bits}/libcommand_hasvk27.so loaded=1 lvp=0 gl=0"
        ))
        || !log.contains("exit=0 timed_stop=0 killed=0")
        || !log.contains("thermal_stop=0")
        || !log.contains(&format!("abi={bits} gpu=8086:0a2e\n"))
        || log.matches("pipeline_created=").count() != 3
        || log.contains("iris72 ")
    {
        return Err(format!("missing uninstrumented compile probe for {bits}"));
    }
    for level in 13..=15 {
        if !log
            .lines()
            .any(|l| l == format!("../shaders/{level}.spv words=502 pipeline_created=1 dispatch=0"))
        {
            return Err(format!("missing compiler result on {bits} for {level}"));
        }
    }
    if native_code(&log)? != native_code(&read(root, "offline/compiler.txt")?)? {
        return Err(format!("physical {bits} compiler output differs from M5"));
    }
    println!("Iris {bits} pipelines 13 through 15 created, no dispatch");
    Ok(())
}

fn native_code(log: &str) -> Result<Vec<&str>, String> {
    let mut out = Vec::new();
    for section in log.split("Native code for unnamed compute shader").skip(1) {
        let (_, code) = section
            .split_once("SIMD8 shader:")
            .ok_or("missing SIMD8 listing")?;
        let (instructions, _) = code
            .split_once(" 1Q EOT };")
            .ok_or("unterminated GPU listing")?;
        if !instructions.starts_with(" 968 instructions.")
            || instructions.contains("Native code for")
        {
            return Err("unexpected native program".into());
        }
        out.push(instructions);
    }
    if out.len() != 3 {
        return Err("wrong number of native programs".into());
    }
    Ok(out)
}
#[cfg(test)]
mod native_tests {
    use super::*;
    #[test]
    fn reject_missing_end_of_thread() {
        let ok =
            "Native code for unnamed compute shader\nSIMD8 shader: 968 instructions. x 1Q EOT };";
        assert_eq!(native_code(&ok.repeat(3)).unwrap().len(), 3);
        assert!(native_code(&ok.repeat(2)).is_err());
        assert!(native_code(&ok.repeat(3).replace("EOT", "")).is_err());
    }
}
