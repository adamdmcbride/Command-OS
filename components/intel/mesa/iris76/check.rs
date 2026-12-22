//! Verify raw Iris76 records. An accurately recorded resource error is still a failed CTS case.
mod address_isa;
#[path = "../iris72/check.rs"]
#[allow(dead_code)]
mod prior;
use prior::{cases, hardware, read, TARGET};
use std::{env, path::Path};

const JUMP: &str = "dEQP-VK.ray_tracing_pipeline.misc.shaderRecordExplicitSTD430Offset_1";

fn require(ok: bool, msg: &str) -> Result<(), String> {
    if ok {
        Ok(())
    } else {
        Err(msg.into())
    }
}
fn address<'a>(log: &'a str, b: u32, mode: &str) -> Result<&'a str, String> {
    let legacy = mode == "legacy";
    let gpu = mode == "gpu";
    let line = format!("mode={mode} abi={b} device=8086:0a2e cache=");
    let mut rows = log.lines().filter(|s| s.starts_with("mode="));
    let id = rows
        .next()
        .and_then(|s| s.strip_prefix(&line))
        .ok_or("mode/device")?;
    require(
        rows.next().is_none() && id.len() == 32 && id.bytes().all(|c| c.is_ascii_hexdigit()),
        "UUID",
    )?;
    let pair = if legacy {
        "address=0000000100010000 destination=0000000101010000"
    } else {
        "address=00001234ff010000 destination=0000123500010000"
    };
    let submission = if gpu {
        "submitted=1 words=25165824"
    } else {
        "submitted=0 words=0"
    };
    require(
        log.lines().filter(|s| s.starts_with("address=")).eq([pair])
            && log.lines().filter(|s| s.starts_with("PASS ")).eq([format!(
                "PASS mode={mode} pipeline=1 recorded=1 replay=1 {submission}"
            )])
            && !log.contains("mismatch"),
        "address, readback or replay",
    )?;
    Ok(id)
}
fn assembly(log: &str, width: u32) -> Result<Vec<&str>, String> {
    let marker = format!("SIMD{width} shader:");
    log.split(&marker)
        .skip(1)
        .map(|s| {
            let (code, _) = s.split_once(" EOT };").ok_or("missing EOT")?;
            require(
                !code.contains("Native code for") && !code.contains(" shader:"),
                "incomplete program",
            )?;
            Ok(code)
        })
        .collect()
}
fn compiler(dir: &Path, b: u32) -> Result<(), String> {
    let mut ids = vec![];
    let mut kernels = vec![];
    for (trial, mode) in [
        ("lab75-b", "legacy"),
        ("lab76-b", "legacy"),
        ("lab76-b", "offline"),
    ] {
        let path = dir.join(format!("{trial}-{mode}-{b}"));
        require(read(&path, "status")?.trim() == "0", "offline status")?;
        ids.push(address(&read(&path, "run.log")?, b, mode)?.to_owned());
        kernels.push(read(&path, "compiler.txt")?);
    }
    require(ids[1] != ids[2], "wide and legacy cache UUIDs collide")?;
    let split = dir.join(format!("lab76-b-split-{b}"));
    let split_log = read(&split, "run.log")?;
    let split_id = address(&split_log, b, "offline")?;
    let two = read(&split, "compiler.txt")?;
    require(
        read(&split, "status")?.trim() == "0"
            && !ids.iter().any(|v| v == split_id)
            && assembly(&two, 16)?.len() == 1
            && assembly(&two, 16)?
                == assembly(
                    &read(dir, &format!("lab76-a-offline-{b}/compiler.txt"))?,
                    16,
                )?,
        "split-view program or cache collision",
    )?;
    for mib in [0, 128, 1024, 1025] {
        let folder = dir.join(format!("lab76-b-mib{mib}-{b}"));
        let (uuid, code) = if (64..=1024).contains(&mib) {
            (ids[2].as_str(), &kernels[2])
        } else {
            (split_id, &two)
        };
        require(
            read(&folder, "status")?.trim() == "0"
                && address(&read(&folder, "run.log")?, b, "offline")? == uuid
                && assembly(&read(&folder, "compiler.txt")?, 16)? == assembly(code, 16)?,
            "wrong surface specialization",
        )?;
    }
    let old = assembly(&kernels[0], 16)?;
    let wide = assembly(&kernels[2], 16)?;
    require(
        old.len() == 1
            && old == assembly(&kernels[1], 16)?
            && wide.len() == 1
            && old != wide
            && wide[0].matches("0xff000000UD").count() >= 2
            && wide[0].matches("4660D").count() >= 2,
        "legacy or wide BDA program",
    )?;
    let path = dir.join(format!("lab76-b-atomic-{b}"));
    let atomic = read(&path, "compiler.txt")?;
    let code = assembly(&atomic, 16)?;
    require(
        read(&path, "status")?.trim() == "0"
            && address(&read(&path, "run.log")?, b, "offline")? == ids[2]
            && code.len() == 1
            && code[0].matches("SIMD16, cmpwr)").count() == 1
            && code[0].matches("SIMD16, xor)").count() == 1,
        "missing atomic instructions",
    )?;
    let neg = dir.join(format!("lab76-b-negative-{b}"));
    require(
        read(&neg, "status")?.trim() == "2"
            && !read(&neg, "run.log")?.contains("PASS")
            && read(&neg, "compiler.txt")?.contains("mismatch at 4194304 actual=deaddead"),
        "no-op GPU accepted",
    )?;
    for mode in ["legacy", "wide"] {
        let path = dir.join(format!("b/sim-{mode}-{b}"));
        let log = read(&path, "compile.log")?;
        require(
            log.contains(&format!("abi={b} gpu=8086:0a2e\n"))
                && log.matches("pipeline_created=").count() == 3,
            "pipeline count",
        )?;
        for level in 13..=15 {
            require(
                log.contains(&format!(
                    "/shaders/{level}.spv words=502 pipeline_created=1 dispatch=0\n"
                )),
                "expected compile-only pipeline",
            )?;
        }
        let native = read(&path, "compiler.txt")?;
        let compiled = assembly(&native, 8)?;
        let prior = read(dir, &format!("../lab74/a/compiler-{b}/run.log"))?;
        require(
            compiled.len() == 3 && (compiled == assembly(&prior, 8)?) == (mode == "legacy"),
            "unexpected RT codegen",
        )?;
        if mode == "wide" {
            for code in compiled {
                address_isa::check(code)?;
                let broken = code.replacen("0x0000001cUD", "0x0000001dUD", 1);
                require(
                    address_isa::check(&broken).is_err(),
                    "upper-bit loss was not detected",
                )?;
            }
        }
    }
    println!(
        "ABI {b} checked legacy, wide and negative controls. Level 13–15 pipeline creation only."
    );
    Ok(())
}

