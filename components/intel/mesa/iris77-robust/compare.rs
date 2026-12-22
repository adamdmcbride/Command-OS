// SPDX-License-Identifier: MIT
//! Compare official runner status and shader identity to Iris76 B.
//! A preserved failure must be reported as a failure.
#[allow(dead_code)]
#[path = "../iris72/check.rs"]
mod original;
use original::{cases, hardware, read, TARGET};
use std::{env, path::Path};

fn identity(record: &str, bits: u32, build: &str) -> bool {
    let runner = match bits {
        64 => "2c31af8442b5ccfe35c9ee9f977bfcb864eab8db2aeeff000dc4e8c870de4d9e",
        32 => "d7f3339d0393f3bd3ada28c32f9a07f6d9bff9529618ab0c4b57ccc1d0faacc9",
        _ => return false,
    };
    let Some(icd) = build
        .lines()
        .find_map(|l| l.strip_suffix(&format!("  hasvk{bits}.so")))
    else {
        return false;
    };
    icd.len() == 64
        && icd.bytes().all(|x| x.is_ascii_hexdigit())
        && record == format!("{runner}  deqp-vk\n{icd}  libcommand_hasvk27.so\n")
}

fn record(
    dir: &Path,
    group: &str,
    bits: u32,
    expected: &str,
) -> Result<(String, String, String), String> {
    let root = dir.join(format!("{group}-{bits}"));
    let lib = format!("lab77/b/graphics/lib{bits}/libcommand_hasvk27.so");
    let log = read(&root, "run.log")?;
    let error = expected == "ResourceError";
    let gate = expected == "NotSupported";
    let exit = if gate && original::no_activity(&log) {
        5
    } else {
        i32::from(error)
    };
    assert_eq!(read(&root, "exit.status")?.trim(), exit.to_string());
    assert!(
        log.contains("thermal_stop=0")
            && log.contains("target_rpm=6199")
            && log.matches("library=").count() == 1
            && log.contains(&format!("/{lib} loaded=1 lvp=0 gl=0 "))
            && log.contains(&format!(" exit={} timed_stop=0 killed=0", u32::from(error)))
    );
    assert!(identity(
        &read(&root, "bin.sums")?,
        bits,
        &read(dir, "build.sums")?
    ));
    let qpa = read(&root, "results.qpa")?;
    assert!(
        qpa.contains("#sessionInfo vendorID 0x8086\n")
            && qpa.contains("#sessionInfo deviceID 0xa2e\n")
            && qpa.contains("vulkan-cts-1.4.7.1-0-g0d18b347943e5e843529a05c95220e27fe30c538")
            && !qpa.contains("Bounded replay")
            && qpa.trim_end().ends_with("#endSession")
    );
    if !error && !gate {
        hardware::verify(&log, &lib, &["Test run totals:".into()])?;
    }
    let old = read(dir, &format!("../../lab76/b/{group}-{bits}/results.qpa"))?;
    Ok((log, qpa, old))
}

fn regression(dir: &Path, bits: u32) -> Result<(), String> {
    let rt = include_str!("../iris67/tests/lists/rt.txt");
    let vk = include_str!("../iris67/tests/lists/vk.txt");
    let mut union = std::collections::BTreeSet::new();
    for (group, list, passed, reason) in [
        (
            "reg-rt",
            rt,
            65,
            "Requires a higher supported 4 state subdivision level",
        ),
        (
            "reg-vk",
            vk,
            266,
            "VK_EXT_legacy_dithering specVersion at 1 is required",
        ),
        (
            "reg-vk1",
            vk,
            273,
            "VK_EXT_legacy_dithering specVersion at least 2 is required",
        ),
    ] {
        let (_, qpa, old) = record(dir, group, bits, "Pass")?;
        assert_eq!(read(dir, &format!("{group}-{bits}/list.txt"))?, list);
        let current = cases::verify(list, &qpa)?;
        assert_eq!(current, cases::verify(list, &old)?);
        assert_eq!(
            current.values().filter(|s| s.as_str() == "Pass").count(),
            passed
        );
        let skip = format!("<Result StatusCode=\"NotSupported\">{reason} at ");
        assert_eq!(
            qpa.lines().filter(|l| l.trim().starts_with(&skip)).count(),
            current.len() - passed
        );
        assert!(current
            .values()
            .all(|s| matches!(s.as_str(), "Pass" | "NotSupported")));
        println!(
            "{bits} bit {group} passed {passed} of {}, all remaining unsupported",
            current.len()
        );
        if group == "reg-rt" {
            assert_eq!(
                current.get(TARGET.trim()).map(String::as_str),
                Some("NotSupported")
            );
        } else {
            union.extend(
                current
                    .into_iter()
                    .filter_map(|(k, v)| (v == "Pass").then_some(k)),
            );
        }
    }
    assert_eq!(union.len(), 277);
    Ok(())
}

