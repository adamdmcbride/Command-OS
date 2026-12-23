//! Validate a targeted comparison. Never infer performance from CTS pass counts.
#[path = "../../iris67/cases.rs"]
#[allow(dead_code)]
mod cases;
#[path = "../../iris68/verify.rs"]
#[allow(dead_code)]
mod hardware;
use std::{fs, path::Path};
const LIST: &str = include_str!("cases.txt");
const CTS: &str = "2c31af8442b5ccfe35c9ee9f977bfcb864eab8db2aeeff000dc4e8c870de4d9e";
fn read(p: &Path, n: &str) -> String {
    fs::read_to_string(p.join(n)).unwrap_or_else(|e| panic!("{} {n}: {e}", p.display()))
}
fn main() {
    let base = std::env::args_os().nth(1).unwrap();
    let mut columns = vec![];
    assert_eq!(LIST.lines().count(), 24);
    for (profile, suffix) in [
        (
            "stock",
            "opt/command-os/graphics/lib/libvulkan_intel_hasvk.so",
        ),
        ("joint", "mesa27-joint-v/lib64/libvulkan_intel_hasvk.so"),
        ("candidate", "grid83/graphics/lib64/libcommand_hasvk27.so"),
    ] {
        let p = Path::new(&base).join(profile);
        let bin = read(&p, "bin.sums");
        let driver = bin.lines().nth(1).unwrap().split_once("  ").unwrap();
        assert!(driver.1.ends_with(&format!("/{suffix}")));
        assert_eq!(driver.0.len(), 64);
        assert!(driver.0.bytes().all(|c| c.is_ascii_hexdigit()));
        match profile {
            "joint" => assert_eq!(
                driver.0,
                "4fcaaa6cc47adaab671065f288cf4e850de4cdf190f68065058650b8e0ec6c4d"
            ),
            "candidate" => assert_eq!(
                driver.0,
                "039434ef73fc119c38d2437e1279b1d24e3108275050ea3c8a235ad7a5972f3d"
            ),
            "stock" => assert_eq!(
                driver.0,
                "0013465ff3db5184b2a2403d98238b3d22c9c928b8599f6afb654a4b04a4019d"
            ),
            _ => unreachable!(),
        }
        assert_eq!(
            bin.lines().next().unwrap().split_whitespace().next(),
            Some(CTS)
        );
        assert_eq!(read(&p, "list.txt"), LIST);
        let qpa = read(&p, "results.qpa");
        for marker in [
            "#sessionInfo deviceID 0xa2e",
            "#sessionInfo vendorID 0x8086",
            "#sessionInfo releaseId 0x0d18b347",
            "#beginSession",
            "#endSession",
        ] {
            assert_eq!(qpa.lines().filter(|l| *l == marker).count(), 1);
        }
        let result = cases::verify(LIST, &qpa).unwrap();
        let run = read(&p, "run.log");
        let count = |k: &str| result.values().filter(|s| s.as_str() == k).count();
        eprintln!(
            "{profile} {} pass={} unsupported={} failed={} other={}",
            driver.0,
            count("Pass"),
            count("NotSupported"),
            count("Fail"),
            result.len() - count("Pass") - count("NotSupported") - count("Fail")
        );
        assert_eq!(read(&p, "exit.status").trim(), "0");
        hardware::verify(&run, suffix, &["DONE!".into()]).unwrap();
        assert!(run
            .lines()
            .any(|l| l.starts_with(&format!("library={} loaded=1 ", driver.1))));
        columns.push(result);
    }
    println!("case\tstock\tjoint\tcandidate");
    for id in LIST.lines() {
        println!(
            "{id}\t{}\t{}\t{}",
            columns[0][id], columns[1][id], columns[2][id]
        );
    }
}
#[test]
fn matched() {
    assert_eq!(LIST.lines().count(), 24);
    assert!(!LIST.contains("level_15"));
    let input=format!("#beginSession\n{}#endSession\n",LIST.lines().map(|id|format!("#beginTestCaseResult {id}\n<Result StatusCode=\"NotSupported\">Unavailable</Result>\n#endTestCaseResult\n")).collect::<String>());
    let r = cases::verify(LIST, &input).unwrap();
    assert_eq!(
        r.values().filter(|s| s.as_str() == "NotSupported").count(),
        24
    );
    assert!(cases::verify(LIST, &input.replace("level_12", "level_15")).is_err());
    assert!(cases::verify(LIST, &input.repeat(2)).is_err());
}
