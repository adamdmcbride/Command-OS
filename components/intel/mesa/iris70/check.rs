//! Prove separate official and adapted case outcomes from raw physical records.
#[path = "../iris67/cases.rs"]
#[allow(dead_code)]
mod cases;
#[path = "../iris68/verify.rs"]
#[allow(dead_code)]
mod hardware;
mod matrix;
mod reference;
use reference::Case;
use std::{collections::BTreeMap, env, fs, path::Path};

const GROUPS: [&str; 7] = [
    "original",
    "overlap",
    "intermediate",
    "target",
    "live",
    "random",
    "rayset",
];
const LIST: &str = include_str!("../iris67/tests/lists/rt.txt");

fn read(dir: &Path, name: &str) -> Result<String, String> {
    fs::read_to_string(dir.join(name)).map_err(|e| format!("{} {name}: {e}", dir.display()))
}

fn expected(group: &str) -> Vec<Case> {
    let cases = |level| [21, 16, 0].map(|flags| Case { flags, level });
    let small = (9..=12).flat_map(cases);
    let large = |flags| Case { flags, level: 15 };
    match group {
        "original" => small.chain([large(21)]).collect(),
        "overlap" => small.collect(),
        "intermediate" => (13..=14).flat_map(cases).collect(),
        "target" => vec![large(21)],
        "live" => vec![large(16)],
        "random" => vec![large(0)],
        "rayset" => vec![large(21)],
        _ => unreachable!(),
    }
}

fn case_list(group: &str) -> String {
    if group == "rayset" {
        LIST.to_owned()
    } else {
        expected(group).iter().map(|c| c.id() + "\n").collect()
    }
}

fn reports(qpa: &str) -> Result<BTreeMap<String, String>, String> {
    let mut messages = BTreeMap::new();
    let mut active = None;
    for line in qpa.lines().map(str::trim) {
        if let Some(id) = line.strip_prefix("#beginTestCaseResult ") {
            active = Some(id);
        } else if line == "#endTestCaseResult" {
            active = None;
        } else if line.contains("Bounded replay") {
            let msg = line
                .strip_prefix("<Text>")
                .and_then(|v| v.strip_suffix("</Text>"))
                .ok_or("malformed distribution")?;
            let id = active.ok_or("out of case distribution")?;
            if messages.insert(id.to_string(), msg.to_string()).is_some() {
                return Err(format!("duplicate report for {id}"));
            }
        }
    }
    Ok(messages)
}

fn validate_message(
    want: Option<&String>,
    actual: Option<&String>,
    id: &str,
) -> Result<(), String> {
    match (want, actual) {
        (Some(a), Some(b)) if a == b => Ok(()),
        _ => Err(format!("missing or incorrect distribution for {id}")),
    }
}

fn verify_group(
    root: &Path,
    group: &str,
    bits: u32,
    table: &BTreeMap<String, String>,
) -> Result<(), String> {
    let dir = root.join(format!("{group}-{bits}"));
    let official = group == "original";
    let runs = expected(group);
    let list = case_list(group);
    if read(&dir, "list.txt")? != list || read(&dir, "exit.status")?.trim() != "0" {
        return Err("wrong list or failed process".into());
    }
    let qpa = read(&dir, "results.qpa")?;
    if qpa.lines().filter(|s| *s == "#beginSession").count() != 1
        || qpa.lines().filter(|s| *s == "#endSession").count() != 1
        || !qpa.trim_end().ends_with("#endSession")
    {
        return Err("missing or extra test session".into());
    }
    for field in [
        "releaseName vulkan-cts-1.4.7.1-0-g0d18b347943e5e843529a05c95220e27fe30c538",
        "vendorID 0x8086",
        "deviceID 0xa2e",
        "deviceName Intel(R) Iris(R) Graphics 5100 (HSW GT3)",
    ] {
        if qpa
            .lines()
            .filter(|v| v.strip_prefix("#sessionInfo ") == Some(field))
            .count()
            != 1
        {
            return Err(format!("invalid {field}"));
        }
    }
    let bin = read(&dir, "bin.sums")?;
    let expected_hashes = match (bits, official) {
        (64, true) => (
            "2c31af8442b5ccfe35c9ee9f977bfcb864eab8db2aeeff000dc4e8c870de4d9e",
            "deqp-vk",
        ),
        (32, true) => (
            "d7f3339d0393f3bd3ada28c32f9a07f6d9bff9529618ab0c4b57ccc1d0faacc9",
            "deqp-vk",
        ),
        (64, false) => (
            "42e75ed12b1403b298a883659cfbda2bceb748412cd50d617ac7d9d7497b67cb",
            "windows64",
        ),
        (32, false) => (
            "6be80fd9ed1b53f2ece46af95c438f79d4c789bb62793afbf9c8d0c1e6dc85fd",
            "windows32",
        ),
        _ => return Err("invalid ABI".into()),
    };
    let driver = if bits == 64 {
        "a27a5397d2158ba9204e1553a74f4ef43f589085cb853e97d72d486a7b5f3cd4"
    } else {
        "f63de466d44bb4fffe5bab7375d4e8ace003d72b87c8949fd1b7bc5094e07e65"
    };
    if bin
        != format!(
            "{}  {}\n{driver}  libcommand_hasvk27.so\n",
            expected_hashes.0, expected_hashes.1
        )
    {
        return Err("binary identity mismatch".into());
    }
    hardware::verify(
        &read(&dir, "run.log")?,
        &format!("lab69/z/graphics/lib{bits}/libcommand_hasvk27.so"),
        &["Test run totals:".to_string()],
    )?;
    let outcomes = cases::verify(&list, &qpa)?;
    let mut messages = reports(&qpa)?;
    if group == "rayset" {
        if outcomes.len() != 66 || outcomes.values().any(|s| s != "Pass") {
            return Err("adapted ray query or pipeline regression".into());
        }
        // Only the two EXT queries are implemented by the patched file.
        // The KHR queries are in vktRayQueryOpacityMicromapTestsKHR.cpp.
        // The vertex null-handle control is special index 3, forced opaque.
        let vertex = "dEQP-VK.ray_query.opacity_micromap.ext.render.vertex_shader.force_2_state_ray_flag.null_handle.3";
        let seed = 1_614_674_687 + 16 * 40 + 32 + 4 + 3;
        let control = format!("Bounded replay seed={seed} flags=16 level=0 total=1 batch=1 dispatches=1 miss=0 candidate=0 opaque=1 mismatches=0");
        if messages.remove(vertex).as_ref() != Some(&control) {
            return Err("missing or incorrect vertex control".into());
        }
    }
    for c in runs {
        let id = c.id();
        let required = if official && c.level == 15 {
            "NotSupported"
        } else {
            "Pass"
        };
        if outcomes[&id] != required {
            return Err(format!("{id} returned {}", outcomes[&id]));
        }
        if !official {
            validate_message(table.get(&id), messages.remove(&id).as_ref(), &id)?;
        }
    }
    if !messages.is_empty() {
        return Err("unexpected distributions".into());
    }
    if official && !qpa.contains("Requires a higher supported 4 state subdivision level") {
        return Err("unrelated skip".into());
    }
    eprintln!(
        "{bits} {group} passed={} unsupported={}",
        outcomes.len() - usize::from(official),
        usize::from(official)
    );
    Ok(())
}

