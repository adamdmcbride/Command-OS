// SPDX-License-Identifier: MIT
// Verify unedited child streams. Exit status, live mappings and system
// health remain independent parent obligations.
use std::{env, fs, io::Read};
type Check<T> = Result<T, ()>;

fn require(ok: bool) -> Check<()> {
    if ok {
        Ok(())
    } else {
        Err(())
    }
}
fn read(path: &str) -> Check<String> {
    let mut out = String::new();
    fs::File::open(path)
        .map_err(|_| ())?
        .take(16385)
        .read_to_string(&mut out)
        .map_err(|_| ())?;
    require(out.len() <= 16384 && out.ends_with('\n'))?;
    Ok(out)
}
#[derive(Default)]
struct State {
    physical: u64,
    initial_fd: u64,
    initial_us: u64,
    submit: (u64, u64, u64),
    time: u64,
    start: u64,
    last: u64,
}
impl State {
    fn accept(&mut self, seq: u64, row: &str) -> Check<()> {
        let fields: Vec<_> = row.split(' ').collect();
        require(fields.len() == 9 && fields[0] == "DRM" && fields[8] == "0/0/0")?;
        let mut v = [0u64; 7];
        for (num, text) in v.iter_mut().zip(&fields[1..8]) {
            *num = text.parse().map_err(|_| ())?;
            require(num.to_string() == *text)?;
        }
        let [step, id, fd, aliases, begin, end, ns] = v;
        require(
            step == seq
                && id > 0
                && fd >= 3
                && fd <= i32::MAX as u64
                && aliases > 0
                && begin > 0
                && begin >= self.time
                && end >= begin,
        )?;
        self.time = end;
        match seq {
            0 => {
                self.physical = id;
                self.initial_fd = fd;
                self.initial_us = begin;
            }
            1 => {
                require(id != self.physical && fd != self.initial_fd)?;
                self.submit = (id, fd, aliases);
                self.start = ns;
                self.last = ns;
            }
            _ => {
                require((id, fd, aliases) == self.submit && ns >= self.last)?;
                self.last = ns;
            }
        }
        Ok(())
    }
}

fn transfer(es: bool, data: &str) -> Check<()> {
    let profile = if es {
        "OpenGL ES 3.2 - Build 32.0.101.9261 OpenGL ES GLSL ES 3.20"
    } else {
        "4.6.0 - Build 32.0.101.9261 4.60"
    };
    let mut expected =
        format!("PROVIDER Intel(R) Arc(TM) B580 Graphics {profile} - Build 32.0.101.9261\n");
    for id in ["886c", "8e83", "886d", "8e86"] {
        expected += &format!("LIMIT {id} 128\n");
    }
    let mut pixels = 0;
    for edge in 0..3 {
        for width in [8, 15, 16, 17, 31, 32, 16] {
            if width == 32 && edge == 2 {
                continue;
            }
            expected += &format!("TRANSFER edge={edge} width={width} swap=0 mismatches=0\n");
            pixels += width * 64;
        }
        expected += &format!("TRANSFER edge={edge} width=17 swap=1 mismatches=512\n");
    }
    let api = if es { "es" } else { "gl" };
    expected += &format!("PASS {api} pixels={pixels} negative=3\n");
    require(data == expected.replace('\n', "\r\n"))
}
const SCHEDULE: [(u8, u8); 10] = [
    (0, 0),
    (3, 1),
    (3, 0),
    (3, 1),
    (1, 1),
    (2, 1),
    (4, 0),
    (4, 1),
    (4, 0),
    (0, 0),
];
fn check(hw: bool, dep: u8, out: &str, err: &str) -> Check<()> {
    let label = if hw { "V3D 7.1.10.2" } else { "software" };
    require(
        err == format!("READY tess provider={label} dep={dep} draws=10 queries=10 words=640\n"),
    )?;
    let mut rows = out.strip_suffix('\n').ok_or(())?.split('\n');
    let provider = rows.next().ok_or(())?;
    let mut state = State::default();
    if hw {
        let version = provider
            .strip_prefix("PROVIDER V3D 7.1.10.2 api=4211058 driver=")
            .ok_or(())?;
        let num = version.parse::<u32>().map_err(|_| ())?;
        require(num > 0 && num.to_string() == version)?;
        for i in 0..2 {
            state.accept(i, rows.next().ok_or(())?)?;
        }
    } else {
        require(provider == "PROVIDER llvmpipe (LLVM 19.1.7, 128 bits) api=4210993 driver=1")?;
    }
    for (index, (mode, off)) in SCHEDULE.iter().enumerate() {
        if hw {
            state.accept(index as u64 + 2, rows.next().ok_or(())?)?;
        }
        // Strict comparison for this one isolating workload. Preserve any
        // additional evaluation invocations for manual examination.
        require(
            rows.next().ok_or(())?
                == format!("QUERY index={index} patches=1 invocations=3 available=1"),
        )?;
        require(
            rows.next().ok_or(())? == format!("DRAW dep={dep} mode={mode} off={off} tc=1 te=1,1,1"),
        )?;
    }
    if hw {
        state.accept(12, rows.next().ok_or(())?)?;
        require(state.last > state.start && state.time - state.initial_us <= 15_000_000)?;
    }
    require(
        rows.next() == Some("PASS pipelines=6 draws=10 queries=10 words=640")
            && rows.next().is_none(),
    )
}
fn main() {
    let args: Vec<_> = env::args().collect();
    let result = match args.len() {
        4 if args[1] == "arc" => read(&args[2])
            .and_then(|x| transfer(false, &x))
            .and_then(|_| read(&args[3]))
            .and_then(|x| transfer(true, &x)),
        5 if matches!(args[1].as_str(), "pi" | "software")
            && matches!(args[2].as_str(), "independent" | "dependent") =>
        {
            read(&args[3]).and_then(|out| {
                read(&args[4]).and_then(|err| {
                    check(
                        args[1] == "pi",
                        u8::from(args[2] == "dependent"),
                        &out,
                        &err,
                    )
                })
            })
        }
        _ => Err(()),
    };
    if result.is_err() {
        eprintln!("REJECT");
        std::process::exit(1);
    }
    println!("ACCEPT {}", args[1]);
}