fn probe(root: &Path, group: &str, b: u32) -> Result<String, String> {
    let path = root.join(format!("{group}-{b}"));
    let log = read(&path, "run.log")?;
    let build = root
        .file_name()
        .and_then(|s| s.to_str())
        .ok_or("build directory")?;
    let library = format!("lab76/{build}/graphics/lib{b}/libcommand_hasvk27.so");
    let gate = group == "gate";
    let rejected = matches!(group, "target" | "over") || (build == "a" && group == "reg-rt");
    let expected = if rejected {
        1
    } else if gate && prior::no_activity(&log) {
        5
    } else {
        0
    };
    require(
        read(&path, "exit.status")?.trim() == expected.to_string()
            && log.contains(" target_rpm=6199")
            && log.contains(" thermal_stop=0")
            && log.matches("library=").count() == 1
            && log.contains(&format!("/{library} loaded=1 lvp=0 gl=0 "))
            && log.contains(&format!(
                " exit={} timed_stop=0 killed=0",
                u8::from(rejected)
            )),
        &format!("monitor or driver in {}", path.display()),
    )?;
    if !gate && !rejected {
        let needle = match group {
            "cross" | "atomic" => "PASS mode=gpu",
            "copy" => "PASS copy bytes=33554432 transfers=2 words=50331648 reload=1",
            "project26" => "PASS 200 frames,",
            _ => "Test run totals:",
        };
        hardware::verify(&log, &library, &[needle.to_string()])?;
    }
    Ok(log)
}

fn cts(root: &Path, group: &str, b: u32) -> Result<(String, String), String> {
    let guard = probe(root, group, b)?;
    let path = root.join(format!("{group}-{b}"));
    let original = read(root, &format!("../../lab71/boundary-{b}/bin.sums"))?;
    let bin = original.lines().next().ok_or("missing runner")?;
    let driver = read(root, "build.sums")?;
    let sha = driver
        .lines()
        .find_map(|s| s.strip_suffix(&format!("  hasvk{b}.so")))
        .ok_or("missing ICD")?;
    require(
        read(&path, "bin.sums")? == format!("{bin}\n{sha}  libcommand_hasvk27.so\n"),
        "runner or library hash",
    )?;
    Ok((guard, original_qpa(&path)?))
}

