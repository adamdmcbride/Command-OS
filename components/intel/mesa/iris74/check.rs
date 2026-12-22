//! Compare the physical Iris74 experiment with Iris69 Z and the original CTS.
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
    format!("lab74/a/graphics/lib{bits}/libcommand_hasvk27.so")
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
                require(
                    !log.contains("hasvk resident"),
                    "unexpected backing before failed creation",
                )?;
            }
            "Pass" => {
                prior::successful(&trace, input, output)?;
                backing(&log, input, output)?;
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
fn regressions(root: &Path, bits: u32) -> Result<(), String> {
    let mut vk_passes = std::collections::BTreeSet::new();
    for (suite, list, passes) in [("rt", RT, 65), ("vk", VK, 266), ("vk1", VK, 273)] {
        let group = format!("reg-{suite}");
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

fn backing(log: &str, a: u64, b: u64) -> Result<(), String> {
    let events: Vec<_> = log
        .lines()
        .filter_map(|s| s.strip_prefix("hasvk resident "))
        .collect();
    require(
        events
            == [
                format!("acquire bytes={a}"),
                format!("acquire bytes={b}"),
                "release".into(),
                "release".into(),
            ],
        "backing lifetime",
    )
}
fn row(log: &str, prefix: &str, want: &[String]) -> Result<(), String> {
    let mut actual = log.lines().filter(|s| s.starts_with(prefix));
    for expected in want {
        require(
            actual.next() == Some(expected.as_str()),
            &format!("missing or reordered {expected}"),
        )?;
    }
    require(actual.next().is_none(), &format!("extra {prefix}"))
}

fn controls(root: &Path, bits: u32) -> Result<(), String> {
    let compiler = child(&root.join(format!("compiler-{bits}")), bits, 0, true)?;
    pipeline_log(&compiler, bits)?;
    for (group, n) in [("compiler", 3), ("edge", 1)] {
        let prev = read(root, &format!("../../lab73/a/{group}-{bits}/run.log"))?;
        let current = read(root, &format!("{group}-{bits}/run.log"))?;
        let code = programs(&current)?;
        require(
            code.len() == n && code == programs(&prev)?,
            "native shader changed",
        )?;
    }
    let log = child(&root.join(format!("spread26-{bits}")), bits, 0, false)?;
    hardware::verify(&log,&icd(bits),&[
        "PASS lanes=80 stride_in=16 stride_out=4 offset=4096 checked_words=33556496 dispatches=8192".into(),
        "SIMD16 shader: 91 instructions. 2 loops.".into()])?;
    backing(&log, 134230016, 134230016)?;
    let prefix = format!("abi={bits} gpu=8086:0a2e maxStorageBufferRange=1073741824 uuid=");
    let uuid = log
        .lines()
        .find_map(|s| s.strip_prefix(&prefix))
        .ok_or("missing uuid")?;
    require(
        uuid.len() == 32 && uuid.bytes().all(|c| c.is_ascii_hexdigit()),
        "bad UUID",
    )?;
    let d = root.join(format!("project26-{bits}"));
    let log = child(&d, bits, 0, false)?;
    hardware::verify(&log,&icd(bits),&[
        format!("cacheUUID={uuid}"),
        format!("PASS 200 frames, 13107200 pixels, 13107200 fill words, FMA differences {} hash a3c2b1aa51212b25", if bits==64 {240}else{0}),
    ])?;
    require(
        read(root, "project.sums")? == read(root, "../../lab72/project.sums")?
            && read(&d, "shader.sums")?
                == read(root, &format!("../../lab72/project-{bits}/shader.sums"))?,
        "Project 4 changed",
    )?;
    println!("{bits} native code matched, 8192 scatter dispatches and 200 Project 4 frames passed");
    Ok(())
}
fn windows(root: &Path, bits: u32) -> Result<(), String> {
    let failure = read(root, &format!("../failure/check{bits}.log"))?;
    let expected =
        format!("PASS simulated abi={bits} pin_failures=8 submit_failures=3 timeout=1 lost=1");
    require(failure.trim() == expected, "simulated rollback checks")?;
    let store = read(root, &format!("../store/check{bits}.log"))?;
    require(
        store.trim() == format!("PASS store abi={bits} memfd=1 disk=1 checks=99046"),
        "host checks",
    )?;
    for (mode, full, count) in [("sample", 0, 6291456), ("full", 1, 1073741824)] {
        let log = child(&root.join(format!("{mode}-{bits}")), bits, 0, false)?;
        let msg = format!("PASS residency abi={bits} full={full} checked={count} resident=0");
        let expected = (1..=8 * full)
            .map(|i| format!("verified_windows={}", i * 128))
            .collect::<Vec<_>>();
        row(&log, "verified_windows=", &expected)?;
        row(&log, "PASS ", std::slice::from_ref(&msg))?;
        hardware::verify(&log,&icd(bits),&[
            format!("abi={bits} gpu=8086:0a2e maxStorageBufferRange=1073741824"),
            "reloaded=6 last_input_byte=17179869183 last_output_byte=4294967295 budget=20971520".into(),msg])?;
    }
    println!("{bits} simulated error paths, host store, reverse reload and 1024 arithmetic windows passed");
    Ok(())
}
fn tiled(root: &Path, bits: u32) -> Result<(), String> {
    for level in [10, 15] {
        let log = child(&root.join(format!("again{level}-{bits}")), bits, 0, false)?;
        let rays = 1u64 << (2 * level);
        let tiles = rays >> 20;
        hardware::verify(
            &log,
            &icd(bits),
            &[
                "Iris(R) Graphics 5100".into(),
                "maxStorageBufferRange=1073741824 max4=15".into(),
                format!("level={level} map_bytes={}", rays / 4 + 256),
                "BLAS primitives=1".into(),
                "TLAS primitives=2".into(),
                "control=1 hits=0 miss=1048576".into(),
                "control=2 hits=524288 miss=524288".into(),
                format!("PASS tiled level={level} first=0 tiles={tiles} checked={rays}"),
            ],
        )?;
        let mut prev = 0.;
        let mut n = 0;
        for line in log
            .lines()
            .filter_map(|s| s.strip_prefix("verified_tiles="))
        {
            let (id, t) = line.split_once(" gpu_ms=").ok_or("tile time missing")?;
            let ms = t.parse::<f64>().map_err(|_| "tile time invalid")?;
            n += 64;
            require(
                ms.is_finite() && ms > prev && id == n.to_string(),
                "tile sequence",
            )?;
            prev = ms;
        }
        require(n == tiles / 64 * 64, "incomplete tiles")?;
    }
    println!("{bits} independent Iris69 tile checks passed");
    Ok(())
}
// Reassembly reads the original level 12 record. Compare the full listing
// against the recorded level 15 one, allowing only the numeric loop bound.
fn source(root: &Path, bits: u32) -> Result<(), String> {
    let (log, qpa) = run(root, "twelve", bits)?;
    let id = TARGET.replace("level_15", "level_12");
    let target = read(root, "target-64/results.qpa")?;
    let assembly = prior::shader(&target)?;
    let stmt = "%22 = OpConstant %6 1073741824\n";
    let original = read(root, "../paged/twelve.qpa")?;
    require(
        assembly.matches(stmt).count() == 1
            && prior::shader(&qpa)? == assembly.replace(stmt, "%22 = OpConstant %6 16777216\n")
            && prior::shader(&qpa)? == prior::shader(&original)?
            && (bits != 64 || original == qpa)
            && read(root, "twelve.txt")? == id
            && cases::verify(&id, &qpa)?.get(id.trim()).map(String::as_str) == Some("Pass")
            && read(root, "../paged/validation.log")?.trim()
                == "12.spv words=502 validated=1 same_instructions=1",
        "unexpected shader or source for the windowed workload",
    )?;
    prior::successful(&prior::events(&log, bits)?, 1 << 28, 1 << 26)?;
    backing(&log, 1 << 28, 1 << 26)?;
    hardware::verify(&log, &icd(bits), &["Test run totals:".into()])?;
    println!("{bits} unchanged level 12 passed, source instructions verified");
    Ok(())
}
fn page_rows(log: &str, bits: u32, n: u32) -> Result<(), String> {
    let mut expected = vec!["part=63 control=1 hits=8388608 miss=8388608 resident=0".into()];
    for i in 0..n {
        expected.push(format!(
            "part={} control=0 hits=16777216 miss=0 resident=0",
            63 - i
        ));
    }
    let end = format!(
        "PASS paged abi={bits} map=15 seed=1614676838 shader=12 parts={n} checked={}",
        u64::from(n) << 24
    );
    expected.push(end);
    let actual = log
        .lines()
        .filter(|s| s.starts_with("part=") || s.starts_with("PASS "))
        .collect::<Vec<_>>();
    require(
        actual == expected,
        "incomplete ray checks, wrong control or order",
    )
}
fn paged(root: &Path, bits: u32) -> Result<(), String> {
    let module = |d: &Path| {
        std::fs::read(d.join("12.spv")).map_err(|e| format!("{}/12.spv: {e}", d.display()))
    };
    let spv = module(&root.join("../paged"))?;
    require(spv.len() == 502 * 4, "incorrect SPIR-V size")?;
    for (mode, n) in [("sample", 1), ("full", 64)] {
        let d = root.join(format!("paged-{mode}-{bits}"));
        require(module(&d)? == spv, "shader mismatch")?;
        let log = child(&d, bits, 0, false)?;
        page_rows(&log, bits, n)?;
        hardware::verify(
            &log,
            &icd(bits),
            &[
                "Iris(R) Graphics 5100".into(),
                "maxStorageBufferRange=1073741824 max4=15".into(),
                "level=15 map_bytes=268435712".into(),
                "BLAS primitives=1".into(),
                "TLAS primitives=1".into(),
            ],
        )?;
    }
    println!("{bits} independent paged level 15 data passed using 64 level 12 dispatches");
    Ok(())
}
fn main() -> Result<(), String> {
    let args: Vec<_> = env::args_os().collect();
    require(args.len() == 2, "usage: check IRIS67_EVIDENCE")?;
    let root = Path::new(&args[1]).join("lab74/a");
    require(
        read(&root, "../inputs/result.log")?.trim()
            == "PASS inputs seed=1614676838 map_bytes=268435456 origins=1073741824",
        "map or origin comparison incomplete",
    )?;
    let partial = read(&root, "tile15-64/run.log")?;
    require(
        read(&root, "tile15-64/exit.status")?.trim() == "143"
            && partial.contains("Stop for disk reserve or cancel request")
            && partial.contains("verified_tiles=320 ")
            && !partial.contains("PASS ")
            && partial.contains(" exit=143 timed_stop=1 killed=0"),
        "missing or incorrectly classified first attempt",
    )?;
    require(
        read(&root, "build.sums")? == read(&root, "../b/build.sums")?,
        "ICD rebuild changed",
    )?;
    for bits in [64, 32] {
        traced(&root, bits, "edge", 13, "Pass")?;
        traced(&root, bits, "gate", 15, "NotSupported")?;
        controls(&root, bits)?;
        windows(&root, bits)?;
        tiled(&root, bits)?;
        regressions(&root, bits)?;
        source(&root, bits)?;
        paged(&root, bits)?;
    }
    traced(&root, 64, "target", 15, "ResourceError")?;
    println!("Iris74 records verified. Unchanged level 15 stops before dispatch.");
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn partial_or_uniform_control() {
        let ok="part=63 control=1 hits=8388608 miss=8388608 resident=0\npart=63 control=0 hits=16777216 miss=0 resident=0\nPASS paged abi=64 map=15 seed=1614676838 shader=12 parts=1 checked=16777216";
        assert!(page_rows(ok, 64, 1).is_ok());
        assert!(page_rows(ok, 32, 1).is_err());
        assert!(page_rows(ok, 64, 64).is_err());
        assert!(page_rows(
            &ok.replace("hits=8388608 miss=8388608", "hits=16777216 miss=0"),
            64,
            1
        )
        .is_err());
        assert!(page_rows(&ok.replace("resident=0", "resident=1"), 64, 1).is_err());
    }
    #[test]
    fn unbalanced_mapping() {
        let s="hasvk resident acquire bytes=16\nhasvk resident acquire bytes=4\nhasvk resident release\nhasvk resident release\n";
        assert!(backing(s, 16, 4).is_ok());
        assert!(backing(s, 4, 16).is_err());
        assert!(backing(&s.repeat(2), 16, 4).is_err());
        assert!(backing(s.trim_end_matches("hasvk resident release\n"), 16, 4).is_err());
    }
    #[test]
    fn missing_and_repeated_checkpoint() {
        let valid = ["verified_windows=128".into(), "verified_windows=256".into()];
        let log = valid.join("\n");
        assert!(row(&log, "verified_windows=", &valid).is_ok());
        assert!(row(&log, "verified_windows=", &valid[..1]).is_err());
        assert!(row(&valid[0], "verified_windows=", &valid).is_err());
        assert!(row(&log.replace("256", "128"), "verified_windows=", &valid).is_err());
    }
}
