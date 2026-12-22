//! Compare the physical Iris73 experiment with Iris69 Z and the original CTS.
//! A successful audit still requires the level 15 allocation failure.
#[path = "../iris72/check.rs"]
#[allow(dead_code)]
mod prior;
use prior::{cases, hardware, read, TARGET};
use std::{env, path::Path};

const RT: &str = include_str!("../iris67/tests/lists/rt.txt");
const VK: &str = include_str!("../iris67/tests/lists/vk.txt");

fn require(ok: bool, why: &str) -> Result<(), String> {
    if ok {
        Ok(())
    } else {
        Err(why.to_owned())
    }
}
fn icd(bits: u32) -> String {
    format!("lab73/a/graphics/lib{bits}/libcommand_hasvk27.so")
}
fn child(dir: &Path, bits: u32, code: u8, allow_idle: bool) -> Result<String, String> {
    let log = read(dir, "run.log")?;
    let guard = if allow_idle && prior::no_activity(&log) {
        5
    } else {
        code
    };
    require(
        read(dir, "exit.status")?.trim() == guard.to_string()
            && log.matches("library=").count() == 1
            && log.contains(&format!("/{} loaded=1 lvp=0 gl=0 ", icd(bits)))
            && log.contains(&format!(" exit={code} timed_stop=0 killed=0"))
            && log.contains(" thermal_stop=0")
            && log.contains(" target_rpm=6199"),
        &format!("child, driver or monitor failed in {}", dir.display()),
    )?;
    Ok(log)
}
fn run(root: &Path, group: &str, bits: u32) -> Result<(String, String), String> {
    let dir = root.join(format!("{group}-{bits}"));
    let sums = read(&dir, "bin.sums")?;
    let original = read(root, &format!("../../lab71/boundary-{bits}/bin.sums"))?;
    let build = read(root, "build.sums")?;
    let so = build
        .lines()
        .find_map(|s| s.strip_suffix(&format!("  hasvk{bits}.so")))
        .ok_or("missing ICD hash")?;
    let runner = original.lines().next().ok_or("missing original runner")?;
    let qpa = read(&dir, "results.qpa")?;
    require(
        sums == format!("{runner}\n{so}  libcommand_hasvk27.so\n")
            && qpa.contains("#sessionInfo vendorID 0x8086\n")
            && qpa.contains("#sessionInfo deviceID 0xa2e\n")
            && qpa.contains("vulkan-cts-1.4.7.1-0-g0d18b347943e5e843529a05c95220e27fe30c538")
            && !qpa.contains("Bounded replay")
            && qpa.trim_end().ends_with("#endSession"),
        &format!("unexpected executable or QPA {group}-{bits}"),
    )?;
    let log = child(&dir, bits, u8::from(group == "target"), group == "gate")?;
    Ok((log, qpa))
}
fn traced(root: &Path, bits: u32, group: &str, level: u32, status: &str) -> Result<(), String> {
    let (log, qpa) = run(root, group, bits)?;
    let id = TARGET.replace("level_15", &format!("level_{level}"));
    require(
        cases::verify(&id, &qpa)?.get(id.trim()).map(String::as_str) == Some(status),
        "incorrect case status",
    )?;
    let trace = prior::events(&log, bits)?;
    if status == "NotSupported" {
        require(
            trace.is_empty()
                && qpa.contains("Requires a higher supported 4 state subdivision level")
                && !qpa.contains("OpRayQueryInitializeKHR"),
            "unexpected gate",
        )?;
    } else {
        let original = read(root, &format!("../../lab72/{group}-{bits}/results.qpa"))?;
        let shader = prior::shader(&qpa)?;
        require(shader == prior::shader(&original)?, "different shader")?;
        let (input, output) = prior::sizes(level, shader)?;
        match status {
            "ResourceError" => {
                require(
                    qpa.contains("vk.createBuffer(")
                        && qpa.contains("VK_ERROR_OUT_OF_DEVICE_MEMORY"),
                    "wrong failure",
                )?;
                prior::rejected(&trace, input)?;
            }
            "Pass" => {
                prior::successful(&trace, input, output)?;
                hardware::verify(&log, &icd(bits), &["Test run totals:".into()])?;
            }
            _ => return Err("unrecognized status".into()),
        }
    }
    println!("{bits} level {level} {status}");
    Ok(())
}

