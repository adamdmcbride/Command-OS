//! Compare the exact requested case set to complete dEQP/CTS QPA records.
use std::{
    collections::{BTreeMap, BTreeSet},
    env, fs,
    path::Path,
};

pub(crate) fn verify(list: &str, log: &str) -> Result<BTreeMap<String, String>, String> {
    let mut pending = BTreeSet::new();
    for id in list.lines() {
        if id.trim().is_empty() || !pending.insert(id) {
            return Err(format!("empty or repeated ID {id}"));
        }
    }
    if pending.is_empty() {
        return Err("no cases requested".into());
    }
    let mut results = BTreeMap::new();
    let mut current = None;
    let mut status = None;
    for line in log.lines().map(str::trim) {
        if let Some(id) = line.strip_prefix("#beginTestCaseResult ") {
            if current.is_some() || !pending.remove(id) {
                return Err(format!("unexpected record {id}"));
            }
            current = Some(id);
        } else if let Some(result) = line.strip_prefix("<Result StatusCode=\"") {
            let (code, _) = result.split_once('"').ok_or("incomplete status")?;
            if status.is_some() || current.is_none() || code.is_empty() {
                return Err("invalid result".into());
            }
            status = Some(code);
        } else if line == "#endTestCaseResult" {
            let id = current.take().ok_or("record without ID")?;
            let code = status.take().ok_or("record without result")?;
            results.insert(id.to_string(), code.to_string());
        } else if line.starts_with("#terminateTestCaseResult") {
            return Err(format!("terminated test {:?}", current));
        }
    }
    if !pending.is_empty() || current.is_some() {
        return Err(format!("{} pending, open {:?}", pending.len(), current));
    }
    Ok(results)
}

fn read_run(path: &Path) -> Result<BTreeMap<String, String>, String> {
    let read = |name: &str| {
        fs::read_to_string(path.join(name)).map_err(|e| format!("{} / {name}: {e}", path.display()))
    };
    verify(&read("list.txt")?, &read("results.qpa")?)
        .map_err(|e| format!("{}: {e}", path.display()))
}

fn retain_passes(
    previous: &BTreeMap<String, String>,
    current: &BTreeMap<String, String>,
) -> Result<usize, String> {
    let mut checked = 0;
    for (id, status) in previous {
        if status == "Pass" {
            let code = current.get(id).map(String::as_str).unwrap_or("absent");
            if code != "Pass" {
                return Err(format!("{id}: Pass became {code}"));
            }
            checked += 1;
        }
    }
    if checked == 0 {
        return Err("no passing controls".into());
    }
    Ok(checked)
}

fn main() -> Result<(), String> {
    let mut args = env::args().skip(1).peekable();
    let baseline = if args.peek().is_some_and(|s| s == "--compare") {
        args.next();
        let path = args.next().ok_or("expected reference directory")?;
        Some(read_run(Path::new(&path))?)
    } else {
        None
    };
    let mut total = 0;
    let mut errors = 0;
    for path in args {
        let result = read_run(Path::new(&path))?;
        if let Some(previous) = &baseline {
            let passed = retain_passes(previous, &result).map_err(|e| format!("{path}: {e}"))?;
            println!("{path} retained {passed} passes");
        }
        let mut count = BTreeMap::new();
        for (case, status) in &result {
            *count.entry(status).or_insert(0) += 1;
            if !matches!(status.as_str(), "Pass" | "NotSupported") {
                errors += 1;
                eprintln!("{path}\t{case}\t{status}");
            }
        }
        println!("{path} {} complete {count:?}", result.len());
        total += result.len();
    }
    if total == 0 || errors > 0 {
        return Err(format!("{errors} failing or unclassified out of {total}"));
    }
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    const ONE: &str="#beginTestCaseResult a\n <Result StatusCode=\"Pass\">Success</Result>\n#endTestCaseResult\n";
    #[test]
    fn supported_and_unsupported() {
        let both = format!(
            "{}{}",
            ONE,
            ONE.replace("Result a", "Result b")
                .replace("Pass", "NotSupported")
        );
        let found = verify("a\nb\n", &both).unwrap();
        assert_eq!(found["a"], "Pass");
        assert_eq!(found["b"], "NotSupported");
    }
    #[test]
    fn support_loss_is_a_regression() {
        let control = verify("a", ONE).unwrap();
        let skipped = verify("a", &ONE.replace("Pass", "NotSupported")).unwrap();
        assert!(retain_passes(&control, &skipped).is_err());
        assert!(retain_passes(&control, &BTreeMap::new()).is_err());
        assert!(retain_passes(&skipped, &control).is_err());
        assert_eq!(retain_passes(&control, &control).unwrap(), 1);
    }
    #[test]
    fn retains_failure() {
        assert_eq!(
            verify("a", &ONE.replace("Pass", "Fail")).unwrap()["a"],
            "Fail"
        );
    }
    #[test]
    fn rejects_bad_records() {
        for bad in [
            ONE.repeat(2),
            ONE.replace("#endTestCaseResult", ""),
            ONE.replace("Result a", "Result b"),
            ONE.replace("#endTestCaseResult", "#terminateTestCaseResult"),
            ONE.replace(
                "#endTestCaseResult",
                "<Result StatusCode=\"Pass\"/>\n#endTestCaseResult",
            ),
        ] {
            assert!(verify("a", &bad).is_err());
        }
        assert!(verify("a\na", ONE).is_err());
        assert!(verify("a\nb", ONE).is_err());
    }
}