fn main() -> Result<(), String> {
    let args = env::args_os().skip(1).collect::<Vec<_>>();
    let report_dir;
    let root = match args.as_slice() {
        [path] => Path::new(path),
        [flag, path] if flag == "--matrix" => {
            report_dir = Path::new(path).join("lab70");
            report_dir.as_path()
        }
        [flag, path] if flag == "--lists" => {
            let dest = Path::new(path);
            fs::create_dir(dest).map_err(|e| e.to_string())?;
            for group in GROUPS {
                fs::write(dest.join(format!("{group}.txt")), case_list(group))
                    .map_err(|e| e.to_string())?;
            }
            return Ok(());
        }
        _ => {
            return Err(
                "usage: check RESULT_DIRECTORY | --lists NEW_DIRECTORY | --matrix PRIVATE_ROOT"
                    .into(),
            )
        }
    };
    let table = GROUPS
        .into_iter()
        .filter(|g| !matches!(*g, "original" | "rayset"))
        .flat_map(expected)
        .map(|c| (c.id(), c.message()))
        .collect();
    for bits in [64, 32] {
        for group in GROUPS {
            verify_group(root, group, bits, &table)?;
        }
        for phase in ["before", "after"] {
            let dir = root.join(format!("{phase}-{bits}"));
            if read(&dir, "exit.status")?.trim() != "0" {
                return Err("project probe exit".into());
            }
            hardware::verify(
                &read(&dir, "run.log")?,
                &format!("lab69/z/graphics/lib{bits}/libcommand_hasvk27.so"),
                &[
                    "PASS 200 frames, 13107200 pixels, 13107200 fill words,".into(),
                    "hash a3c2b1aa51212b25".into(),
                    "Iris 5100".into(),
                ],
            )?;
        }
    }
    if args.len() == 2 {
        print!("{}", matrix::compare(Path::new(&args[1]))?);
    }
    eprintln!("Verified both ABIs. Adapted runs are excluded from official totals.");
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn target_matches_original_skip() {
        let target = case_list("target");
        assert_eq!(target, include_str!("../iris69/tests/sweep-skips.txt"));
        assert_eq!(LIST.matches(&target).count(), 1);
        assert_eq!(LIST.lines().count(), 66);
        assert_eq!(case_list("original"), case_list("overlap") + &target);
    }
    #[test]
    fn reject_short_or_wrong_replays() {
        let test = Case {
            flags: 0,
            level: 11,
        };
        let id = test.id();
        let good = test.message();
        let verify = |actual: Option<&String>| validate_message(Some(&good), actual, &id);
        assert!(verify(Some(&good)).is_ok());
        assert!(verify(None).is_err());
        assert!(validate_message(None, None, &id).is_err());
        for bad in [
            good.replace("dispatches=4", "dispatches=3"),
            good.replace("mismatches=0", "mismatches=1"),
            good.replace("miss=1050216", "miss=1050217"),
            Case {
                flags: 16,
                level: 11,
            }
            .message(),
        ] {
            assert!(verify(Some(&bad)).is_err());
        }
    }
    #[test]
    fn no_silent_double_count() {
        let r = "#beginTestCaseResult a\n<Text>Bounded replay seed=1</Text>\n#endTestCaseResult\n";
        assert_eq!(reports(r).unwrap().len(), 1);
        assert!(reports(&r.repeat(2)).is_err());
        assert!(reports("<Text>Bounded replay</Text>").is_err());
    }
    #[test]
    fn check_oracle() {
        let c = Case {
            flags: 21,
            level: 15,
        };
        assert_eq!(c.seed(), 1614676838);
        assert_eq!(c.distribution(), [0, 0, 1073741824]);
        assert_eq!(
            Case {
                flags: 0,
                level: 12
            }
            .distribution(),
            [4193389, 8387408, 4196419]
        );
        assert_eq!(expected("original").last(), Some(&c));
        assert_eq!(expected("overlap"), expected("original")[..12]);
    }
}
