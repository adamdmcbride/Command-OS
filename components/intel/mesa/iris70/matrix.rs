//! Compare the same case IDs on each ABI. Preserve mutually exclusive revisions.
use super::{case_list, cases, read, LIST};
use std::{collections::BTreeMap, path::Path};

fn results(dir: &Path, list: &str) -> Result<BTreeMap<String, String>, String> {
    if read(dir, "list.txt")? != list {
        return Err(format!("different case list in {}", dir.display()));
    }
    cases::verify(list, &read(dir, "results.qpa")?)
}

fn passes(status: &str) -> Result<bool, String> {
    match status {
        "Pass" => Ok(true),
        "NotSupported" => Ok(false),
        _ => Err(format!("unexpected status {status}")),
    }
}

fn rows(root: &Path, bits: u32) -> Result<String, String> {
    let run = |prefix: &str, list| results(&root.join(format!("{prefix}{bits}")), list);
    let mut report =
        String::from("Suite\tEarlier\tZ original rev2\tZ original rev1\tZ batched\tTest\n");
    let before = run("d68-rt", LIST)?;
    let standard = run("z69-rt", LIST)?;
    let adapted = run("lab70/rayset-", LIST)?;
    let target = case_list("target");
    let mut ray = [0; 2];
    for (id, old) in before {
        let now = &standard[&id];
        let batched = &adapted[&id];
        let should_pass = id != target.trim();
        if passes(now)? != should_pass || !passes(batched)? {
            return Err(format!("wrong ray result for {id}"));
        }
        if !passes(&old)? {
            ray[usize::from(passes(now)?)] += 1;
            report.push_str(&format!("Ray tracing\t{old}\t{now}\t-\t{batched}\t{id}\n"));
        }
    }

    let vk = include_str!("../iris67/tests/lists/vk.txt");
    let before = run("e68-vk-", vk)?;
    let v2 = run("z69-vk", vk)?;
    let v1 = run("z69-vk1", vk)?;
    let mut groups = [0; 4];
    for (id, old) in before {
        let modern = &v2[&id];
        let legacy = &v1[&id];
        let mask = usize::from(passes(legacy)?) + 2 * usize::from(passes(modern)?);
        let required = if id.contains(".dithering.v1.") {
            1
        } else if id.contains(".dithering.v2.") {
            2
        } else {
            3
        };
        if mask != required {
            return Err(format!("unexpected revision split for {id}"));
        }
        if !passes(&old)? {
            groups[mask] += 1;
            report.push_str(&format!("Vulkan\t{old}\t{modern}\t{legacy}\t-\t{id}\n"));
        }
    }
    if ray != [1, 46] || groups != [0, 11, 3, 31] {
        return Err(format!(
            "unexpected {bits}-bit breakdown {ray:?} {groups:?}"
        ));
    }
    Ok(report)
}

pub fn compare(root: &Path) -> Result<String, String> {
    let report = rows(root, 64)?;
    if report != rows(root, 32)? {
        return Err("different case outcomes between ABIs".into());
    }
    Ok(report)
}
