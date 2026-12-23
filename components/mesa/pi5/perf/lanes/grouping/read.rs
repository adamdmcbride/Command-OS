// SPDX-License-Identifier: MIT
// Verify unedited child streams. Exit status, live mappings and system
// health remain independent parent obligations.
use std::{env, fs, io::Read};

#[cfg(draw)]
const READY: &str = "READY drawgs count=10 queries=5 bytes=65536\n";
#[cfg(draw)]
const PASS: &str = "DRAW_GS_PASS draws=10 counts=5 words=163840";
#[cfg(draw)]
const SHAPE: (u64, &[u64], u64, u64, u64) = (1, &[1, 5, 6, 16, 17], 256, 16384, 12);

#[cfg(grid)]
const READY: &str = "READY grid dispatches=10 queries=5 bytes=8396800\n";
#[cfg(grid)]
const PASS: &str = "GRID_PASS dispatches=10 counts=5 words=20992000";

#[cfg(not(any(grid, draw)))]
const READY: &str = "READY grouping dispatches=36 queries=18 bytes=65536\n";
const DEVICE: &str =
    "device       = V3D 7.1.10.2\ndriver       = V3DV Mesa / Mesa 27.0.0-devel (git-5040b58efe)\n";
const SOFTWARE: &str = "device       = software\ndriver       = llvmpipe\n";
#[cfg(not(any(grid, draw)))]
const PASS: &str = "GROUP_PASS dispatches=36 counts=18 words=589824";
#[cfg(grid)]
const SHAPE: (u64, &[u64], u64, u64, u64) = (5, &[16], 4096, 2099200, 12);
#[cfg(not(any(grid, draw)))]
const SHAPE: (u64, &[u64], u64, u64, u64) = (3, &[1, 15, 16, 17, 32, 64], 37, 16384, 38);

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

fn check(hw: bool, out: &str, err: &str) -> Check<State> {
    require(err == format!("{}{READY}", if hw { DEVICE } else { SOFTWARE }))?;
    let mut state = State::default();
    let mut rows = out.strip_suffix('\n').ok_or(())?.split('\n');
    if hw {
        for idx in 0..=1 {
            state.accept(idx, rows.next().ok_or(())?)?;
        }
    }
    let mut step = 0;
    let (kernels, widths, groups, words, last) = SHAPE;
    for op in 0..kernels {
        #[cfg(draw)]
        let _ = op;
        for &width in widths {
            for active in 0..=1 {
                step += 1;
                if hw {
                    state.accept(step + 1, rows.next().ok_or(())?)?;
                }
                let invocations = width * groups * active;
                #[cfg(draw)]
                {
                    let primitives = width * active;
                    let vertices = 3 * primitives;
                    require(rows.next().ok_or(())? == format!(
                        "DRAW {step} {width} {active} {vertices} {primitives} {vertices} {primitives} {primitives} {invocations} {words}"
                    ))?;
                }
                #[cfg(not(draw))]
                require(
                    rows.next().ok_or(())?
                        == format!("CHECK {step} {op} {width} {active} {invocations} {words}"),
                )?;
            }
        }
    }
    if hw {
        state.accept(last, rows.next().ok_or(())?)?;
        require(state.last > state.start && state.time - state.initial_us < 15_000_000)?;
    }
    require(rows.next() == Some(PASS) && rows.next().is_none())?;
    Ok(state)
}
fn main() {
    let args: Vec<_> = env::args().collect();
    if args.len() != 4 || !matches!(args[1].as_str(), "hardware" | "software") {
        std::process::exit(64)
    }
    let hw = args[1] == "hardware";
    let result = read(&args[2]).and_then(|out| check(hw, &out, &read(&args[3])?));
    match result {
        Ok(s) if hw => println!(
            "STREAM_PASS physical={} submit={} csd_delta_ns={}",
            s.physical,
            s.submit.0,
            s.last - s.start
        ),
        Ok(_) => println!("SOFTWARE_STREAM_PASS"),
        Err(()) => std::process::exit(1),
    }
}
#[test]
fn replay() {
    let mut out = String::new();
    let err = format!("{DEVICE}{READY}");
    let drm = |i: u64| {
        let id = if i == 0 { 17 } else { 23 };
        let fd = if i == 0 { 4 } else { 5 };
        format!(
            "DRM {i} {id} {fd} 1 {} {} {} 0/0/0\n",
            100 + i * 10,
            105 + i * 10,
            7 + i
        )
    };
    out += &drm(0);
    out += &drm(1);
    let mut i = 0;
    let (kernels, widths, groups, words, last) = SHAPE;
    for op in 0..kernels {
        #[cfg(draw)]
        let _ = op;
        for &width in widths {
            for on in 0..=1 {
                i += 1;
                out += &drm(i + 1);
                #[cfg(draw)]
                {
                    let p = width * on;
                    out += &format!("DRAW {i} {width} {on} {} {p} {} {p} {p} {} {words}\n", 3*p, 3*p, groups*p);
                }
                #[cfg(not(draw))]
                {
                    out += &format!("CHECK {i} {op} {width} {on} {} {words}\n", groups * width * on);
                }
            }
        }
    }
    out += &drm(last);
    out += PASS;
    out += "\n";
    assert_eq!(check(true, &out, &err).unwrap().last, 7 + last);
    for i in 0..out.len() {
        assert!(check(true, &out[..i], &err).is_err());
    }
    for i in 0..=last {
        for bad in ["0/1/0", "0/0/1", "1/0/0"] {
            assert!(check(
                true,
                &out.replace(&drm(i), &drm(i).replace("0/0/0", bad)),
                &err
            )
            .is_err());
        }
    }
    for (old, new) in [
        (" 23 ", " 17 "),
        ("DRM 11 23", "DRM 11 25"),
        (&format!(" {} {words}", groups * widths[0]), " 0 0"),
        (&format!(" {} 0/0/0", 7+last), " 0 0/0/0"),
        (&words.to_string(), "0"),
        ("DRM 0 17 4", "DRM 0 17 5"),
        ("DRM 3 23 5", "DRM 3 23 6"),
    ] {
        assert!(out.contains(old));
        assert!(check(true, &out.replace(old, new), &err).is_err());
    }
    #[cfg(draw)]
    for bad in [
        "51 17 0 17 17 4352",
        "51 17 102 17 17 4352",
        "51 17 51 0 17 4352",
        "51 17 51 17 0 4352",
        "51 17 51 17 17 0",
        "51 16 51 17 17 4352",
    ] {
        let corrupted = out.replace("51 17 51 17 17 4352", bad);
        assert!(check(true, &corrupted, &err).is_err());
    }
    assert!(check(true, &out, &format!("{err}\n")).is_err());
    assert!(check(false, &out, &err).is_err());
}