fn original_qpa(path: &Path) -> Result<String, String> {
    let qpa = read(path, "results.qpa")?;
    require(
        qpa.contains("#sessionInfo vendorID 0x8086\n")
            && qpa.contains("#sessionInfo deviceID 0xa2e\n")
            && qpa.contains("vulkan-cts-1.4.7.1-0-g0d18b347943e5e843529a05c95220e27fe30c538")
            && !qpa.contains("Bounded replay")
            && qpa.trim_end().ends_with("#endSession"),
        "runner or QPA",
    )?;
    Ok(qpa)
}

// The isolated run records a case list and monitor log. Only the later
// full RT regression has a per-run runner and library hash receipt.
fn isolated_jump(root: &Path, b: u32) -> Result<(), String> {
    let group = "isolated-jump/jump";
    let log = probe(root, group, b)?;
    let path = root.join(format!("{group}-{b}"));
    let qpa = original_qpa(&path)?;
    let list = read(&path, "list.txt")?;
    require(
        list.trim() == JUMP
            && cases::verify(&list, &qpa)?.get(JUMP).map(String::as_str) == Some("Pass")
            && !log.contains("Shader too large to encode its jumps"),
        "isolated shader regression",
    )
}

// Require actual GPU readback in addition to retirement. Queue completion
// alone also succeeds with the M5 no-op DRM simulator.
fn copy_order(log: &str) -> Result<(), String> {
    const PAGE: &str = "hasvk page idle bytes=67108864 rc=0";
    let events: Vec<_> = log
        .lines()
        .filter(|l| l.starts_with("hasvk ") || l.starts_with("queue ") || l.starts_with("mapped "))
        .collect();
    require(
        events
            == [
                "hasvk resident acquire bytes=67108864",
                PAGE,
                PAGE,
                PAGE,
                "queue begin",
                PAGE,
                "queue end",
                "mapped begin",
                "mapped end",
                PAGE,
                PAGE,
                "hasvk resident release",
            ]
            && ![
                "copy_unverified",
                "check failed",
                "MODEL ",
                "QEMU",
                "CPU reference",
            ]
            .iter()
            .any(|s| log.contains(s)),
        "unexpected paging sequence or simulated copy",
    )
}

fn copies(root: &Path, b: u32) -> Result<(), String> {
    let log = probe(root, "copy", b)?;
    copy_order(&log)?;
    require(
        read(root, "copy-probes/memory.cpp")? == include_str!("../iris75/memory.cpp")
            && read(root, "copy-probes/probe.sums")?
                == read(root, "../../lab75/probes/probe.sums")?
            && log.contains(&format!("abi={b} gpu=8086:0a2e "))
            && log.contains("PASS vulkan bytes=67108864 maps=5 words=25165824 dispatch=0"),
        "copy probe source, identity or reload",
    )?;
    println!("ABI {b} verified two 32 MiB GPU copies, six page-outs and reload.");
    Ok(())
}
fn boundary(root: &Path, b: u32, group: &str, level: u32, want: &str) -> Result<(), String> {
    let (log, qpa) = cts(root, group, b)?;
    let id = TARGET.replace("level_15", &format!("level_{level}"));
    require(
        cases::verify(&id, &qpa)?.get(id.trim()).map(String::as_str) == Some(want),
        "unexpected CTS result",
    )?;
    let trace = prior::events(&log, b)?;
    if group == "gate" {
        require(
            trace.is_empty()
                && qpa.contains("Requires a higher supported 4 state subdivision level")
                && !qpa.contains("OpRayQueryInitializeKHR"),
            "unsupported reason",
        )?;
    } else {
        let control = match level {
            12 => "lab74/a/twelve",
            13 => "lab74/a/edge",
            14 => "lab72/over",
            15 => "lab74/a/target",
            _ => return Err("level".into()),
        };
        let old = read(root, &format!("../../{control}-{b}/results.qpa"))?;
        let shader = prior::shader(&qpa)?;
        require(shader == prior::shader(&old)?, "different shader")?;
        let (input, output) = if level == 12 {
            (1 << 28, 1 << 26)
        } else {
            prior::sizes(level, shader)?
        };
        if want == "ResourceError" {
            prior::rejected(&trace, input)?;
            require(
                qpa.contains("VK_ERROR_OUT_OF_DEVICE_MEMORY")
                    && qpa.contains("vk.createBuffer(")
                    && !log.contains("hasvk resident"),
                "wrong failure stage",
            )?;
        } else {
            prior::successful(&trace, input, output)?;
            require(
                log.lines()
                    .filter_map(|s| s.strip_prefix("hasvk resident "))
                    .eq([
                        format!("acquire bytes={input}"),
                        format!("acquire bytes={output}"),
                        "release".into(),
                        "release".into(),
                    ]),
                "resident lifetime",
            )?;
        }
    }
    println!("ABI {b} {group} level {level} {want}");
    Ok(())
}

