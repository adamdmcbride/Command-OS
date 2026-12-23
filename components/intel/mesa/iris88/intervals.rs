// SPDX-License-Identifier: MIT
//! Host intervals only. Merge overlapping and nested calls, even across threads.
#[path = "../iris87/hardware.rs"]
#[allow(dead_code)]
mod prior;
use std::{env, fs, path::Path};

#[derive(Clone, Debug)]
struct Span<'a> {
    op: &'a str,
    amount: u64,
    start: u64,
    end: u64,
}
fn span(line: &str) -> Option<Span<'_>> {
    let mut words = line.split_whitespace();
    if words.next()? != "hsw_span" {
        return None;
    }
    let op = words.next()?;
    let amount = words.next()?.parse().ok()?;
    let start = words.next()?.parse().ok()?;
    let end = words.next()?.parse().ok()?;
    if !op.starts_with("anv_") || start == 0 || end < start || words.next().is_some() {
        return None;
    }
    Some(Span {
        op,
        amount,
        start,
        end,
    })
}

fn covered(spans: &[Span<'_>], select: impl Fn(&str) -> bool) -> u64 {
    let mut times: Vec<_> = spans
        .iter()
        .filter(|s| select(s.op))
        .map(|s| (s.start, s.end))
        .collect();
    times.sort_unstable();
    let (mut until, mut total) = (0, 0);
    for (start, end) in times {
        total += end.saturating_sub(until.max(start));
        until = until.max(end);
    }
    total
}
fn result<'a>(log: &'a str, case: &str) -> &'a str {
    let header = format!("Test case '{case}'..");
    let mut matches = log.split(&header);
    matches.next();
    let block = matches.next().unwrap();
    assert!(matches.next().is_none());
    let (body, tail) = block.split_once("\n  Pass (").unwrap();
    assert!(!body.contains("Test case '") && tail.contains(')'));
    body
}
// Bounds between calls in the unmodified compute workload. The last
// interval includes the fence wait and host validation, never pure GPU time.
fn ray_gaps(spans: &[Span<'_>]) -> Option<[u64; 3]> {
    let one = |op: &str, size: u64| {
        let mut found = spans.iter().filter(|s| s.op == op && s.amount == size);
        let first = found.next()?;
        found.next().is_none().then_some(first)
    };
    let input = one("anv_MapMemory", 256 << 20)?;
    let output = one("anv_AllocateMemory", 64 << 20)?;
    let mapped = one("anv_MapMemory", 64 << 20)?;
    // The AS builder can create several other pipelines before the input.
    let pipe = spans
        .iter()
        .filter(|s| s.op == "anv_CreateComputePipelines" && s.amount == 1 && s.start >= mapped.end)
        .min_by_key(|s| s.start)?;
    let submit = spans
        .iter()
        .find(|s| s.op == "anv_queue_submit" && s.amount > 0 && s.start >= pipe.end)?;
    let free = spans
        .iter()
        .filter(|s| s.op == "anv_FreeMemory" && s.start >= submit.end)
        .map(|s| s.start)
        .min()?;
    if mapped.start < output.end {
        return None;
    }
    Some([
        output.start.checked_sub(input.end)?,
        pipe.start.checked_sub(mapped.end)?,
        free - submit.end,
    ])
}
fn main() {
    let root = env::args_os().nth(1).unwrap();
    if env::args_os().nth(2).as_deref() == Some(std::ffi::OsStr::new("--model")) {
        model(Path::new(&root));
        return;
    }
    println!("stage\tcase\tcase_us\tcalls\tbytes_requested\tdevice_us\talloc_us\tmap_us\tpipeline_us\tsubmit_us\texec_ioctl_us\twait_us\tcovered_us\tunattributed_us\tinput_gap_us\toutput_gap_us\tafter_submit_us\tmax_exec_us\tfirst_map_gap_us");
    let small = env::args().nth(2).is_some_and(|arg| {
        assert_eq!(arg, "--small");
        true
    });
    let order: &[&str] = if small {
        &["cts128-32", "cts128-64"]
    } else {
        &["cts832-32", "cts384-32", "cts384-64", "cts832-64"]
    };
    for mode in order {
        let path = Path::new(&root)
            .join(if small { "small/physical" } else { "physical" })
            .join(mode);
        let log = fs::read_to_string(path.join("run.log")).unwrap();
        let qpa = fs::read_to_string(path.join("results.qpa")).unwrap();
        prior::selected(&qpa).unwrap();
        for case in include_str!("../iris83/matched/cases.txt").lines() {
            let body = result(&log, case);
            let spans: Vec<_> = body
                .lines()
                .filter(|s| s.contains("hsw_span"))
                .map(|s| span(s).expect("bad interval"))
                .collect();
            let duration = qpa
                .split_once(&format!("#beginTestCaseResult {case}\n"))
                .unwrap()
                .1
                .split_once("#endTestCaseResult")
                .unwrap()
                .0;
            let mut elapsed = duration
                .lines()
                .filter(|s| s.contains("Name=\"TestDuration\""));
            let us = elapsed
                .next()
                .unwrap()
                .split_once("Unit=\"us\">")
                .unwrap()
                .1
                .strip_suffix("</Number>")
                .unwrap()
                .parse::<u64>()
                .unwrap();
            assert!(elapsed.next().is_none());
            let bytes: u64 = spans
                .iter()
                .filter(|s| s.op == "anv_AllocateMemory")
                .map(|s| s.amount)
                .sum();
            let total = covered(&spans, |_| true) / 1000;
            let times = [
                covered(&spans, |s| {
                    matches!(s, "anv_CreateDevice" | "anv_DestroyDevice")
                }),
                covered(&spans, |s| s == "anv_AllocateMemory"),
                covered(&spans, |s| s == "anv_MapMemory"),
                covered(&spans, |s| s.contains("Create") && s.contains("Pipelines")),
                covered(&spans, |s| s == "anv_queue_submit"),
                covered(&spans, |s| s == "anv_gem_execbuffer"),
                covered(&spans, |s| {
                    matches!(s, "anv_QueueWaitIdle" | "anv_gem_wait")
                }),
            ];
            if case.contains(".level_12") {
                assert!(bytes >= 320 * 1024 * 1024 && times[3] > 0 && times[4] > 0 && times[5] > 0);
            }
            print!("{mode}\t{case}\t{us}\t{}\t{bytes}", spans.len());
            for ns in times {
                print!("\t{}", ns / 1000);
            }
            print!("\t{total}\t{}", i128::from(us) - i128::from(total));
            if case.contains(".level_12") {
                let [a, b, c] = ray_gaps(&spans).expect("missing ray boundary");
                print!("\t{}\t{}\t{}", a / 1000, b / 1000, c / 1000);
            } else {
                print!("\tNA\tNA\tNA");
            }
            let peak = spans
                .iter()
                .filter(|s| s.op == "anv_gem_execbuffer")
                .map(|s| s.end - s.start)
                .max()
                .unwrap_or_default();
            print!("\t{}", peak / 1000);
            if case.contains(".timeline_semaphore.") {
                let mut calls = spans.iter().skip_while(|s| s.op != "anv_MapMemory");
                let map = calls.next().unwrap();
                let alloc = calls.next().unwrap();
                assert_eq!(
                    (map.amount, alloc.op, alloc.amount),
                    (512, "anv_AllocateMemory", 512)
                );
                println!("\t{}", alloc.start.checked_sub(map.end).unwrap() / 1000);
            } else {
                println!("\tNA");
            }
        }
    }
}
#[test]
fn union_handles_nesting_and_concurrency() {
    let data = [
        "hsw_span anv_inner 0 14 18",
        "hsw_span anv_outer 1 10 20",
        "hsw_span anv_peer 1 16 23",
        "hsw_span anv_later 0 24 29",
    ]
    .map(|s| span(s).unwrap());
    assert_eq!(covered(&data, |_| true), 18);
    assert_eq!(covered(&data, |s| s == "anv_inner"), 4);
    assert_eq!(covered(&[], |_| true), 0);
}
#[test]
fn reject_truncated_and_reversed() {
    for line in [
        "hsw_span anv_map 1 10",
        "hsw_span anv_map 1 9 7",
        "hsw_span anv_map 1 3 8 junk",
        "hsw_span anv_map -1 2 3",
    ] {
        assert!(span(line).is_none());
    }
}

fn model(lab: &Path) {
    let read = |name: String| fs::read_to_string(lab.join("offline").join(name)).unwrap();
    for b in [32, 64] {
        let control = read(format!("mixed-span-{b}-0.log"));
        let tracing = read(format!("mixed-span-{b}-1.log"));
        assert_eq!(
            control,
            read(format!("../../lab87/offline/plain-compact-{b}-1-0.log"))
        );
        assert!(control
            .lines()
            .eq(tracing.lines().filter(|s| !s.starts_with("hsw_span "))));
        for m in [0, 1] {
            assert_eq!(read(format!("mixed-span-{b}-{m}.exit")).trim(), "16");
        }
        assert!(!control.contains("hsw_span"));
        assert_eq!(
            control
                .matches("WORDS verified=2576 digest=7d5d1567f2c78059")
                .count(),
            23
        );
        assert!(control.ends_with("fill_words=1048576 mismatches=243520\n"));
        let events = |s: &str| {
            s.lines()
                .filter(|l| l.starts_with("hsw_span "))
                .map(|l| span(l).unwrap().end)
                .count()
        };
        assert_eq!(events(&tracing), 125);
        let ray = read(format!("span-{b}-384-level.log"));
        assert!(ray.contains("MODEL bos=10 relocs=110"));
        let mut spans: Vec<_> = ray.lines().filter_map(span).collect();
        assert!(spans
            .iter()
            .any(|s| s.op == "anv_queue_submit" && s.amount == 1));
        assert!(read(format!("model{b}.txt")).contains("Ray 0: expected 2 and found 4294967295"));
        assert!(ray_gaps(&spans).is_none());
        // Simulate only the missing end marker to test the parser on the recorded prefix.
        let end = spans.last().unwrap().end;
        spans.push(Span {
            op: "anv_FreeMemory",
            amount: 0,
            start: end + 1,
            end: end + 2,
        });
        assert_eq!(ray_gaps(&spans).unwrap()[2], 1);
        println!("{b}: structural checks passed. No GPU execution. Mixed fills mismatch, ray output untouched, incomplete.");
    }
}
