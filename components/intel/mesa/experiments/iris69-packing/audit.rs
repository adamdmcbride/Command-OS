// Compare an actual single-device CTS QPA with its flat list. Reject missing,
// duplicate, unexpected or interrupted cases. Unsupported is a separate outcome.
use std::{
    collections::{BTreeMap, BTreeSet},
    env, fs,
};
fn verify(list: &str, qpa: &str) -> Result<BTreeMap<String, String>, String> {
    let mut want = BTreeSet::new();
    for x in list.lines().filter(|x| !x.is_empty()) {
        if !x.starts_with("dEQP-VK.") || !want.insert(x) {
            return Err(format!("invalid list entry {x}"));
        }
    }
    if want.is_empty() {
        return Err("empty list".into());
    }
    let (mut intel, mut iris) = (0, 0);
    let mut seen = BTreeMap::new();
    let mut active = None;
    let mut result = None;
    for raw in qpa.lines() {
        let s = raw.trim();
        if s == "#sessionInfo vendorID 0x8086" {
            intel += 1
        }
        if s == "#sessionInfo deviceID 0xa2e" {
            iris += 1
        }
        if let Some(case) = s.strip_prefix("#beginTestCaseResult ") {
            if active.is_some() || !want.remove(case) {
                return Err(format!("unexpected {case}"));
            }
            active = Some(case);
        } else if let Some(r) = s.strip_prefix("<Result StatusCode=\"") {
            let status = r.split_once('"').ok_or("malformed result")?.0;
            if active.is_none() || status.is_empty() || result.replace(status).is_some() {
                return Err("unexpected result".into());
            }
        } else if s == "#endTestCaseResult" {
            seen.insert(
                active.take().ok_or("no case")?.into(),
                result.take().ok_or("no result")?.into(),
            );
        } else if s.starts_with("#terminateTestCaseResult") {
            return Err("terminated".into());
        }
    }
    if !want.is_empty() || active.is_some() || intel != 1 || iris != 1 {
        return Err(format!(
            "missing={} incomplete={active:?} intel={intel} iris={iris}",
            want.len()
        ));
    }
    Ok(seen)
}
fn main() {
    let args: Vec<_> = env::args().collect();
    let results = verify(
        &fs::read_to_string(&args[1]).unwrap(),
        &fs::read_to_string(&args[2]).unwrap(),
    )
    .unwrap();
    let mut counts = BTreeMap::new();
    let mut bad = 0;
    for (name, status) in &results {
        if status != "Pass" && status != "NotSupported" {
            eprintln!("{status} {name}");
            bad += 1
        }
        *counts.entry(status).or_insert(0usize) += 1;
    }
    println!("Iris cases={} {counts:?}", results.len());
    if bad > 0 || !results.values().any(|v| v == "Pass") {
        std::process::exit(1)
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    const Q:&str="#sessionInfo vendorID 0x8086\n#sessionInfo deviceID 0xa2e\n#beginTestCaseResult dEQP-VK.a\n<Result StatusCode=\"Pass\">Pass</Result>\n#endTestCaseResult\n";
    #[test]
    fn checks() {
        let a = "dEQP-VK.a";
        assert_eq!(verify(a, Q).unwrap()[a], "Pass");
        assert_eq!(
            verify(a, &Q.replace("Pass", "NotSupported")).unwrap()[a],
            "NotSupported"
        );
        assert!(verify(a, &Q.replace("0xa2e", "0xab")).is_err());
        assert!(verify(a, &Q.replace("#endTestCaseResult", "")).is_err());
        assert!(verify(a, &format!("{Q}{Q}")).is_err());
        assert!(verify("dEQP-VK.a\ndEQP-VK.a", Q).is_err());
        assert!(verify("dEQP-VK.a\ndEQP-VK.b", Q).is_err());
        assert!(verify(a, &Q.replace("dEQP-VK.a", "dEQP-VK.z")).is_err());
    }
}