// Compare the entire SIMD8 program, excluding headers containing process metadata.
// The CTS driver also builds helper kernels. Select only the matching loop.
fn programs(log: &str) -> Result<Vec<&str>, String> {
    log.split("SIMD8 shader:")
        .skip(1)
        .map(|s| {
            let (body, _) = s.split_once(" 1Q EOT };").ok_or("incomplete shader dump")?;
            require(!body.contains("Native code for"), "incomplete GPU program")?;
            Ok(body)
        })
        .collect()
}
fn split_code(code: &str, region: u32, level: u32) -> Result<(), String> {
    let ops = code.split_whitespace().collect::<Vec<_>>().join(" ");
    let low = region - 4;
    let mut tail = ops.as_str();
    let mut key = |s: &str| -> Result<(), String> {
        tail = tail
            .split_once(s)
            .ok_or_else(|| format!("missing instruction {s}"))?
            .1;
        Ok(())
    };
    key(&format!(
        "cmp.ge.f0.0(8) null<1>UD g78<8,8,1>UD 0x{:08x}UD",
        1u32 << (2 * level)
    ))?;
    key(&format!("shr(8) g85<1>UD g78<8,8,1>UD 0x{low:08x}UD"))?;
    key(&format!(
        "and(8) g87<1>UD g78<8,8,1>UD 0x{:08x}UD",
        (1u32 << low) - 1
    ))?;
    key("sel.l(8) g86<1>UD g85<8,8,1>UD 0x00000010UD")?;
    key("shl(8) g88<1>D g87<8,8,1>D 0x00000004UD")?;
    key("add(8) g89<1>D g86<8,8,1>D 4D")?;
    key("send(8)")?;
    if region == 30 {
        key("shr(8) g86<1>UD g78<8,8,1>UD 0x0000001cUD")?;
        key("and(8) g87<1>UD g78<8,8,1>UD 0x0fffffffUD")?;
        key("shl(8) g99<1>D g87<8,8,1>D 0x00000002UD")?;
    } else {
        key("mov(8) g86<1>UD g78.3<32,8,4>UB")?;
        key("and(8) g88<1>UD g78<8,8,1>UD 0x00ffffffUD")?;
        key("shl(8) g99<1>D g88<8,8,1>D 0x00000002UD")?;
    }
    key("add(8) g78<1>D g78<8,8,1>D 1024D")
}
fn pipeline_log(log: &str, bits: u32) -> Result<(), String> {
    require(
        log.contains(&format!("abi={bits} gpu=8086:0a2e\n"))
            && !log.contains("iris72 ")
            && log.matches("pipeline_created=").count() == 3,
        "pipeline record",
    )?;
    for level in 13..=15 {
        require(
            log.contains(&format!(
                "/shaders/{level}.spv words=502 pipeline_created=1 dispatch=0\n"
            )),
            "pipeline stage",
        )?;
    }
    Ok(())
}
fn compiler(root: &Path, bits: u32) -> Result<(), String> {
    let phys = child(&root.join(format!("compiler-{bits}")), bits, 0, true)?;
    pipeline_log(&phys, bits)?;
    let edge = read(root, &format!("edge-{bits}/run.log"))?;
    for region in [26, 30] {
        let base = root.join(format!("sim{region}"));
        let summary = read(&base, "compile.log")?;
        require(
            summary.starts_with("M5 QEMU x86_64 Mesa intel_stub_gpu offline compiler only\n"),
            "unknown compiler source",
        )?;
        pipeline_log(&summary, 64)?;
        let m5 = read(&base, "compiler.txt")?;
        let expected = programs(&m5)?;
        require(expected.len() == 3, "missing M5 shader")?;
        for (j, prog) in expected.iter().enumerate() {
            split_code(prog, region, 13 + j as u32)?;
        }
        if region == 30 {
            require(
                programs(&phys)? == expected,
                "compile probe did not match M5 code",
            )?;
        } else {
            require(
                programs(&edge)? == expected[..1],
                "level 13 hardware dispatch did not match M5 code",
            )?;
        }
    }
    println!("{bits} level 13 executed, levels 14 and 15 compiled only");
    Ok(())
}

