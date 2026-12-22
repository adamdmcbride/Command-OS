// SPDX-License-Identifier: MIT
//! Audit one original WebGL 3944321 /finish report against an independent
//! list of included page URLs. The reporter emits lines, not a JSON document.
use std::{collections::BTreeSet, env, fs::File, io::Read, process::ExitCode};

type Result<T> = std::result::Result<T, &'static str>;

fn check(ok: bool, message: &'static str) -> Result<()> {
    if ok {
        Ok(())
    } else {
        Err(message)
    }
}

fn load(path: &str) -> Result<String> {
    const LIMIT: u64 = 32 * 1024 * 1024;
    let mut data = String::new();
    File::open(path)
        .map_err(|_| "open")?
        .take(LIMIT + 1)
        .read_to_string(&mut data)
        .map_err(|_| "read")?;
    check(data.len() as u64 <= LIMIT, "size limit")?;
    Ok(data)
}

fn number(text: &str) -> Result<u64> {
    let n: u32 = text.parse().map_err(|_| "counter")?;
    check(n.to_string() == text, "noncanonical counter")?;
    Ok(n.into())
}

fn valid_url(url: &str) -> Result<()> {
    check(
        !url.is_empty()
            && url == url.trim()
            && !url.contains('"')
            && !url.chars().any(char::is_control),
        "invalid URL",
    )
}

#[derive(Default, Debug, PartialEq)]
struct Counts {
    pages: u64,
    passed: u64,
    total: u64,
    ok: u64,
    bad: u64,
    timeout: u64,
    skip: u64,
}

impl Counts {
    fn add(&mut self, n: u64, ok: u64, failed: u64, timeout: u64, skipped: u64) {
        self.pages += 1;
        self.passed += u64::from(n > 0 && n == ok);
        self.total += n;
        self.ok += ok;
        self.bad += failed - skipped;
        self.timeout += timeout;
        self.skip += skipped;
    }
}

