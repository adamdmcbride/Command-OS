//! Re-evaluate the original Iris68 corpus and additional workloads separately.
#[allow(dead_code)]
#[path = "../iris67/cases.rs"]
mod cases;
#[allow(dead_code)]
#[path = "../iris68/verify.rs"]
mod hardware;
#[path = "tiles/check.rs"]
mod tiled;
use std::{collections::BTreeMap, env, fs, path::Path};

type Outcomes = BTreeMap<String, String>;

fn get(path: &Path, name: &str) -> Result<String, String> {
    fs::read_to_string(path.join(name)).map_err(|e| format!("{} / {name}: {e}", path.display()))
}

fn run(path: &Path, list: &str) -> Result<Outcomes, String> {
    if get(path, "list.txt")? != list {
        return Err(format!("{}: unpinned case list", path.display()));
    }
    let qpa = get(path, "results.qpa")?;
    cases::verify(list, &qpa)
}

fn compare(old: &Outcomes, new: &Outcomes) -> Result<(usize, usize), String> {
    if old.keys().ne(new.keys()) {
        return Err("different test IDs".into());
    }
    let (mut fixed, mut left) = (0, 0);
    for (id, now) in new {
        match (old[id].as_str(), now.as_str()) {
            ("Pass", "Pass") => {}
            ("NotSupported", "Pass") => fixed += 1,
            ("NotSupported", "NotSupported") => left += 1,
            (then, status) => return Err(format!("{id} changed from {then} to {status}")),
        }
    }
    Ok((fixed, left))
}

// The two revision suites are mutually exclusive by construction.
// Require identical outcomes on every other workload.
fn compare_revision(v2: &Outcomes, v1: &Outcomes) -> Result<Outcomes, String> {
    if v1.keys().ne(v2.keys()) {
        return Err("missing revision test".into());
    }
    let mut both = v2.clone();
    for (case, now) in v1 {
        let prior = &v2[case];
        let expected = if case.contains(".dithering.v1.") {
            ("NotSupported", "Pass")
        } else if case.contains(".dithering.v2.") {
            ("Pass", "NotSupported")
        } else {
            (prior.as_str(), prior.as_str())
        };
        if (prior.as_str(), now.as_str()) != expected {
            return Err(format!("unexpected revision change for {case}"));
        }
        if now == "Pass" {
            both.insert(case.clone(), now.clone());
        }
    }
    Ok(both)
}

fn check_driver(path: &Path, tag: &str, bits: u32, game: bool) -> Result<(), String> {
    let expected = if game {
        vec![
            "PASS 200 frames, 13107200 pixels, 13107200 fill words,".into(),
            "hash a3c2b1aa51212b25".into(),
            "Iris 5100".into(),
        ]
    } else {
        vec![
            "Test run totals:".into(),
            "vulkan-cts-1.4.7.1-0-g0d18b347943e5e843529a05c95220e27fe30c538".into(),
        ]
    };
    hardware::verify(
        &get(path, "run.log")?,
        &format!("lab69/{tag}/graphics/lib{bits}/libcommand_hasvk27.so"),
        &expected,
    )
}