fn regressions(root: &Path, bits: u32) -> Result<(), String> {
    let mut vk_passes = std::collections::BTreeSet::new();
    for (suite, list, passes) in [("rt", RT, 65), ("vk", VK, 266), ("vk1", VK, 273)] {
        let group = if suite == "rt" {
            suite.to_owned()
        } else {
            format!("repeat-{suite}")
        };
        let (log, qpa) = run(root, &group, bits)?;
        let old = root.join(format!("../../z69-{suite}{bits}"));
        let prior = cases::verify(list, &read(&old, "results.qpa")?)?;
        let actual = cases::verify(list, &qpa)?;
        require(
            read(root, &format!("{group}-{bits}/list.txt"))? == list
                && actual == prior
                && actual.values().filter(|s| s.as_str() == "Pass").count() == passes
                && actual
                    .values()
                    .all(|s| matches!(s.as_str(), "Pass" | "NotSupported"))
                && (suite != "rt"
                    || actual.get(TARGET.trim()).map(String::as_str) == Some("NotSupported")),
            &format!("different {suite} results on {bits}"),
        )?;
        hardware::verify(&log, &icd(bits), &["Test run totals:".into()])?;
        println!("{bits} {suite} {passes}/{} unchanged", actual.len());
        if suite != "rt" {
            for (id, result) in actual {
                if result == "Pass" {
                    vk_passes.insert(id);
                }
            }
        }
    }
    require(
        vk_passes.len() == 277,
        "uncovered Vulkan cases across both revisions",
    )
}

fn boundary(root: &Path, bits: u32) -> Result<(), String> {
    let mut uuids = Vec::new();
    for region in [0, 26] {
        let log = child(&root.join(format!("spread{region}-{bits}")), bits, 0, false)?;
        let code = if region == 0 {
            "SIMD16 shader: 43 instructions. 0 loops."
        } else {
            "SIMD16 shader: 91 instructions. 2 loops."
        };
        let pass = "PASS lanes=80 stride_in=16 stride_out=4 offset=4096 checked_words=33556496 dispatches=8192";
        hardware::verify(&log, &icd(bits), &[pass.into(), code.into()])?;
        let prefix = format!("abi={bits} gpu=8086:0a2e maxStorageBufferRange=1073741824 uuid=");
        let uuid = log
            .lines()
            .find_map(|s| s.strip_prefix(&prefix))
            .ok_or("missing cache UUID")?;
        require(
            uuid.len() == 32 && uuid.bytes().all(|c| c.is_ascii_hexdigit()),
            "bad UUID",
        )?;
        uuids.push(uuid.to_owned());
    }
    require(uuids[0] != uuids[1], "cache collision")?;
    let d = root.join(format!("project26-{bits}"));
    let log = child(&d, bits, 0, false)?;
    hardware::verify(
        &log,
        &icd(bits),
        &[
            format!("cacheUUID={}", uuids[1]),
            "PASS 200 frames, 13107200 pixels, 13107200 fill words,".into(),
            "hash a3c2b1aa51212b25".into(),
        ],
    )?;
    require(
        read(root, "project.sums")? == read(root, "../../lab72/project.sums")?
            && read(&d, "shader.sums")?
                == read(root, &format!("../../lab72/project-{bits}/shader.sums"))?,
        "Project 4 binaries or shader digests changed",
    )?;
    println!("{bits} all boundary checks and 200 Project 4 frames passed");
    Ok(())
}

