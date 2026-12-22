// One record of the parts that make a Command OS release: kernel, firmware, Mesa, desktops,
// compositor and Steam tools. `record` writes it; `check` says which parts changed since.
#[path = "../gaming/updates/sha256.rs"]
mod sha256;
#[cfg(test)]
mod tests;

use std::{
    collections::BTreeMap,
    fs::{self, File},
    io,
    path::{Path, PathBuf},
    process::ExitCode,
};

const HEADER: &str = "command-os-release 1";
const FIRMWARE: [&str; 5] = [".elf", ".dat", ".bin", ".dtb", ".img"];
const PACKAGES: [(&str, &str); 6] = [
    ("desktop", "kwin"),
    ("desktop", "plasma-workspace"),
    ("compositor", "gamescope"),
    ("compositor", "xorg-xwayland"),
    ("compositor", "mangohud"),
    ("steam", "steamos-customizations-deckard"),
];

pub struct Machine {
    pub root: PathBuf,
    pub boot: PathBuf,
    pub prefix: String,
    pub kernel: String,
}

/// (part, kind, path) -> value
pub type Record = BTreeMap<(String, String, String), String>;

fn file_hash(path: &Path) -> io::Result<String> {
    let f = File::open(path)?;
    let size = f.metadata()?.len();
    sha256::transfer(f, io::sink(), size)
}

// Every file, link and folder below `dir`, in a fixed order, so the same tree gives the same hash.
fn tree_hash(dir: &Path) -> io::Result<String> {
    let mut lines = String::new();
    let mut stack = vec![PathBuf::new()];
    while let Some(rel) = stack.pop() {
        let mut names: Vec<_> = fs::read_dir(dir.join(&rel))?.map(|e| e.map(|e| e.file_name())).collect::<io::Result<_>>()?;
        names.sort();
        for name in names.into_iter().rev() {
            let r = rel.join(&name);
            let full = dir.join(&r);
            let meta = fs::symlink_metadata(&full)?;
            let shown = r.to_string_lossy();
            if meta.file_type().is_symlink() {
                lines.push_str(&format!("l {shown} {}\n", fs::read_link(&full)?.to_string_lossy()));
            } else if meta.is_dir() {
                lines.push_str(&format!("d {shown}\n"));
                stack.push(r);
            } else {
                lines.push_str(&format!("f {shown} {}\n", file_hash(&full)?));
            }
        }
    }
    Ok(sha256::hash(lines.as_bytes()))
}

fn or_absent(r: io::Result<String>) -> io::Result<String> {
    match r {
        Err(e) if e.kind() == io::ErrorKind::NotFound => Ok("absent".into()),
        other => other,
    }
}

// name -> version, from pacman's own database, so it works on an offline disk.
fn packages(root: &Path) -> io::Result<(&'static str, BTreeMap<String, String>)> {
    let mut all = BTreeMap::new();
    // The SteamOS image owns its database under /usr. A writable /var
    // from a different generation must not contribute stale packages.
    let holo = "usr/lib/holo/pacmandb/local";
    let path = if root.join(holo).try_exists()? { holo } else { "var/lib/pacman/local" };
    let dir = root.join(path);
    if !dir.try_exists()? {
        return Ok((path, all));
    }
    for entry in fs::read_dir(dir)? {
        let entry = entry?;
        if !entry.file_type()?.is_dir() { continue; } // ALPM_DB_VERSION
        let desc = entry.path().join("desc");
        let text = fs::read_to_string(&desc)?;
        let invalid = || io::Error::new(io::ErrorKind::InvalidData, format!("invalid package record {}", desc.display()));
        let field = |key: &str| text.split("\n\n").find_map(|b| b.strip_prefix(key))
            .map(str::trim).filter(|s| !s.is_empty() && !s.contains(char::is_whitespace))
            .map(str::to_owned).ok_or_else(invalid);
        if all.insert(field("%NAME%\n")?, field("%VERSION%\n")?).is_some() {
            return Err(invalid());
        }
    }
    Ok((path, all))
}

