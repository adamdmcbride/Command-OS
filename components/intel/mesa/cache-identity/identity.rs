// SPDX-License-Identifier: MIT
//! Offline input to a launcher's cache decision. Does not choose a driver or launch a process.
#[path = "../../../gaming/updates/sha256.rs"]
mod sha256;

use std::{
    collections::BTreeMap,
    env,
    fs::File,
    io::{self, Read, Seek},
    path::Path,
    process::ExitCode,
};

const USAGE: &str =
    "usage: identity ABI APP BUILD RUNTIME [NAME=VALUE ...] -- hasvk ICD SHA256\n       identity ABI APP BUILD RUNTIME [NAME=VALUE ...] -- crocus DRI SHA256 GALLIUM SHA256";

fn require(ok: bool, reason: &str) -> io::Result<()> {
    if ok {
        Ok(())
    } else {
        Err(io::Error::new(
            io::ErrorKind::InvalidInput,
            reason.to_owned(),
        ))
    }
}

fn verify_elf(header: &[u8; 20], abi: &str) -> io::Result<()> {
    let (class, machine) = match abi {
        "i686" => (1, 3),
        "x86_64" => (2, 62),
        _ => {
            return Err(io::Error::new(
                io::ErrorKind::InvalidInput,
                "expected i686 or x86_64",
            ))
        }
    };
    require(
        &header[..4] == b"\x7fELF"
            && header[4..7] == [class, 1, 1]
            && header[16..20] == [3, 0, machine, 0],
        "expected little-endian x86 ET_DYN for the selected ABI",
    )
}

// Read the header and hash from the same file, including the target of a DRI symlink.
fn library(path: &Path, expected: &str, abi: &str) -> io::Result<String> {
    let mut f = File::open(path)?;
    let meta = f.metadata()?;
    require(meta.is_file(), "expected a library file")?;
    let mut header = [0; 20];
    f.read_exact(&mut header)?;
    verify_elf(&header, abi)?;
    f.rewind()?;
    let digest = sha256::transfer(f, io::sink(), meta.len())?;
    require(
        digest == expected,
        "driver bytes differ from the supplied build record",
    )?;
    Ok(digest)
}

fn flags(args: &[String]) -> io::Result<BTreeMap<&str, &str>> {
    let mut values = BTreeMap::new();
    for arg in args {
        let (k, v) = arg
            .split_once('=')
            .ok_or_else(|| io::Error::new(io::ErrorKind::InvalidInput, USAGE))?;
        require(
            !k.is_empty() && k.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_'),
            "invalid compiler setting",
        )?;
        require(values.insert(k, v).is_none(), "duplicate compiler setting")?;
    }
    Ok(values)
}

// Length-prefix every field. Keep app-supplied strings out of the filesystem path.
fn key(fields: &[&str], settings: &BTreeMap<&str, &str>) -> String {
    let mut buf = b"command-os/intel-cache/v1\0".to_vec();
    let mut field = |s: &str| {
        buf.extend_from_slice(&(s.len() as u64).to_le_bytes());
        buf.extend_from_slice(s.as_bytes());
    };
    for value in fields {
        field(value);
    }
    for (name, value) in settings {
        field(name);
        field(value);
    }
    sha256::hash(&buf)
}

fn record(args: &[String]) -> io::Result<String> {
    let [abi, app, build, runtime, rest @ ..] = args else {
        return Err(io::Error::new(io::ErrorKind::InvalidInput, USAGE));
    };
    require(
        ![app, build, runtime].iter().any(|s| s.trim().is_empty()),
        "app, build and runtime identities required",
    )?;
    let sep = rest
        .iter()
        .position(|s| s == "--")
        .ok_or_else(|| io::Error::new(io::ErrorKind::InvalidInput, USAGE))?;
    let settings = flags(&rest[..sep])?;
    let (driver, entry, gallium) = match &rest[sep + 1..] {
        [name, path, sha] if name == "hasvk" => {
            (name, library(Path::new(path), sha, abi)?, String::new())
        }
        [name, path, sha, backend, hash] if name == "crocus" => {
            let dri = library(Path::new(path), sha, abi)?;
            let gallium = library(Path::new(backend), hash, abi)?;
            require(
                dri != gallium,
                "expected separate Crocus frontend and Gallium libraries",
            )?;
            (name, dri, gallium)
        }
        _ => return Err(io::Error::new(io::ErrorKind::InvalidInput, USAGE)),
    };
    let digest = key(
        &[abi, driver, app, build, runtime, &entry, &gallium],
        &settings,
    );
    let mut out = format!("cache=intel-v1/{abi}/{driver}/{digest}\nentry_sha256={entry}\n");
    if !gallium.is_empty() {
        out.push_str(&format!("gallium_sha256={gallium}\n"));
    }
    Ok(out)
}

fn main() -> ExitCode {
    match record(&env::args().skip(1).collect::<Vec<_>>()) {
        Ok(report) => {
            print!("{report}");
            ExitCode::SUCCESS
        }
        Err(e) => {
            eprintln!("{e}");
            ExitCode::FAILURE
        }
    }
}

#[cfg(test)]
mod tests;