fn main() -> Result<(), String> {
    let args: Vec<_> = env::args().collect();
    if args.len() != 3 {
        return Err("usage: audit PRIVATE_RESULTS BUILD_TAG".into());
    }
    let root = Path::new(&args[1]);
    let tag = &args[2];
    let expected_skips = match tag.as_str() {
        "g" => include_str!("tests/g-skips.txt"),
        "j" => include_str!("tests/j-skips.txt"),
        "p" | "q" => include_str!("tests/p-skips.txt"),
        "s" => include_str!("tests/s-skips.txt"),
        "v" => include_str!("tests/v-skips.txt"),
        "z" => include_str!("tests/z-skips.txt"),
        _ => return Err("unknown build".into()),
    };
    let mut previous = BTreeMap::new();
    for bits in [64, 32] {
        if tag == "z" {
            for level in [10, 15] {
                let path = root.join(format!("z69-tile{level}{bits}"));
                tiled::verify_tiled(&get(&path, "run.log")?, bits, level)?;
                println!("{bits} independent tiled level {level} verified");
            }
        }
        let mut gains = 0;
        let mut additional = 0;
        let mut skips = 0;
        for (suite, list, before, baseline_skips) in [
            (
                "rt",
                include_str!("../iris67/tests/lists/rt.txt"),
                "d68-rt",
                47,
            ),
            (
                "vk",
                include_str!("../iris67/tests/lists/vk.txt"),
                "e68-vk-",
                45,
            ),
            ("bias", include_str!("tests/bias.txt"), "", 0),
            ("packed", include_str!("tests/packed.txt"), "", 0),
            ("dither", include_str!("tests/dither.txt"), "", 0),
            ("asextra", include_str!("tests/asextra.txt"), "", 0),
            ("snorm", include_str!("tests/snorm.txt"), "", 0),
            ("micro", include_str!("tests/micro.txt"), "", 0),
            ("opacity", include_str!("tests/opacity.txt"), "", 0),
            ("khr", include_str!("tests/khr.txt"), "", 0),
            ("khr12", include_str!("tests/khr12.txt"), "", 0),
            ("khrextra", include_str!("tests/khrextra.txt"), "", 0),
            ("dac", include_str!("tests/dac.txt"), "", 0),
            ("bcold", include_str!("tests/bcold.txt"), "", 0),
            ("bc1", include_str!("tests/bc1.txt"), "", 0),
            ("bc2", include_str!("tests/bc2.txt"), "", 0),
            ("bc3", include_str!("tests/bc3.txt"), "", 0),
            ("sweep", include_str!("tests/sweep.txt"), "", 0),
            ("sweepextra", include_str!("tests/sweepextra.txt"), "", 0),
            ("deep", include_str!("tests/deep.txt"), "", 0),
        ] {
            if !matches!(tag.as_str(), "p" | "q" | "s" | "v" | "z")
                && (suite.starts_with("khr") || suite.starts_with("bc") || suite == "dac")
            {
                continue;
            }
            if tag != "z" && matches!(suite, "sweep" | "sweepextra" | "deep") {
                continue;
            }
            if tag == "g" && matches!(suite, "micro" | "opacity") {
                continue;
            }
            let path = root.join(format!("{tag}69-{suite}{bits}"));
            let now = run(&path, list)?;
            check_driver(&path, tag, bits, false)?;
            if get(&path, "exit.status")?.trim() != "0" {
                return Err(format!("{suite}{bits} incomplete"));
            }
            if bits == 64 {
                previous.insert(suite, now.clone());
            } else if previous.get(suite) != Some(&now) {
                return Err(format!("{suite}: different results by ABI"));
            }
            if before.is_empty() {
                let allowed = if suite == "dac" {
                    include_str!("tests/dac-skips.txt")
                } else {
                    ""
                };
                let mut unsupported = 0;
                for (case, status) in &now {
                    let expect = if allowed.lines().any(|s| s == case) {
                        unsupported += 1;
                        "NotSupported"
                    } else {
                        "Pass"
                    };
                    if status != expect {
                        return Err(format!("{case}: {status}"));
                    }
                }
                if unsupported != allowed.lines().count() {
                    return Err(format!("{suite}: bad skip list"));
                }
                if suite == "dither" {
                    let mapped = include_str!("tests/v2.txt");
                    if mapped.lines().count() != 11
                        || !mapped.lines().all(|id| now.contains_key(id))
                    {
                        return Err("missing dynamic-rendering dither case".into());
                    }
                }
                println!(
                    "{bits} {suite} {} supplemental passes, {unsupported} unsupported",
                    now.len() - unsupported
                );
                continue;
            }
            let old = run(&root.join(format!("{before}{bits}")), list)?;
            let (fixed, left) = compare(&old, &now)?;
            for (id, result) in &now {
                if (result == "NotSupported") != expected_skips.lines().any(|v| v == id) {
                    return Err(format!("{suite} {id}: inconsistent with build {tag}"));
                }
            }
            if fixed + left != baseline_skips {
                return Err(format!("{suite}: wrong baseline"));
            }
            gains += fixed;
            skips += left;
            println!(
                "{bits} {suite} {} pass, {fixed} new, {left} unsupported",
                now.len() - left
            );
        }
        if matches!(tag.as_str(), "s" | "v" | "z") {
            let path = root.join(format!("{tag}69-heaps{bits}"));
            check_driver(&path, tag, bits, false)?;
            let results = run(&path, include_str!("tests/heaps.txt"))?;
            if results.len() != 4
                || results.values().any(|s| s != "Pass")
                || get(&path, "exit.status")?.trim() != "0"
            {
                return Err("incomplete host heap test".into());
            }
        }
        if matches!(tag.as_str(), "v" | "z") {
            let path = root.join(format!("{tag}69-stencil{bits}"));
            check_driver(&path, tag, bits, false)?;
            let results = run(&path, include_str!("tests/stencil.txt"))?;
            if results.len() != 2
                || results.values().any(|s| s != "Pass")
                || get(&path, "exit.status")?.trim() != "0"
            {
                return Err("incomplete stencil test".into());
            }
        }
        if matches!(tag.as_str(), "q" | "s" | "v" | "z") {
            let v1 = root.join(format!("{tag}69-vk1{bits}"));
            let extra = root.join(format!("{tag}69-dither1{bits}"));
            for path in [&v1, &extra] {
                check_driver(path, tag, bits, false)?;
                if get(path, "exit.status")?.trim() != "0" {
                    return Err("incomplete revision 1 run".into());
                }
            }
            let legacy = run(&v1, include_str!("../iris67/tests/lists/vk.txt"))?;
            let all = run(&extra, include_str!("tests/dither1.txt"))?;
            if all.len() != 470 || all.values().any(|v| v != "Pass") {
                return Err("revision 1 supplemental suite did not pass".into());
            }
            let modern = &previous["vk"];
            let joined = compare_revision(modern, &legacy)?;
            let (extra_pass, _) = compare(modern, &joined)?;
            let expected = if matches!(tag.as_str(), "v" | "z") {
                273
            } else if tag == "s" {
                271
            } else {
                267
            };
            let combined = if tag == "z" {
                include_str!("tests/sweep-skips.txt")
            } else if tag == "v" {
                include_str!("tests/stencil-skips.txt")
            } else if tag == "s" {
                include_str!("tests/heap-skips.txt")
            } else {
                include_str!("tests/v1-skips.txt")
            };
            if extra_pass != 11 || legacy.values().filter(|s| *s == "Pass").count() != expected {
                return Err("wrong revision counts".into());
            }
            for (id, status) in joined.iter().chain(previous["rt"].iter()) {
                if (status == "NotSupported") != combined.lines().any(|s| s == id) {
                    return Err(format!("wrong combined outcome for {id}"));
                }
            }
            additional = extra_pass;
            println!("{bits} rev1 {expected}/277, 470 supplemental passes, {extra_pass} additional across profiles");
        }
        if skips != expected_skips.lines().count() {
            return Err("skip list contains unknown or duplicate IDs".into());
        }
        check_driver(&root.join(format!("{tag}69-game{bits}")), tag, bits, true)?;
        for layout in ["general", "optimal"] {
            let marker = format!("layouts {}", layout.to_ascii_uppercase());
            let mut micros = Vec::new();
            for rep in 1..=3 {
                let path = root.join(format!("{tag}69-{layout}{rep}-{bits}"));
                check_driver(&path, tag, bits, true)?;
                let log = get(&path, "run.log")?;
                if !log.lines().any(|line| line == marker) {
                    return Err(format!("wrong layout in {}", path.display()));
                }
                let value = log
                    .split_once(" median_us ")
                    .and_then(|(_, tail)| tail.split_whitespace().next())
                    .and_then(|s| s.parse::<f64>().ok())
                    .filter(|v| v.is_finite() && *v > 0.)
                    .ok_or("bad timing")?;
                micros.push(value);
            }
            micros.sort_by(f64::total_cmp);
            println!("{bits} {layout} median of three {:.3} us", micros[1]);
        }
        println!("{bits} Project 4 verified, {gains}/92 newly passing, {skips} still unsupported");
        if additional > 0 {
            println!(
                "{bits} across profiles: {}/92 newly passing, {} unsupported",
                gains + additional,
                skips - additional
            );
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn revision_change_cannot_hide_loss_or_fabricate_a_pass() {
        let a = Outcomes::from([
            ("x.dithering.v1.a".into(), "NotSupported".into()),
            ("x.dithering.v2.a".into(), "Pass".into()),
            ("other".into(), "Pass".into()),
        ]);
        let mut b = a.clone();
        b.insert("x.dithering.v1.a".into(), "Pass".into());
        assert!(compare_revision(&a, &b).is_err());
        b.insert("x.dithering.v2.a".into(), "NotSupported".into());
        assert!(compare_revision(&a, &b)
            .unwrap()
            .values()
            .all(|s| s == "Pass"));
        b.insert("other".into(), "NotSupported".into());
        assert!(compare_revision(&a, &b).is_err());
    }
    #[test]
    fn rejects_swapped_skips_and_new_failures() {
        let a = Outcomes::from([
            ("x".into(), "Pass".into()),
            ("y".into(), "NotSupported".into()),
        ]);
        let mut b = a.clone();
        b.insert("y".into(), "Pass".into());
        assert_eq!(compare(&a, &b), Ok((1, 0)));
        b.insert("x".into(), "NotSupported".into());
        assert!(compare(&a, &b).is_err());
        b.insert("x".into(), "Fail".into());
        assert!(compare(&a, &b).is_err());
        b.remove("x");
        assert!(compare(&a, &b).is_err());
    }
}
