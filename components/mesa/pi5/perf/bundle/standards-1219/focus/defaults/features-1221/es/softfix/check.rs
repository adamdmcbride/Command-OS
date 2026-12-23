// SPDX-License-Identifier: MIT
use std::{env, fs, path::Path};
fn main() {
    let root = env::args().nth(1).expect("software replay directory");
    let read = |name: &str| fs::read_to_string(Path::new(&root).join(name)).unwrap();
    let bad = "word 0 actual=77777777 expected=abc00000\nFAIL readback gl=0 egl=0x3000\n";
    assert_eq!(read("rc"), "0\n");
    let mut passes = 0;
    let mut failures = 0;
    let mut words = 0;
    let mut check = |name: &str, mode: &str, err: &str, n: u32| {
        let (version, listed) = match mode {
            "reference" => ("4.6 (Core Profile)", 0),
            "software-es" => ("OpenGL ES 3.2", 1),
            _ => unreachable!(),
        };
        let mut line=format!("renderer=llvmpipe (LLVM 19.1.7, 128 bits) version={version} Mesa 27.0.0-devel (git-5040b58efe) listed={listed}\n");
        if err.is_empty() {
            let (calls, rejected, checks) = if n == 480 {
                (12, 0, 46)
            } else {
                (7, 6, 35 + n / 32)
            };
            line+=&format!("PASS mode={mode} calls={calls} errors_checked={rejected} api_checks={checks} readback_words={n}\n");
            passes += 1;
            words += n;
        } else {
            failures += 1;
        }
        assert_eq!(read(&format!("{name}.err")), err, "{name}");
        assert_eq!(read(&format!("{name}.out")), line, "{name}");
    };
    if env::args().nth(2).as_deref() == Some("joined") {
        for rep in 1..=2 {
            for mode in ["reference", "software-es"] {
                for app in ["feedback", "stride", "range"] {
                    check(&format!("{app}.{mode}{rep}"), mode, "", 320);
                }
            }
            check(&format!("cross.reference{rep}"), "reference", "", 480);
            check(&format!("padded.reference{rep}"), "reference", "", 640);
        }
        assert_eq!((passes, failures, words), (16, 0, 6080));
        println!("JOINED_REPLAY_PASS completed={passes} verified_words={words}");
        return;
    }
    assert_eq!(env::args().count(), 2);
    for rep in 1..=2 {
        for mode in ["reference", "software-es"] {
            for arm in ["fixed", "restored", "repeat"] {
                let expected = if arm == "restored" { bad } else { "" };
                let name = format!("{arm}.{mode}{rep}");
                check(&name, mode, expected, 320);
                check(
                    &format!("stride.{name}"),
                    mode,
                    &expected
                        .replace("word 0", "word 2")
                        .replace("abc00000", "abc00002"),
                    320,
                );
                check(
                    &format!("range.{name}"),
                    mode,
                    &expected.replace("word 0", "word 4"),
                    320,
                );
            }
        }
        for arm in ["before", "fixed", "restored"] {
            check(
                &format!("cross_{arm}.{rep}"),
                "reference",
                if arm == "fixed" {
                    ""
                } else {
                    "word 0 actual=def00000 expected=abc00000\nFAIL readback gl=0 egl=0x3000\n"
                },
                480,
            );
            check(
                &format!("spare_{arm}.{rep}"),
                "reference",
                if arm == "fixed" { "" } else { bad },
                640,
            );
        }
    }
    assert_eq!((passes, failures, words), (28, 20, 9920));
    println!("SOFTWARE_REPLAY_PASS completed={passes} reproduced_failures={failures} verified_words={words}");
}
