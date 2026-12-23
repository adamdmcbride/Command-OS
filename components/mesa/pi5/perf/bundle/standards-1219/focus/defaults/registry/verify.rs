// SPDX-License-Identifier: MIT
use std::{collections::BTreeSet, env, fs};

fn fields(data: &str, baseline: &str, registry: &str) -> Result<(usize, usize), String> {
    let end = |count: usize| format!("vulkan\tend\tvulkan\t{count}");
    let mut rows = data.lines().collect::<Vec<_>>();
    let mut base = baseline.lines().collect::<Vec<_>>();
    if !data.ends_with('\n')
        || !baseline.ends_with('\n')
        || rows.pop() != Some(end(rows.len()).as_str())
        || base.pop() != Some(end(base.len()).as_str())
        || base.is_empty()
        || !rows.starts_with(&base)
    {
        return Err("incomplete or changed core result".into());
    }
    let exts = base
        .iter()
        .filter_map(|s| s.strip_prefix("vulkan\textension\t")?.strip_suffix("\t1"))
        .collect::<BTreeSet<_>>();
    let mut want = BTreeSet::new();
    let mut group = None;
    for line in registry.lines() {
        if let Some(header) = line
            .strip_prefix("BEGIN(")
            .and_then(|s| s.strip_suffix(')'))
        {
            let args = header.split(',').collect::<Vec<_>>();
            if group.is_some() || args.len() != 3 {
                return Err("structure".into());
            }
            group = Some((args[0], args[1]));
        } else if line == "END()" {
            group.take().ok_or("close")?;
        } else {
            let name = line
                .strip_prefix("READ(")
                .and_then(|s| s.strip_suffix(')'))
                .ok_or("field")?;
            let (ext, ty) = group.ok_or("header")?;
            if exts.contains(ext) && !want.insert(format!("{ext}.{ty}.{name}")) {
                return Err("duplicate field".into());
            }
        }
    }
    if group.is_some() || want.is_empty() {
        return Err("empty or incomplete catalog".into());
    }
    let total = want.len();
    let mut active = 0;
    for row in &rows[base.len()..] {
        let (name, value) = row
            .strip_prefix("vulkan\tfield\t")
            .and_then(|s| s.split_once('\t'))
            .ok_or("invalid row")?;
        if !want.remove(name) || !matches!(value, "0" | "1") {
            return Err(format!("unexpected value for {name}"));
        }
        active += usize::from(value == "1");
    }
    if !want.is_empty() {
        return Err("missing field".into());
    }
    Ok((total, active))
}
fn main() -> Result<(), String> {
    let args = env::args().collect::<Vec<_>>();
    if args.len() != 4 {
        return Err("verify extra.inc validated-core.tsv extended.tsv".into());
    }
    let read = |i: usize| fs::read_to_string(&args[i]).map_err(|e| e.to_string());
    let (all, yes) = fields(&read(3)?, &read(2)?, &read(1)?)?;
    println!("checked={all} supported={yes} unsupported={}", all - yes);
    Ok(())
}
#[test]
fn cases() {
    let core = "vulkan\textension\tVK_KHR_test\t1\nvulkan\tend\tvulkan\t1\n";
    let extra="vulkan\textension\tVK_KHR_test\t1\nvulkan\tfield\tVK_KHR_test.T.x\t1\nvulkan\tend\tvulkan\t2\n";
    let inc = "BEGIN(VK_KHR_test,T,TYPE)\nREAD(x)\nEND()\n";
    assert_eq!(fields(extra, core, inc), Ok((1, 1)));
    assert_eq!(
        fields(&extra.replace("x\t1", "x\t0"), core, inc),
        Ok((1, 0))
    );
    for bad in [
        extra.replace("x\t1", "x\t2"),
        extra.replace("x\t1", "other\t1"),
        extra.trim_end().into(),
        core.into(),
        extra.replace("vulkan\t2", "vulkan\t1"),
        extra.replace("test\t1", "gone\t1"),
    ] {
        assert!(fields(&bad, core, inc).is_err());
    }
}