pub fn record(m: &Machine) -> io::Result<Record> {
    let mut r = Record::new();
    let mut put = |part: &str, kind: &str, path: &str, value: String| {
        r.insert((part.into(), kind.into(), path.into()), value);
    };
    put("kernel", "tree", &format!("boot/{}", m.prefix), or_absent(tree_hash(&m.boot.join(&m.prefix)))?);
    let modules = format!("usr/lib/modules/{}", m.kernel);
    put("kernel", "tree", &modules, or_absent(tree_hash(&m.root.join(&modules)))?);
    let mut top: Vec<_> = fs::read_dir(&m.boot)?.collect::<io::Result<_>>()?;
    top.sort_by_key(|e| e.file_name());
    for e in top {
        let name = e.file_name().to_string_lossy().into_owned();
        if e.file_type()?.is_file() && FIRMWARE.iter().any(|x| name.ends_with(x)) {
            put("firmware", "file", &format!("boot/{name}"), file_hash(&e.path())?);
        }
    }
    put("firmware", "tree", "boot/overlays", or_absent(tree_hash(&m.boot.join("overlays")))?);
    let current = "opt/command-os/graphics/current";
    match fs::read_link(m.root.join(current)) {
        Ok(target) => {
            let shown = target.to_string_lossy().into_owned();
            let inside = m.root.join(target.strip_prefix("/").unwrap_or(&target));
            put("mesa", "link", current, shown.clone());
            put("mesa", "tree", shown.trim_start_matches('/'), or_absent(tree_hash(&inside))?);
        }
        Err(e) if e.kind() == io::ErrorKind::NotFound => {
            put("mesa", "link", current, "absent".into());
            // The Intel image installs both ABIs and the ICDs directly here.
            // Keep the existing Pi record when a provider is selected above.
            let graphics = "opt/command-os/graphics";
            let dir = m.root.join(graphics);
            match fs::symlink_metadata(&dir) {
                Ok(meta) if meta.is_dir() => put("mesa", "tree", graphics, tree_hash(&dir)?),
                Ok(_) => return Err(io::Error::new(io::ErrorKind::InvalidData, "expected a graphics directory")),
                Err(e) if e.kind() == io::ErrorKind::NotFound => {}
                Err(e) => return Err(e),
            }
        }
        Err(e) => return Err(e),
    }
    let pin = "var/lib/command-os/omarchy/omarchy-root.sfs.sha256";
    put("desktop", "file", pin, or_absent(file_hash(&m.root.join(pin)))?);
    // The Intel layout ships the image alone. Also detect image changes
    // when a sidecar exists but is stale.
    let image = "var/lib/command-os/omarchy/omarchy-root.sfs";
    let path = m.root.join(image);
    if path.try_exists()? {
        if !fs::symlink_metadata(&path)?.is_file() {
            return Err(io::Error::new(io::ErrorKind::InvalidData, "expected a regular Omarchy image"));
        }
        put("desktop", "file", image, file_hash(&path)?);
    }
    put("steam", "tree", "usr/lib/steam", or_absent(tree_hash(&m.root.join("usr/lib/steam")))?);
    let (database, all) = packages(&m.root)?;
    for (part, name) in PACKAGES {
        put(part, "package", name, all.get(name).cloned().unwrap_or_else(|| "absent".into()));
    }
    let list: String = all.iter().map(|(n, v)| format!("{n} {v}\n")).collect();
    put("packages", "list", database, format!("{} {}", all.len(), sha256::hash(list.as_bytes())));
    Ok(r)
}

pub fn write(r: &Record) -> String {
    let mut out = format!("{HEADER}\n");
    for ((part, kind, path), value) in r {
        out.push_str(&format!("{part} {kind} {path} {value}\n"));
    }
    out
}

pub fn read(text: &str) -> Result<Record, String> {
    let mut lines = text.lines();
    if lines.next() != Some(HEADER) {
        return Err(format!("not a release record: the first line must be `{HEADER}`"));
    }
    let mut r = Record::new();
    for (n, line) in lines.enumerate() {
        let mut f = line.splitn(4, ' ');
        match (f.next(), f.next(), f.next(), f.next()) {
            (Some(a), Some(b), Some(c), Some(d)) => r.insert((a.into(), b.into(), c.into()), d.into()),
            _ => return Err(format!("line {}: want `part kind path value`", n + 2)),
        };
    }
    Ok(r)
}

/// One line per part that differs; empty when the machine matches the record.
pub fn compare(want: &Record, have: &Record) -> Vec<String> {
    let mut out = Vec::new();
    for (key, w) in want {
        match have.get(key) {
            Some(h) if h == w => {}
            Some(h) => out.push(format!("changed {} {}: {w} -> {h}", key.0, key.2)),
            None => out.push(format!("missing {} {}", key.0, key.2)),
        }
    }
    for (key, h) in have {
        if !want.contains_key(key) {
            out.push(format!("new {} {}: {h}", key.0, key.2));
        }
    }
    out
}

fn run(args: &[String]) -> Result<(String, bool), String> {
    let usage = "use: command-release record|check ROOT BOOT PREFIX KERNEL [RECORD]";
    let (cmd, rest) = args.split_first().ok_or(usage)?;
    let m = match rest {
        [root, boot, prefix, kernel, ..] => Machine { root: root.into(), boot: boot.into(), prefix: prefix.clone(), kernel: kernel.clone() },
        _ => return Err(usage.into()),
    };
    let have = record(&m).map_err(|e| format!("reading the machine: {e}"))?;
    match (cmd.as_str(), &rest[4..]) {
        ("record", []) => Ok((write(&have), true)),
        ("check", [file]) => {
            let text = fs::read_to_string(file).map_err(|e| format!("{file}: {e}"))?;
            let diff = compare(&read(&text)?, &have);
            if diff.is_empty() {
                Ok((format!("same: {} parts match {file}\n", have.len()), true))
            } else {
                Ok((diff.join("\n") + "\n", false))
            }
        }
        _ => Err(usage.into()),
    }
}

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    match run(&args) {
        Ok((out, ok)) => {
            print!("{out}");
            if ok { ExitCode::SUCCESS } else { ExitCode::from(1) }
        }
        Err(e) => {
            eprintln!("command-release: {e}");
            ExitCode::from(2)
        }
    }
}
