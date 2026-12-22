// Package the two Joint V GBM front ends for the host loader. Both originally
// referenced one build prefix, which cannot contain two ABIs at the same path.
use std::{
    fs,
    io::{self, Write},
    path::Path,
};
const OLD: &[u8] = b"/opt/command-os/iris-combined/lib/gbm\0";
fn relocate(data: &mut [u8], abi: u8) -> io::Result<()> {
    let (class, machine) = match abi {
        32 => (1, 3),
        64 => (2, 62),
        _ => return Err(io::Error::other("ABI")),
    };
    if data.get(..4) != Some(b"\x7fELF")
        || data.get(4..6) != Some(&[class, 1])
        || data.get(16..20) != Some(&[3, 0, machine, 0])
    {
        return Err(io::Error::other(
            "Expected little endian x86 shared library",
        ));
    }
    let mut matches = data
        .windows(OLD.len())
        .enumerate()
        .filter(|(_, b)| *b == OLD);
    let Some((i, _)) = matches.next() else {
        return Err(io::Error::other("Missing search directory"));
    };
    if matches.next().is_some() || data[i - 1] != 0 {
        return Err(io::Error::other("Ambiguous search directory"));
    }
    let new = format!("/opt/command-os/gbm-joint-v/{abi}");
    if new.len() >= OLD.len() {
        return Err(io::Error::other("Insufficient path space"));
    }
    data[i..i + OLD.len()].fill(0);
    data[i..i + new.len()].copy_from_slice(new.as_bytes());
    Ok(())
}
fn main() -> io::Result<()> {
    for abi in [32, 64] {
        let name = "libgbm.so.1.0.0";
        let mut blob = fs::read(format!("lib{abi}/{name}"))?;
        relocate(&mut blob, abi)?;
        let dir = Path::new("gbm-joint-v").join(abi.to_string());
        fs::create_dir_all(&dir)?;
        fs::File::create_new(dir.join(name))?.write_all(&blob)?;
    }
    Ok(())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn reject_mismatch_and_relocation_twice() {
        for a in [32, 64] {
            let mut b = fs::read(format!("lib{a}/libgbm.so.1.0.0")).unwrap();
            assert!(relocate(&mut b, 96 - a).is_err());
            let mut dup = b.clone();
            dup.extend(OLD);
            assert!(relocate(&mut dup, a).is_err());
            let start = b.windows(OLD.len()).position(|s| s == OLD).unwrap();
            let old = b.clone();
            relocate(&mut b, a).unwrap();
            assert_eq!(&b[..start], &old[..start]);
            assert_eq!(&b[start + OLD.len()..], &old[start + OLD.len()..]);
            assert!(relocate(&mut b, a).is_err());
        }
    }
}