fn audit(version: &str, manifest: &str, log: &str) -> Result<Counts> {
    check(matches!(version, "1.0.4" | "2.0.1"), "version")?;
    let mut selected = BTreeSet::new();
    for url in manifest.lines() {
        valid_url(url)?;
        check(selected.insert(url), "duplicate request")?;
    }
    check(!selected.is_empty(), "empty request")?;
    let mut lines = log.lines();
    check(
        lines.next() == Some("WebGL Conformance Test Results")
            && lines.next() == Some(format!("Version {version}").as_str()),
        "report identity",
    )?;
    let mut header = Vec::new();
    for l in lines.by_ref() {
        if l == "{" {
            break;
        }
        header.push(l);
    }
    let mut listed = [BTreeSet::new(), BTreeSet::new()];
    for (i, heading) in ["  \"failures\": [", "  \"timeouts\": ["]
        .iter()
        .enumerate()
    {
        check(lines.next() == Some(*heading), "missing list")?;
        loop {
            let row = lines.next().ok_or("short list")?;
            if row == "  ]," {
                break;
            }
            let url = row
                .strip_prefix("    \"")
                .and_then(|s| s.strip_suffix("\","))
                .ok_or("list format")?;
            check(listed[i].insert(url), "duplicate list entry")?;
        }
    }
    check(lines.next() == Some("  \"results\": {"), "missing results")?;
    let mut seen = BTreeSet::new();
    let mut all = Counts::default();
    let mut part = Counts::default();
    let (mut failed_pages, mut timeout_pages, mut skipped_pages) = (0, 0, 0);
    loop {
        let raw = lines.next().ok_or("missing results end")?;
        if raw == "  }," {
            break;
        }
        let (url, values) = raw
            .strip_prefix("    \"")
            .and_then(|s| s.strip_suffix('}'))
            .and_then(|s| s.split_once("\":{"))
            .ok_or("page format")?;
        valid_url(url)?;
        check(seen.insert(url), "duplicate page")?;
        let mut fields = values.split(',');
        let mut read = |key: &str| {
            fields
                .next()
                .and_then(|f| f.strip_prefix(key))
                .ok_or("page field")
        };
        let n = number(read("\"subtests\":")?)?;
        let ok = number(read("\"successful\":")?)?;
        let skipped = number(read("\"skipped\":")?)?;
        // Khronos includes every skipped subtest in the failure count.
        let failed = number(read("\"failed\":")?)?;
        let timeout = number(read("\"timedOut\":")?)?;
        let time: f64 = read("\"totalTime\":")?.parse().map_err(|_| "elapsed")?;
        check(
            time.is_finite() && time >= 0. && fields.next().is_none(),
            "elapsed or extra field",
        )?;
        check(
            skipped <= failed && ok + failed + timeout == n,
            "inconsistent counters",
        )?;
        check(
            listed[0].remove(url) == (failed > 0) && listed[1].remove(url) == (timeout > 0),
            "list mismatch",
        )?;
        failed_pages += u64::from(failed > 0);
        timeout_pages += u64::from(timeout > 0 && failed == 0);
        skipped_pages += u64::from(skipped > 0);
        all.add(n, ok, failed, timeout, skipped);
        if selected.remove(url) {
            part.add(n, ok, failed, timeout, skipped);
            if ok != n || n == 0 {
                eprintln!(
                    "INCOMPLETE {url} ok={ok} fail={} timeout={timeout} skip={skipped} total={n}",
                    failed - skipped
                );
            }
        } else {
            check(
                n > 0 && n == skipped,
                "unexpected work outside requested pages",
            )?;
        }
    }
    check(
        lines.next() == Some("}") && lines.next().is_none(),
        "report trailer",
    )?;
    check(
        selected.is_empty() && listed.iter().all(BTreeSet::is_empty),
        "missing page",
    )?;
    let verdict = if all.pages == all.passed {
        "PASS"
    } else {
        "FAIL"
    };
    let first = header
        .iter()
        .position(|s| s.starts_with("Test Summary:"))
        .ok_or("summary")?;
    let summary = &header[first..];
    check(
        summary.len() == 10
            && summary[0] == format!("Test Summary: {verdict} ({} tests):", all.pages)
            && summary[1].starts_with(&format!("{} subtests ran in ", all.total))
            && summary[1].ends_with(" seconds")
            && summary[7..] == ["", "-------------------", ""],
        "summary counts",
    )?;
    for (row, (kind, pages, tests)) in summary[2..7].iter().zip([
        ("PASSED", all.passed, all.ok),
        ("NOT PASSED", all.pages - all.passed, all.total - all.ok),
        ("FAILED", failed_pages, all.bad + all.skip),
        ("TIMED OUT", timeout_pages, all.timeout),
        ("SKIPPED", skipped_pages, all.skip),
    ]) {
        check(
            *row == format!("{kind}: {pages} tests, {tests} subtests"),
            "summary detail",
        )?;
    }
    Ok(part)
}