// A pure property query can start and finish between samples. Require the
// loader's init and fini records for this exact ICD in the same process.
// This check is never used for a rendering or compilation result.
fn query_loader(log: &str, bits: u32) -> Result<(), String> {
    let mut lines = log
        .lines()
        .filter(|s| s.contains("calling init: ") && s.contains("libcommand_hasvk"));
    let first = lines.next().ok_or("missing ICD init")?;
    let (pid, path) = first
        .trim()
        .split_once(":\tcalling init: ")
        .ok_or("invalid ICD init")?;
    require(
        lines.next().is_none()
            && pid.parse::<u32>().is_ok()
            && path.ends_with(&format!("/{}", icd(bits)))
            && log
                .lines()
                .any(|l| l.trim() == format!("{pid}:\tcalling fini: {path} [0]"))
            && log.contains(&format!("library={path} loaded=0 lvp=0 gl=0 i915_ns=0 "))
            && log.contains(" active_samples=0\n")
            && log.contains(" exit=0 timed_stop=0 killed=0")
            && log.contains(" thermal_stop=0")
            && !log.contains("libvulkan_lvp"),
        "incomplete loader record",
    )
}
fn limits(root: &Path, bits: u32) -> Result<(), String> {
    for (profile, level) in [("regular", 12), ("extended", 15)] {
        let dir = root.join(format!("info-{profile}-{bits}"));
        let log = read(&dir, "run.log")?;
        query_loader(&log, bits)?;
        require(
            read(&dir, "exit.status")?.trim() == "5",
            "expected query-only status",
        )?;
        let report = read(&dir, "reported")?;
        let original = read(root, &format!("../../lab71/{profile}-{bits}/run.log"))?;
        require(report==original && log.contains(&report)
            && report.contains(&format!("bits={bits} rays=1073741824 "))
            && report.contains(&format!("map4={level} maxBufferSize=1073741824 maxStorageBufferRange=1073741824"))
            && report.contains("indexing_extension=0 shader64BitIndexing=0")
            && report.contains("level=15 origins=17179869184 modes=4294967296 origin_fits_buffer=0 origin_fits_range=0 origin_fits_allocation=0"),
            "unexpected level 15 limits")?;
    }
    Ok(())
}

fn main() -> Result<(), String> {
    let args: Vec<_> = env::args_os().collect();
    require(args.len() == 2, "usage: check IRIS67_EVIDENCE")?;
    let root = Path::new(&args[1]).join("lab73/a");
    for bits in [64, 32] {
        let view = read(&root, &format!("../views/view{bits}.log"))?;
        require(
            view.trim() == format!("abi={bits} view_checks=16417 last_byte=17179869183 dispatch=0"),
            "unexpected range results",
        )?;
        traced(&root, bits, "edge", 13, "Pass")?;
        traced(&root, bits, "gate", 15, "NotSupported")?;
        compiler(&root, bits)?;
        boundary(&root, bits)?;
        regressions(&root, bits)?;
    }
    traced(&root, 64, "target", 15, "ResourceError")?;
    for bits in [64, 32] {
        limits(&root, bits)?;
    }
    println!("Iris73 records verified. Level 15 stops before dispatch.");
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn query_requires_one_driver_and_process() {
        let path = format!("/root/{}", icd(64));
        let log = format!("2:\tcalling init: {path}\n2:\tcalling fini: {path} [0]\ni915 active_samples=0\nlibrary={path} loaded=0 lvp=0 gl=0 i915_ns=0 samples=1 exit=0 timed_stop=0 killed=0\nmax thermal_stop=0\n");
        assert!(query_loader(&log, 64).is_ok());
        assert!(query_loader(&log, 32).is_err());
        assert!(query_loader(&log.repeat(2), 64).is_err());
        assert!(query_loader(&log.replace("2:\tcalling fini", "3:\tcalling fini"), 64).is_err());
    }
    #[test]
    fn truncated_listing() {
        assert!(programs("SIMD8 shader: bad").is_err());
        assert!(programs("SIMD8 shader: bad Native code for shader 1Q EOT };").is_err());
    }
    #[test]
    fn no_single_surface() {
        assert!(split_code("shl(8) g88<1>D g78<8,8,1>D 0x00000004UD", 30, 15).is_err());
    }
    #[test]
    fn pipeline_dispatch_disallowed() {
        let mut log = String::from("abi=32 gpu=8086:0a2e\n");
        for level in 13..=15 {
            log.push_str(&format!(
                "/shaders/{level}.spv words=502 pipeline_created=1 dispatch=0\n"
            ));
        }
        assert!(pipeline_log(&log, 32).is_ok());
        assert!(pipeline_log(&log.replace("dispatch=0", "dispatch=1"), 32).is_err());
    }
}