fn regression(root: &Path, b: u32) -> Result<(), String> {
    let mut vk = std::collections::BTreeSet::new();
    const RT: &str = include_str!("../iris67/tests/lists/rt.txt");
    const VK: &str = include_str!("../iris67/tests/lists/vk.txt");
    for (suite, list, passed) in [("rt", RT, 65), ("vk", VK, 266), ("vk1", VK, 273)] {
        let group = format!("reg-{suite}");
        let (_, qpa) = cts(root, &group, b)?;
        let old = read(root, &format!("../../z69-{suite}{b}/results.qpa"))?;
        let results = cases::verify(list, &qpa)?;
        let reason = match suite {
            "rt" => "Requires a higher supported 4 state subdivision level",
            "vk" => "VK_EXT_legacy_dithering specVersion at 1 is required",
            "vk1" => "VK_EXT_legacy_dithering specVersion at least 2 is required",
            _ => return Err("unknown suite".into()),
        };
        let skip = format!("<Result StatusCode=\"NotSupported\">{reason} at ");
        require(
            read(root, &format!("{group}-{b}/list.txt"))? == list
                && results == cases::verify(list, &old)?
                && results.values().filter(|s| s.as_str() == "Pass").count() == passed
                && qpa.lines().filter(|l| l.trim().starts_with(&skip)).count()
                    == results.len() - passed
                && results
                    .values()
                    .all(|s| matches!(s.as_str(), "Pass" | "NotSupported")),
            "case result changed",
        )?;
        println!(
            "ABI {b} {suite} {passed}/{} passed, others unsupported",
            results.len()
        );
        if suite == "rt" {
            require(
                results.get(TARGET.trim()).map(String::as_str) == Some("NotSupported"),
                "RT target",
            )?;
        } else {
            vk.extend(
                results
                    .into_iter()
                    .filter_map(|(id, status)| (status == "Pass").then_some(id)),
            );
        }
    }
    require(vk.len() == 277, "Vulkan regression union")
}
fn rejected_build(root: &Path) -> Result<(), String> {
    let (log, qpa) = cts(root, "reg-rt", 64)?;
    let list = include_str!("../iris67/tests/lists/rt.txt");
    let mut expected = cases::verify(list, &read(root, "../../z69-rt64/results.qpa")?)?;
    require(
        expected.insert(JUMP.to_owned(), "Fail".into()).as_deref() == Some("Pass")
            && expected.get(TARGET.trim()).map(String::as_str) == Some("NotSupported")
            && read(root, "reg-rt-64/list.txt")? == list
            && cases::verify(list, &qpa)? == expected
            && log.contains("Shader too large to encode its jumps")
            && log.contains("VkPipeline = 0"),
        "unaccounted RT regression",
    )?;
    println!("Rejected A, x86-64 RT 64 passed, one jump failure, one unsupported.");
    Ok(())
}
// The no-op shim can validate code generation but never image results.
// Keep all six failed comparisons in the record for each ABI.
fn jump_controls(dir: &Path) -> Result<(), String> {
    let fail = read(dir, "a/dispatch-64/asm.log")?;
    require(
        fail.contains("Shader too large to encode its jumps") && fail.contains("VkPipeline = 0"),
        "missing negative compile control",
    )?;
    let list = include_str!("../iris67/tests/lists/rt.txt")
        .lines()
        .filter(|l| l.contains("shaderRecordExplicitSTD430Offset_"))
        .collect::<Vec<_>>();
    require(list.len() == 6, "unexpected jump list")?;
    let sums = read(dir, "mapping.sums")?;
    let shim = sums
        .lines()
        .find_map(|s| s.strip_suffix("  shim64.so"))
        .ok_or("64-bit simulator")?;
    for variant in ["b", "c", "d"] {
        let folder = dir.join(variant).join("large-64");
        let status = read(&folder, "status")?;
        let qpa = read(&folder, "results.qpa")?;
        let input = read(&folder, "list.txt")?;
        require(
            input.trim() == JUMP && read(&folder, "shim.sums")?.starts_with(shim),
            "split-view control changed runner input or simulator",
        )?;
        if variant == "c" {
            require(
                status.trim() == "124"
                    && !qpa.contains("StatusCode=")
                    && !qpa.contains("#endSession"),
                "expected unfinished nonuniform compile",
            )?;
        } else {
            require(
                status.trim() == "1"
                    && read(&folder, "asm.log")?.contains("Shader too large to encode its jumps")
                    && qpa.contains("VkPipeline = 0")
                    && cases::verify(&input, &qpa)?.get(JUMP).map(String::as_str) == Some("Fail"),
                "expected split-view jump rejection",
            )?;
        }
    }
    require(
        read(dir, "d/large-64/compiler.log")?
            .contains("SIMD8 program of 22083 instructions, jumps do not fit"),
        "dispatcher size control",
    )?;
    require(
        read(dir, "offline-map.patch")? == include_str!("offline-map.patch")
            && read(dir, "b/code-32/status")?.trim() == "139"
            && read(dir, "b/trace-32/last.log")?.contains("SIGSEGV"),
        "missing unpatched simulator failure",
    )?;
    for (suite, reference_path, ids, counts) in [
        (
            "remap",
            "b/code-64/asm.log",
            &list[..4],
            &[15126, 8495, 12776, 7541][..],
        ),
        ("last", "b/last-64/asm.log", &list[4..], &[8615, 7888][..]),
    ] {
        let reference = read(dir, reference_path)?;
        let programs = assembly(&reference, 8)?;
        require(programs.len() == ids.len(), "reference ray programs")?;
        for bits in [64, 32] {
            let path = dir.join(format!("b/{suite}-{bits}"));
            let signature = sums
                .lines()
                .find_map(|s| s.strip_suffix(&format!("  shim{bits}.so")))
                .ok_or("shim digest")?;
            let log = read(&path, "asm.log")?;
            let qpa = read(&path, "results.qpa")?;
            require(
                read(&path, "list.txt")?.lines().eq(ids.iter().copied())
                    && read(&path, "shim.sums")?.starts_with(signature)
                    && read(&path, "status")?.trim() == "1"
                    && qpa.trim_end().ends_with("#endSession")
                    && cases::verify(&ids.join("\n"), &qpa)?
                        .values()
                        .all(|s| s == "Fail")
                    && log.matches("  Fail (Fail)").count() == ids.len()
                    && !log.contains("VkPipeline = 0")
                    && !log.contains("compile failed")
                    && assembly(&log, 8)? == programs,
                "incomplete or different ray programs",
            )?;
            let mut records = log.split("Test case '").skip(1);
            for (id, n) in ids.iter().zip(counts) {
                let r = records.next().ok_or("missing case")?;
                require(
                    r.starts_with(id)
                        && r.matches(
                            "Native code for unnamed compute shader hasvk ray tracing pipeline ",
                        )
                        .count()
                            == 1
                        && r.contains(&format!("SIMD8 shader: {n} instructions."))
                        && r.matches(" EOT };").count() == 1,
                    "incomplete dispatcher",
                )?;
            }
            require(records.next().is_none(), "extra case")?;
        }
    }
    println!("B offline jump controls, six complete matching SIMD8 programs per ABI. All simulated image comparisons failed.");
    Ok(())
}
fn main() -> Result<(), String> {
    let path = env::args()
        .nth(1)
        .ok_or("check LAB76 [--offline|--boundaries|--candidate-hardware|--copies]")?;
    let dir = Path::new(&path);
    let root = dir.join("b");
    require(env::args().count() <= 3, "trailing arguments")?;
    let mode = env::args().nth(2);
    let trial = match mode.as_deref() {
        None => "a",
        Some("--copies") => {
            copies(&root, 64)?;
            return copies(&root, 32);
        }
        Some("--offline") => "",
        Some("--boundaries" | "--candidate-hardware") => "b",
        _ => return Err("argument".into()),
    };
    let export = read(dir, "export.log")?;
    let pins = read(dir, "pins.log")?;
    let source_files = read(&root, "compiled.sums")?;
    let verified = read(dir, "rebuild-b/verify.log")?;
    require(
        read(dir, "rebuild-b/build.sums")? == read(&root, "build.sums")?
            && source_files.lines().count() == 10
            && verified.lines().eq(source_files.lines().map(|line| {
                let path = line
                    .split_once("  ")
                    .map(|(_, path)| path)
                    .unwrap_or_default();
                format!("{path}: OK")
            })),
        "M5 rebuild or matching input files",
    )?;
    require(pins.starts_with("0d18b347943e5e843529a05c95220e27fe30c538\n456c7236b955f5a83cf94dad56bfe27487b66e97038c3b5c6dee6e05b06c46f9  ")
        && pins.matches("VK_WHOLE_SIZE").count()==2
        && pins.lines().any(|line| line.starts_with("1273:") && line[5..].trim_start().starts_with("0u,") && line.ends_with("VkPipelineCreateFlags flags;"))
        && pins.contains("pCreateInfo->size > device->physical->gtt_size"),
        "unexpected CTS or missing size guard")?;
    require(
        read(dir, "tree")?.trim() == "60c5e7b1cd05a60bc6801df6e9b926a238b51400"
            && read(&root, "address64.patch")? == include_str!("address64.patch")
            && read(dir, "burst/cross.cpp")? == include_str!("cross.cpp")
            && read(dir, "burst/cross.comp")? == include_str!("cross.comp")
            && read(dir, "atomic/atomic.comp")? == include_str!("atomic.comp")
            && read(dir, "math/arithmetic.cpp")? == include_str!("arithmetic.cpp"),
        "probe or patch mismatch",
    )?;
    require(
        [15, 27].iter().all(|n| {
            export.contains(&format!(
                "IRIS67_REPLAY_PASS 44 integrated and {n} experimental patches forward and reverse"
            ))
        }) && read(dir, "compiled.sums")? == read(&root, "compiled.sums")?
            && read(dir, "compiled.sums")?.lines().count() == 10,
        "source identity",
    )?;
    require(
        read(dir, "probes/reference.log")?.ends_with(
            "PASS mode=reference pipeline=1 recorded=1 replay=0 submitted=1 words=25165824\n",
        ),
        "reference",
    )?;
    require(
        read(dir, "atomic/reference.log")?.ends_with(
            "PASS mode=reference pipeline=1 recorded=1 replay=0 submitted=1 words=25165824\n",
        ),
        "atomic reference",
    )?;
    const REPEATED: &str = "verified submissions=128 invocations=8388608\n";
    for log in ["burst/reference.log", "burst/atomic.log"] {
        let cpu = read(dir, log)?;
        require(cpu.contains(REPEATED) && cpu.ends_with("PASS mode=reference pipeline=1 recorded=1 replay=0 submitted=1 words=25165824\n"),"repeat CPU reference")?;
    }
    for (arch, b) in [("arm64", 64), ("32", 32), ("64", 64)] {
        let log = read(dir, &format!("math/math{arch}.log"))?;
        require(
            log.starts_with(&format!(
                "PASS limbs abi={b} boundaries=8073 random=1000000 tag_aliases=88\n"
            )) && (arch != "arm64"
                || log.ends_with(
                    "PASS host address pairs=1073741824 checksum=11529215035331051520 shaders=0\n",
                )),
            "arithmetic",
        )?;
    }
    for b in [64, 32] {
        compiler(dir, b)?
    }
    jump_controls(dir)?;
    if trial.is_empty() {
        return Ok(());
    }
    let root = dir.join(trial);
    require(
        read(dir, "a/build.sums")? != read(dir, "b/build.sums")?,
        "builds not distinct",
    )?;
    if trial == "a" {
        rejected_build(&root)?;
    } else {
        for b in [64, 32] {
            isolated_jump(&root, b)?;
        }
    }
    require(
        read(&root, "project.sums")? == read(dir, "../lab72/project.sums")?,
        "Project 4 binary",
    )?;
    for b in [64, 32] {
        for profile in ["regular", "extended"] {
            // Query clients can exit before the first library sample.
            // Only check the report here. These logs are not GPU evidence.
            let path = root.join(format!("{profile}-{b}"));
            let actual = read(&path, "run.log")?;
            let expected = read(&root, &format!("../../lab71/{profile}-{b}/run.log"))?;
            require(
                read(&path, "reported")? == expected
                    && actual.contains(&expected)
                    && actual.contains(" exit=0 timed_stop=0 killed=0")
                    && actual.contains(" thermal_stop=0")
                    && expected
                        .contains("maxBufferSize=1073741824 maxStorageBufferRange=1073741824")
                    && expected
                        .contains("shaderInt64=1 indexing_extension=0 shader64BitIndexing=0")
                    && expected.contains("heap=0 bytes=1610612736"),
                "device limits",
            )?;
            let max_level = if profile == "regular" { 12 } else { 15 };
            require(
                actual.contains(&format!("map4={max_level} "))
                    && actual.contains("maxMemoryAllocationSize=2147483648")
                    && actual.contains(
                        "rays=1073741824 host_payload=25769803776 buffer_payload=21474836480",
                    )
                    && if b == 32 {
                        actual.matches("size_expression=0 ").count() == 2
                            && actual.matches("reserve=length_error").count() == 2
                    } else {
                        actual.contains("origins size_expression=17179869184 ")
                            && actual.contains("modes size_expression=4294967296 ")
                    },
                "incorrect profile or host address width",
            )?;
        }
        let cross = probe(&root, "cross", b)?;
        let atomic = probe(&root, "atomic", b)?;
        require(
            cross.contains(REPEATED)
                && atomic.contains(REPEATED)
                && address(&cross, b, "gpu")? == address(&atomic, b, "gpu")?
                && address(&cross, b, "gpu")?
                    == address(
                        &read(dir, &format!("lab76-{trial}-offline-{b}/run.log"))?,
                        b,
                        "offline",
                    )?,
            "atomic device",
        )?;
        let project = probe(&root, "project26", b)?;
        require(
            project.contains(&format!(
                "FMA differences {} hash a3c2b1aa51212b25",
                if b == 64 { 240 } else { 0 }
            )) && read(&root, &format!("project26-{b}/shader.sums"))?
                == read(dir, &format!("../lab72/project-{b}/shader.sums"))?,
            "Project 4 shader or frame hash",
        )?;
        for level in [12, 13] {
            boundary(&root, b, &format!("level{level}"), level, "Pass")?
        }
        boundary(&root, b, "gate", 15, "NotSupported")?;
        if mode.as_deref() == Some("--candidate-hardware") {
            regression(&root, b)?;
        }
    }
    boundary(&root, 64, "over", 14, "ResourceError")?;
    boundary(&root, 64, "target", 15, "ResourceError")?;
    println!(
        "Iris76 {trial} boundaries verified. Unchanged level 15 still blocked before dispatch."
    );
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn refuse_retirement_during_host_access() {
        let page = "hasvk page idle bytes=67108864 rc=0\n";
        let log = format!(
            "hasvk resident acquire bytes=67108864\n{page}{page}{page}queue begin\n{page}queue end\nmapped begin\nmapped end\n{page}{page}hasvk resident release\n"
        );
        copy_order(&log).unwrap();
        for bad in [
            log.replace(
                &format!("mapped end\n{page}"),
                &format!("{page}mapped end\n"),
            ),
            log.replace("rc=0", "rc=5"),
            log.replace("queue begin", "queue end"),
            log.replacen(page, "", 1),
            format!("{log}MODEL simulated\n"),
        ] {
            assert!(copy_order(&bad).is_err());
        }
    }
    #[test]
    fn readback_is_required() {
        let record="mode=gpu abi=64 device=8086:0a2e cache=aabbccddeeff00112233445566778899\naddress=00001234ff010000 destination=0000123500010000\nPASS mode=gpu pipeline=1 recorded=1 replay=1 submitted=1 words=25165824\n";
        assert!(address(record, 64, "gpu").is_ok());
        for (from, to) in [
            ("1235", "1234"),
            ("submitted=1", "submitted=0"),
            ("25165824", "65536"),
            ("replay=1", "replay=0"),
            ("0a2e", "1234"),
        ] {
            assert!(address(&record.replace(from, to), 64, "gpu").is_err());
        }
        assert!(address(&record.repeat(2), 64, "gpu").is_err());
        assert!(address(record, 32, "gpu").is_err());
    }
    #[test]
    fn truncated_program() {
        assert!(assembly("SIMD8 shader: add\nSIMD8 shader: add EOT };", 8).is_err());
        assert!(assembly("SIMD8 shader: store", 8).is_err());
    }
}