fn run(dir: &Path, group: &str, bits: u32, level: u32, expected: &str) -> Result<(), String> {
    let (log, qpa, old) = record(dir, group, bits, expected)?;
    let id = TARGET.replace("level_15", &format!("level_{level}"));
    let current = cases::verify(&id, &qpa)?;
    assert_eq!(current.get(id.trim()).map(String::as_str), Some(expected));
    assert_eq!(current, cases::verify(&id, &old)?);
    let trace = original::events(&log, bits)?;
    if expected == "NotSupported" {
        assert!(
            trace.is_empty()
                && qpa.contains("Requires a higher supported 4 state subdivision level")
                && !qpa.contains("OpRayQueryInitializeKHR")
        );
    } else {
        let source = original::shader(&qpa)?;
        assert_eq!(source, original::shader(&old)?);
        let (input, output) = if level == 12 {
            (1 << 28, 1 << 26)
        } else {
            original::sizes(level, source)?
        };
        if expected == "ResourceError" {
            original::rejected(&trace, input)?;
            assert!(
                qpa.contains("VK_ERROR_OUT_OF_DEVICE_MEMORY")
                    && qpa.contains("vk.createBuffer(")
                    && !log.contains("hasvk resident")
                    && !log.contains("hasvk robust grid")
            );
        } else {
            original::successful(&trace, input, output)?;
        }
    }
    println!("CTS {bits} bit, level {level}, {group}  {expected}");
    Ok(())
}

fn main() -> Result<(), String> {
    let root = env::args_os().nth(1).expect("compare LAB77");
    let dir = Path::new(&root).join("b");
    for bits in [64, 32] {
        let lib = format!("lab77/b/graphics/lib{bits}/libcommand_hasvk27.so");
        for name in ["project", "cross", "atomic"] {
            let sub = dir.join(format!("{name}-{bits}"));
            let log = read(&sub, "run.log")?;
            assert_eq!(read(&sub, "exit.status")?.trim(), "0");
            let expected = if name == "project" {
                [
                    "layouts OPTIMAL",
                    "PASS 200 frames, 13107200 pixels, 13107200 fill words,",
                    "hash a3c2b1aa51212b25",
                ]
            } else {
                [
                    "address=00001234ff010000 destination=0000123500010000",
                    "verified submissions=128 invocations=8388608",
                    "PASS mode=gpu pipeline=1 recorded=1 replay=1 submitted=1 words=25165824",
                ]
            };
            hardware::verify(&log, &lib, &expected.map(String::from))?;
            println!("{name} {bits} bit verified");
        }
        run(&dir, "level12", bits, 12, "Pass")?;
        run(&dir, "level13", bits, 13, "Pass")?;
        run(&dir, "gate", bits, 15, "NotSupported")?;
        if env::args().nth(2).as_deref() == Some("--regression") {
            regression(&dir, bits)?;
        }
    }
    run(&dir, "over", 64, 14, "ResourceError")?;
    run(&dir, "target", 64, 15, "ResourceError")
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn reject_other_runner_or_driver() {
        let driver = "a".repeat(64);
        let good=format!("2c31af8442b5ccfe35c9ee9f977bfcb864eab8db2aeeff000dc4e8c870de4d9e  deqp-vk\n{driver}  libcommand_hasvk27.so\n");
        let build = format!("{driver}  hasvk64.so\n");
        assert!(identity(&good, 64, &build));
        assert!(!identity(&good, 32, &build));
        assert!(!identity(&good, 64, &build.replace('a', "b")));
        assert!(!identity(&good.replace("2c31", "ffff"), 64, &build));
        assert!(!identity(&(good + "extra"), 64, &build));
    }
}
