// SPDX-License-Identifier: MIT
//! Emit matched per-case durations in microseconds across the six archived runs.
#[path = "hardware.rs"]
#[allow(dead_code)]
mod hw;
use std::fs;
fn main() {
    let mut rows = Vec::new();
    let cases = include_str!("../iris83/matched/cases.txt");
    let paths = [
        "../lab83/quick14/joint",
        "../lab84/trial/first-64",
        "../lab84/trial/repeat-64",
        "../lab85/physical/i686-32",
        "physical/cts-on-32",
        "physical/cts-on-64",
    ];
    for path in paths {
        let q = fs::read_to_string(format!("{path}/results.qpa")).unwrap();
        let timeline = hw::selected(&q).unwrap();
        let mut times = Vec::new();
        for case in cases.lines() {
            let start = format!("#beginTestCaseResult {case}\n");
            let body = q
                .split_once(&start)
                .unwrap()
                .1
                .split_once("#endTestCaseResult")
                .unwrap()
                .0;
            let mut duration = body.lines().filter(|s| s.contains("Name=\"TestDuration\""));
            let us = duration
                .next()
                .unwrap()
                .split_once("Unit=\"us\">")
                .unwrap()
                .1
                .strip_suffix("</Number>")
                .unwrap()
                .parse::<u64>()
                .unwrap();
            assert!(duration.next().is_none());
            if case.contains(".timeline_semaphore.") {
                assert_eq!(timeline, us);
            }
            times.push(us);
        }
        assert_eq!(times.len(), 24);
        rows.push(times);
    }
    print!("case\tJointV_x64_us\tIris84_first_x64_us\tIris84_repeat_x64_us\tIris85_i686_us");
    println!("\tIris87_i686_us\tIris87_x64_us");
    for (n, case) in cases.lines().enumerate() {
        print!("{case}");
        for row in &rows {
            print!("\t{}", row[n]);
        }
        println!();
    }
}