#[cfg(test)]
mod tests {
    use super::*;
    fn trace(hw: bool, dep: u8) -> (String, String) {
        let mut log = String::new();
        let sample = |i: usize| {
            if hw {
                let (id, fd) = if i == 0 { (8, 4) } else { (11, 5) };
                format!(
                    "DRM {i} {id} {fd} 1 {} {} {} 0/0/0\n",
                    i * 10 + 1,
                    i * 10 + 2,
                    200 + i
                )
            } else {
                String::new()
            }
        };
        if hw {
            log += "PROVIDER V3D 7.1.10.2 api=4211058 driver=113246208\n";
        } else {
            log += "PROVIDER llvmpipe (LLVM 19.1.7, 128 bits) api=4210993 driver=1\n";
        }
        log += &sample(0);
        log += &sample(1);
        for (i, (m, d)) in SCHEDULE.iter().enumerate() {
            log += &sample(i + 2);
            log+=&format!("QUERY index={i} patches=1 invocations=3 available=1\nDRAW dep={dep} mode={m} off={d} tc=1 te=1,1,1\n");
        }
        log += &sample(12);
        log += "PASS pipelines=6 draws=10 queries=10 words=640\n";
        let name = if hw { "V3D 7.1.10.2" } else { "software" };
        (
            log,
            format!("READY tess provider={name} dep={dep} draws=10 queries=10 words=640\n"),
        )
    }
    #[test]
    fn reject_miscounts_and_bad_guards() {
        for hw in [false, true] {
            for dep in [0, 1] {
                let (log, ack) = trace(hw, dep);
                check(hw, dep, &log, &ack).unwrap();
                for (key, repl) in [
                    ("patches=1", "patches=0"),
                    ("invocations=3", "invocations=6"),
                    ("mode=4", "mode=3"),
                    ("off=0", "off=1"),
                    ("available=1", "available=0"),
                    ("tc=1", "tc=2"),
                    ("te=1,1,1", "te=1,0,1"),
                    ("640", "639"),
                    ("index=4", "index=5"),
                ] {
                    let bad = log.replacen(key, repl, 1);
                    assert_ne!(bad, log);
                    assert!(check(hw, dep, &bad, &ack).is_err());
                }
                assert!(check(hw, dep, &(log.clone() + "extra\n"), &ack).is_err());
                assert!(check(hw, dep, &log, &(ack.clone() + "extra\n")).is_err());
                assert!(check(!hw, dep, &log, &ack).is_err());
                assert!(check(hw, 1 - dep, &log, &ack).is_err());
            }
        }
    }
    #[test]
    fn reject_bad_device() {
        let (log, ack) = trace(true, 0);
        for (key, repl) in [
            ("0/0/0", "0/1/0"),
            ("DRM 1 11", "DRM 1 8"),
            ("DRM 2 11", "DRM 2 7"),
            ("DRM 6 11 5", "DRM 6 11 6"),
            ("61 62 206", "61 62 200"),
            ("121 122", "1 2"),
            ("4211058", "4211057"),
        ] {
            let bad = log.replacen(key, repl, 1);
            assert_ne!(bad, log);
            assert!(check(true, 0, &bad, &ack).is_err());
        }
        let mut lines = log.lines().collect::<Vec<_>>();
        lines.remove(5);
        assert!(check(true, 0, &(lines.join("\n") + "\n"), &ack).is_err());
    }
}
