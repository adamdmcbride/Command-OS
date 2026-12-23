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
pub(crate) fn read(path: &str) -> Check<String> {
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

const WIDTHS: [u64; 8] = [16, 32, 48, 64, 96, 128, 192, 256];
const ORDER: [usize; 8] = [0, 1, 7, 2, 6, 3, 5, 4];
const OPS: u64 = 49152 * 1024 * 2;
type Samples = [[u64; 8]; 8];
fn stats(mut ns: [u64; 8]) -> (f64, u64) {
    ns.sort_unstable();
    ((ns[3] + ns[4]) as f64 / 2., ns[7])
}

pub(crate) fn check(arm: &str, mode: &str, out: &str, err: &str) -> Check<String> {
    require(
        matches!(
            arm,
            "command"
                | "software"
                | "command-loop"
                | "software-loop"
                | "command-long"
                | "software-long"
        ) && matches!(mode, "0" | "1" | "2" | "3" | "4" | "5"),
    )?;
    require(err == format!("READY sweep arm={arm} mode={mode} dispatches=80 items=49152\n"))?;
    let live = arm.starts_with("command");
    let ops = if arm.ends_with("-long") { 8 * OPS } else { OPS };
    let mut lines = out.strip_suffix('\n').ok_or(())?.split('\n');
    let mut state = State::default();
    if live {
        for j in 0..=1 {
            state.accept(j, lines.next().ok_or(())?)?;
        }
    }
    let mut cpu: Samples = [[0; 8]; 8];
    let mut csd: Samples = [[0; 8]; 8];
    for seq in 0..80 {
        let round = seq / 8;
        let slot = (ORDER[seq % 8] + round + 6) % 8;
        let width = WIDTHS[slot];
        let before = state.last;
        if live {
            state.accept(seq as u64 + 2, lines.next().ok_or(())?)?;
            require(state.last > before && state.last - before <= 250000000)?;
        }
        let row = lines.next().ok_or(())?;
        let ns: u64 = row.rsplit(' ').next().ok_or(())?.parse().map_err(|_| ())?;
        require((1..=250000000).contains(&ns))?;
        require(
            row == format!(
                "ROW {} {round} {width} {} {} {ns}",
                seq + 1,
                49152 / width,
                if round == 0 { 49152 } else { 0 }
            ),
        )?;
        if round >= 2 {
            cpu[slot][round - 2] = ns;
            csd[slot][round - 2] = state.last - before;
        }
    }
    if live {
        let last = state.last;
        state.accept(82, lines.next().ok_or(())?)?;
        require(state.last == last && state.time - state.initial_us <= 15000000)?;
    }
    require(lines.next().ok_or(())? == format!("END {arm} {mode} 80") && lines.next().is_none())?;
    if !live {
        return Ok(format!(
            "REFERENCE_PASS arm={arm} mode={mode} rows=80 words=35554560\n"
        ));
    }
    let mut csv=String::from("suite,mode,width,n,submit_fence_median_ns,submit_fence_p95_ns,submit_fence_gflops,csd_median_ns,csd_p95_ns,csd_gflops\n");
    for (i, width) in WIDTHS.iter().enumerate() {
        let (a, b) = stats(cpu[i]);
        let (c, d) = stats(csd[i]);
        csv += &format!(
            "{arm},{mode},{width},8,{a},{b},{:.4},{c},{d},{:.4}\n",
            ops as f64 / a,
            ops as f64 / c
        );
    }
    Ok(csv)
}
#[allow(dead_code)]
fn run() -> Check<String> {
    let a: Vec<_> = env::args().collect();
    require(a.len() == 5)?;
    check(&a[1], &a[2], &read(&a[3])?, &read(&a[4])?)
}
#[allow(dead_code)]
fn main() {
    match run() {
        Ok(s) => print!("{s}"),
        Err(_) => {
            eprintln!("REJECT: expected arm mode stdout stderr with complete matching streams");
            std::process::exit(1)
        }
    }
}
#[test]
fn physical_protocol() {
    let err = "READY sweep arm=command mode=1 dispatches=80 items=49152\n";
    let mut out = String::from("DRM 0 6 7 1 100 101 0 0/0/0\nDRM 1 9 8 1 101 102 0 0/0/0\n");
    for i in 0..80 {
        let j = i / 8;
        let width = WIDTHS[(ORDER[i % 8] + j + 6) % 8];
        out += &format!(
            "DRM {} 9 8 1 {} {} {} 0/0/0\nROW {} {j} {width} {} {} 2000000\n",
            i + 2,
            102 + 2000 * i,
            103 + 2000 * i,
            1000000 * (i + 1),
            i + 1,
            49152 / width,
            if j == 0 { 49152 } else { 0 }
        );
    }
    out += "DRM 82 9 8 1 160102 160103 80000000 0/0/0\nEND command 1 80\n";
    let check1 = |s: &str| check("command", "1", s, err);
    let csv = check1(&out).unwrap();
    assert_eq!(csv.lines().count(), 9);
    assert!(csv.contains("1,192,8,2000000,2000000,50.3316,1000000,1000000,100.6633"));
    assert_eq!(stats([5, 3, 1, 2, 4, 7, 9, 6]), (4.5, 9));
    for (a, b) in [
        ("DRM 1 9", "DRM 1 6"),
        ("DRM 6 9", "DRM 6 8"),
        ("0/0/0", "0/1/0"),
        ("1000000 0/", "0 0/"),
        ("80000000 0/0/0\nEND", "80000001 0/0/0\nEND"),
        ("192 256", "16 3072"),
        ("49152", "49151"),
        ("2000000\n", "0\n"),
        ("ROW 21 ", "ROW 20 "),
        ("END command", "END software"),
    ] {
        let bad = out.replacen(a, b, 1);
        assert_ne!(out, bad);
        assert!(check1(&bad).is_err(), "{a}");
    }
    assert!(check1(&out[..out.len() - 1]).is_err());
    assert!(check1(&(out.clone() + "extra\n")).is_err());
    assert!(check("command", "2", &out, err).is_err());
    assert!(check("software", "1", &out, err).is_err());
}
