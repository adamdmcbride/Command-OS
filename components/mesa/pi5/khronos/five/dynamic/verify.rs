// SPDX-License-Identifier: MIT
// Reader for probe.cpp's complete, unmodified no-device QPU dumps.
use std::{env, fs, path::Path, process::ExitCode};

#[derive(PartialEq, Debug)]
struct Pair<'a> {
    key: &'a str,
    render: &'a str,
    bin: &'a str,
}

fn check(b: bool) -> Result<(), &'static str> {
    b.then_some(()).ok_or("unexpected transcript")
}

fn parse<'a>(
    mut text: &'a str,
    stage: &str,
    stats: bool,
    fixed: bool,
) -> Result<Vec<Pair<'a>>, &'static str> {
    let extra = match (stats, stage) {
        (false, _) => 0,
        (_, "VS") => 1,
        (_, "GS") => 4,
        _ => return Err("unknown stage"),
    };
    let mut records = Vec::new();
    for mode in [0, 3, 1, 2, 4, 0, 3] {
        let (line, tail) = text.split_once('\n').ok_or("missing key")?;
        let key = line
            .strip_prefix(&format!("KEY {mode} "))
            .ok_or("wrong mode")?;
        check(key.len() == 64 && key.bytes().all(|c| c.is_ascii_hexdigit()))?;
        text = tail;
        let mut pair = ["", ""];
        for (idx, name) in ["Render", "Binning"].iter().enumerate() {
            let rest = text
                .strip_prefix(&format!("BEGIN {mode} {stage} ({name})\n"))
                .ok_or("missing executable")?;
            let (code, next) = rest.split_once("\nEND\n").ok_or("truncated")?;
            check(!code.is_empty() && !code.contains("BEGIN ") && !code.contains("KEY "))?;
            let bin_owner = matches!(mode, 1 | 2) || (fixed && mode >= 3);
            let writes = usize::from(bin_owner == (idx == 1));
            check(code.matches("tmud").count() == extra * idx + writes)?;
            check(code.matches("tmua").count() == extra * idx + 2 * writes)?;
            pair[idx] = code;
            text = next;
        }
        records.push(Pair {
            key,
            render: pair[0],
            bin: pair[1],
        });
    }
    check(text == "CONTROL_PASS\n")?;
    check(records[0] == records[5] && records[1] == records[6] && records[1] == records[4])?;
    check(
        records[0].key != records[2].key
            && records[0].key != records[3].key
            && records[2].key != records[3].key,
    )?;
    if fixed {
        check([0, 2, 3].iter().all(|&i| records[1].key != records[i].key))?;
    } else {
        check(records[0] == records[1])?;
    }
    Ok(records)
}

fn verify(path: &Path) -> Result<(), Box<dyn std::error::Error>> {
    for stage in ["VS", "GS"] {
        for stats in [false, true] {
            let load = |arm: &str| -> Result<String, Box<dyn std::error::Error>> {
                let mut runs = Vec::new();
                for n in [1, 2] {
                    let name = format!(
                        "{arm}.{}{n_stats}.{n}",
                        stage.to_lowercase(),
                        n_stats = u8::from(stats)
                    );
                    let errors = fs::read_to_string(path.join(format!("{name}.err")))?;
                    check(errors == "MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096\n")?;
                    runs.push(fs::read_to_string(path.join(name))?);
                }
                check(runs[0] == runs[1])?;
                Ok(runs.remove(0))
            };
            let base = load("base")?;
            check(base == load("reverse")?)?;
            let candidate = load("candidate")?;
            let old = parse(&base, stage, stats, false)?;
            let new = parse(&candidate, stage, stats, true)?;
            for i in [0, 2, 3, 5] {
                check(old[i] == new[i])?;
            }
            check(parse(&base, stage, stats, true).is_err())?;
            for bad in [
                candidate.replacen("tmud", "noop", 1),
                candidate.replacen("tmua", "noop", 1),
                candidate.replace(new[1].key, new[0].key),
                candidate.replace("CONTROL_PASS\n", ""),
            ] {
                check(parse(&bad, stage, stats, true).is_err())?;
            }
            println!("{stage} stats={stats} static unchanged, dynamic binning, reversed");
        }
    }
    Ok(())
}
fn main() -> ExitCode {
    let Some(path) = env::args_os().nth(1) else {
        return ExitCode::from(2);
    };
    match verify(Path::new(&path)) {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("{e}");
            ExitCode::FAILURE
        }
    }
}
