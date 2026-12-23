// SPDX-License-Identifier: MIT
// Offline companion to runtime/host/receipt.rs. No device interaction.
use std::{collections::BTreeMap, env, fs::File, io::Read, path::Path};

type Result<T> = std::result::Result<T, &'static str>;
const MAX: u64 = 32768;
fn load(path: &Path) -> Result<String> {
    let f = File::open(path).map_err(|_| "open")?;
    let m = f.metadata().map_err(|_| "metadata")?;
    if !m.is_file() || m.len() > MAX { return Err("input size or type"); }
    let mut s = String::new();
    f.take(MAX + 1).read_to_string(&mut s).map_err(|_| "read")?;
    if s.len() as u64 != m.len() { return Err("length changed"); }
    Ok(s)
}

fn number(s: &str) -> Result<u64> {
    let n = s.parse::<u64>().map_err(|_| "integer")?;
    if n.to_string() != s { return Err("noncanonical integer"); }
    Ok(n)
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
struct Sample { fd: u64, id: u64, ns: u64 }

fn client(out: &str) -> Result<[Sample; 3]> {
    let mut lines = out.split_terminator('\n');
    fn expect(lines: &mut std::str::SplitTerminator<'_, char>, wanted: &str) -> Result<()> {
        if lines.next() != Some(wanted) { return Err("stdout row"); }
        Ok(())
    }
    expect(&mut lines, "DEVICE name=V3D 7.1.10.2 api=1.4.370 driver=109457507 page=4096")?;
    let mut s = [Sample::default(); 3];
    for step in 0..=32 {
        if step == 2 {
            expect(&mut lines, "CLEAR_READY")?;
            expect(&mut lines, "HOST_BUFFER index=0 type=2 mask=4 required=65792 allocated=69632")?;
            expect(&mut lines, "HOST_BUFFER index=1 type=0 mask=5 required=65792 allocated=65792")?;
        }
        if step == 32 { expect(&mut lines, "CLEAR_OBSERVE")?; }
        let line = lines.next().ok_or("missing TFU")?;
        let mut fields = line.strip_prefix(&format!("HOST_TFU step={step} "))
            .ok_or("TFU ordering")?.split(' ');
        let mut field = |k: &str| number(fields.next().and_then(|x| x.strip_prefix(k)).ok_or("TFU field")?);
        let sample = Sample { fd: field("fd=")?, id: field("id=")?, ns: field("tfu_ns=")? };
        let original = field("original_ns=")?;
        if step < 2 { s[step] = sample; }
        if fields.next().is_some() || sample.fd > i32::MAX as u64 ||
           sample.id == 0 || original != s[0].ns { return Err("TFU identity or original time"); }
        if step > 0 {
            if s[0].id == s[1].id || s[0].fd == s[1].fd ||
               sample.fd != s[1].fd || sample.id != s[1].id || sample.ns < s[2].ns {
                return Err("logical identity or time");
            }
            s[2] = sample;
        }
        if (4..32).contains(&step) && (step-4)%3 == 0 {
            let n = (step-1)/3;
            let src = if n%2 == 1 { "import" } else { "coherent" };
            expect(&mut lines, &format!("HOST_COPY step={n} source={src} words=16384 fence=ok"))?;
        }
    }
    expect(&mut lines, "HOST_PASS pairs=5 copies=10 words=163840 resets=31")?;
    if lines.next().is_some() || s[2].ns <= s[1].ns { return Err("extra stdout or no TFU growth"); }
    Ok(s)
}

#[derive(Default)]
struct Window {
    // The smallest descriptor for each ID is the one selected by roles.hpp.
    fds: BTreeMap<u64, u64>,
    jobs: [Option<u64>; 2],
}

fn verify(out: &str, extract: &str) -> Result<(u64, u64, u64, usize)> {
    for text in [out, extract] {
        if !text.ends_with('\n') || text.len() as u64 > MAX || text.contains('\r') {
            return Err("text framing");
        }
    }
    let [physical, logical, finish] = client(out)?;
    let mut windows = [Window::default(), Window::default()];
    let mut phase = 0;
    for line in extract.split_terminator('\n') {
        let mut parts = line.split(' ');
        if parts.next() != Some("EXTERNAL") { return Err("external row"); }
        match parts.next() {
            Some("READY") if phase == 0 => (),
            Some("OBSERVE") => phase = 1,
            _ => return Err("window order"),
        }
        let mut value = || number(parts.next().ok_or("external field")?);
        let (fd, id, ns, jobs) = (value()?, value()?, value()?, value()?);
        let w = &mut windows[phase];
        if parts.next().is_some() || fd > i32::MAX as u64 || w.fds.insert(fd, id).is_some() {
            return Err("external descriptor or field count");
        }
        let role = if id == physical.id { 0 } else if id == logical.id { 1 }
                   else { return Err("external client"); };
        let expected = if role == 0 { physical.ns } else if phase == 0 { logical.ns } else { finish.ns };
        if ns != expected || *w.jobs[role].get_or_insert(jobs) != jobs {
            return Err("counter disagreement");
        }
    }
    let [before, after] = windows;
    if before.fds != after.fds { return Err("alias set changed"); }
    for (role, sample) in [physical, logical].iter().enumerate() {
        let first = before.fds.iter().find_map(|(&fd, &id)| (id == sample.id).then_some(fd));
        if first != Some(sample.fd) { return Err("missing or incorrect principal"); }
        let a = before.jobs[role].ok_or("missing READY")?;
        let b = after.jobs[role].ok_or("missing OBSERVE")?;
        if b.checked_sub(a) != Some(if role == 0 { 0 } else { 10 }) {
            return Err("completed job delta");
        }
    }
    Ok((physical.id, logical.id, finish.ns - logical.ns, before.fds.len()))
}

fn main() -> Result<()> {
    let args: Vec<_> = env::args_os().skip(1).collect();
    if args.len() != 2 { return Err("usage: jobs stdout external"); }
    let (original, logical, delta, aliases) =
        verify(&load(Path::new(&args[0]))?, &load(Path::new(&args[1]))?)?;
    println!("HOST_JOBS_OK original={original} logical={logical} aliases={aliases} original_jobs_delta=0 logical_jobs_delta=10 tfu_delta_ns={delta}");
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::fmt::Write;

    fn example(p: u64, l: u64) -> (String, String) {
        let mut out = String::from("DEVICE name=V3D 7.1.10.2 api=1.4.370 driver=109457507 page=4096\n");
        for step in 0..33 {
            if step == 2 {
                out.push_str("CLEAR_READY\nHOST_BUFFER index=0 type=2 mask=4 required=65792 allocated=69632\nHOST_BUFFER index=1 type=0 mask=5 required=65792 allocated=65792\n");
            }
            if step == 32 { out.push_str("CLEAR_OBSERVE\n"); }
            let (fd, id, ns) = if step == 0 { (8, 23, p) } else { (4, 12, l + 7*(step/3)) };
            writeln!(out, "HOST_TFU step={step} fd={fd} id={id} tfu_ns={ns} original_ns={p}").unwrap();
            if step%3 == 1 && step > 1 {
                let copy = step/3;
                let source = if copy%2 == 0 { "coherent" } else { "import" };
                writeln!(out, "HOST_COPY step={copy} source={source} words=16384 fence=ok").unwrap();
            }
        }
        out.push_str("HOST_PASS pairs=5 copies=10 words=163840 resets=31\n");
        let mut ext = String::new();
        for (phase, ns, count) in [("READY", l, l), ("OBSERVE", l+70, l+10)] {
            for (fd, id, ticks, jobs) in [(10,12,ns,count),(8,23,p,p),(4,12,ns,count),(17,23,p,p)] {
                writeln!(ext, "EXTERNAL {phase} {fd} {id} {ticks} {jobs}").unwrap();
            }
        }
        (out, ext)
    }

    #[test]
    fn zero_and_positive_baselines() {
        for (p,l) in [(0,0),(3,0),(0,9),(3,9)] {
            let (out,ext)=example(p,l);
            assert_eq!(verify(&out,&ext),Ok((23,12,70,4)));
            let fewer=ext.split_inclusive('\n').filter(|x| !x.contains(" 10 12 ") && !x.contains(" 17 23 ")).collect::<String>();
            assert_eq!(verify(&out,&fewer),Ok((23,12,70,2)));
        }
    }

    #[test]
    fn framing_and_cardinality() {
        let (out,ext)=example(3,9);
        for (a,b) in [(&out,&ext),(&ext,&out)] {
            let check=|v:&str| if a==&out {verify(v,b)} else {verify(b,v)};
            for row in a.split_inclusive('\n') {
                assert!(check(&a.replacen(row,"",1)).is_err());
                assert!(check(&a.replacen(row,&row.repeat(2),1)).is_err());
            }
            assert!(check(a.trim_end()).is_err());
            assert!(check(&a.replace('\n',"\r\n")).is_err());
            assert!(check(&format!("{a}\n")).is_err());
            assert!(check(&a.replacen(' ', "  ",1)).is_err());
        }
    }

    #[test]
    fn bad_aliases_windows_and_counters() {
        let (out,ext)=example(3,9);
        for (old,new) in [
            ("READY 4", "OBSERVE 4"), ("OBSERVE 8", "READY 8"),
            ("READY 17","READY 10"), ("OBSERVE 17","OBSERVE 20"),
            (" 10 12 ", " 2 12 "), (" 10 12 ", " 10 99 "),
            (" 10 12 ", " 2147483648 12 "), (" 8 23 ", " 08 23 "),
            (" 8 23 ", " 8 +23 "), (" 9 9\n", " 9 8\n"),
            (" 9 9\n", " 10 9\n"), (" 79 19\n", " 78 19\n"),
            (" 79 19\n", " 79 18\n"), (" 79 19\n", " 79 20\n"),
            (" 79 19\n", " 79 8\n"), (" 79 19\n", " 79 18446744073709551616\n"),
            ("OBSERVE 17 23 3 3", "OBSERVE 17 23 3 4"),
            ("OBSERVE 8 23 3 3", "OBSERVE 8 23 4 3"),
        ] {
            assert!(ext.contains(old));
            assert!(verify(&out,&ext.replace(old,new)).is_err(),"{new}");
        }
        let swapped=ext.replace("OBSERVE 10 12 79 19","OBSERVE 10 23 3 3")
            .replace("OBSERVE 17 23 3 3","OBSERVE 17 12 79 19");
        assert!(verify(&out,&swapped).is_err());
        let alias=ext.replace("OBSERVE 10 12 79 19","OBSERVE 10 12 79 18");
        assert!(verify(&out,&alias).is_err());
        let orig=ext.replace("OBSERVE 17 23 3 3","OBSERVE 17 23 3 4")
            .replace("OBSERVE 8 23 3 3","OBSERVE 8 23 3 4");
        assert!(verify(&out,&orig).is_err());
    }

    #[test]
    fn stdout_identity_and_time() {
        let (out,ext)=example(3,9);
        for (old,new) in [
            ("step=1 fd=4", "step=1 fd=8"), ("step=32 fd=4","step=32 fd=10"),
            ("step=3 fd=4 id=12","step=3 fd=4 id=23"),
            ("tfu_ns=16 ", "tfu_ns=8 "), ("tfu_ns=79 ", "tfu_ns=80 "),
            ("original_ns=3","original_ns=10"), ("step=18 ","step=19 "),
            ("fence=ok","fence=timeout"), ("allocated=69632","allocated=65536")
        ] {
            assert!(out.contains(old));
            assert!(verify(&out.replacen(old,new,1),&ext).is_err(),"{new}");
        }
        assert!(verify(&out.replace("fd=4 ", "fd=10 "),&ext).is_err());
        assert!(verify(&out.replace("fd=8 ", "fd=17 "),&ext).is_err());
    }
}