fn run() -> Result<bool> {
    let args: Vec<_> = env::args().skip(1).collect();
    let [version, pages, report] = args.as_slice() else {
        return Err("expected version, exact URL list and /finish file");
    };
    let c = audit(version, &load(pages)?, &load(report)?)?;
    println!(
        "SELECTED pages={} pages_pass={} subtests={} pass={} fail={} timeout={} skipped={}",
        c.pages, c.passed, c.total, c.ok, c.bad, c.timeout, c.skip
    );
    Ok(c.pages == c.passed)
}
fn main() -> ExitCode {
    match run() {
        Ok(true) => ExitCode::SUCCESS,
        Ok(false) => ExitCode::from(1),
        Err(reason) => {
            eprintln!("INVALID {reason}");
            ExitCode::from(2)
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    // The subset is intentionally a FAIL in the unfiltered harness summary.
    const TEXT: &str = r#"WebGL Conformance Test Results
Version 2.0.1
Generated on: fixture

Test Summary: FAIL (3 tests):
6 subtests ran in 0.20 seconds
PASSED: 1 tests, 2 subtests
NOT PASSED: 2 tests, 4 subtests
FAILED: 2 tests, 3 subtests
TIMED OUT: 0 tests, 1 subtests
SKIPPED: 2 tests, 2 subtests

-------------------

{
  "failures": [
    "b.html",
    "c.html",
  ],
  "timeouts": [
    "b.html",
  ],
  "results": {
    "a.html":{"subtests":2,"successful":2,"skipped":0,"failed":0,"timedOut":0,"totalTime":4.1}
    "b.html":{"subtests":3,"successful":0,"skipped":1,"failed":2,"timedOut":1,"totalTime":9}
    "c.html":{"subtests":1,"successful":0,"skipped":1,"failed":1,"timedOut":0,"totalTime":0}
  },
}"#;
    fn get(t: &str) -> Result<Counts> {
        audit("2.0.1", "a.html\nb.html\n", t)
    }
    #[test]
    fn mixed_skip_never_hides_failures() {
        assert_eq!(
            get(TEXT).unwrap(),
            Counts {
                pages: 2,
                passed: 1,
                total: 5,
                ok: 2,
                bad: 1,
                timeout: 1,
                skip: 1
            }
        );
        let c = audit("2.0.1", "a.html\nb.html\nc.html", TEXT).unwrap();
        assert_eq!((c.pages, c.passed, c.skip), (3, 1, 2));
    }
    #[test]
    fn excluded_only_skips() {
        let text = TEXT
            .replace("6 subtests ran", "4 subtests ran")
            .replace("2 tests, 4 subtests", "2 tests, 2 subtests")
            .replace("2 tests, 3 subtests", "2 tests, 2 subtests")
            .replace("0 tests, 1 subtests", "0 tests, 0 subtests")
            .replace("  \"timeouts\": [\n    \"b.html\",", "  \"timeouts\": [")
            .replace("\"subtests\":3", "\"subtests\":1")
            .replace("\"failed\":2,\"timedOut\":1", "\"failed\":1,\"timedOut\":0");
        let good = audit("2.0.1", "a.html", &text).unwrap();
        assert_eq!((good.pages, good.passed, good.ok), (1, 1, 2));
        assert!(audit("2.0.1", "a.html", TEXT).is_err());
        let part = get(&text).unwrap();
        assert_eq!((part.pages, part.passed, part.skip), (2, 1, 1));
    }
    #[test]
    fn inconsistent() {
        for (old, new) in [
            ("\"failed\":2", "\"failed\":0"),
            ("\"subtests\":3", "\"subtests\":4"),
            ("\"totalTime\":9", "\"totalTime\":NaN"),
            ("  \"timeouts\": [\n    \"b.html\",", "  \"timeouts\": ["),
            ("  \"results\": {", "  \"results\": {\n    \"b.html\":{}"),
            ("NOT PASSED: 2", "NOT PASSED: 1"),
            ("FAIL", "PASS"),
            ("3 tests):", "4 tests):"),
            ("\"c.html\",", "\"b.html\","),
            ("c.html\":", "b.html\":"),
            ("\"skipped\":1", "\"skipped\":3"),
            ("\"successful\":0", "\"successful\":4294967296"),
        ] {
            assert!(get(&TEXT.replacen(old, new, 1)).is_err(), "{old}");
        }
    }
    #[test]
    fn selection() {
        for pages in [
            "",
            "a.html\na.html",
            "a.html\nb.html\nd.html",
            " a.html\nb.html",
        ] {
            assert!(audit("2.0.1", pages, TEXT).is_err());
        }
        assert!(audit("1.0.4", "a.html\nb.html", TEXT).is_err());
    }
    #[test]
    fn truncated_or_concatenated() {
        for (i, _) in TEXT.char_indices() {
            assert!(get(&TEXT[..i]).is_err(), "{i}");
        }
        assert!(get(&TEXT.repeat(2)).is_err());
    }
}
