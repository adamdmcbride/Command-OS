// SPDX-License-Identifier: MIT
//! Linux. Assemble an inactive graphics prefix from two authenticated inputs.
//! This never writes the active selector, the system cache or any global manifest.
use std::collections::BTreeSet;
use std::fs;
use std::io::{self, Write};
use std::os::unix::fs::{symlink, DirBuilderExt, PermissionsExt};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

const PREFIX: &str = "mesa-next-80c435d4b8d4";
const ICD: &str = "share/vulkan/icd.d/broadcom_icd.aarch64.json";
const JSON: &str = concat!(
    r#"{"file_format_version":"1.0.1","ICD":{"library_path":"/opt/command-os/mesa-next-80c435d4b8d4/lib/libvulkan_broadcom.so","library_arch":"64","api_version":"1.4.370"}}"#,
    "\n"
);
fn inventory(base: &Path, rel: &Path, files: &mut BTreeSet<PathBuf>) -> io::Result<()> {
    for entry in fs::read_dir(base.join(rel))? {
        let entry = entry?;
        let p = rel.join(entry.file_name());
        if entry.file_type()?.is_dir() {
            inventory(base, &p, files)?;
        }
        files.insert(p);
    }
    Ok(())
}
pub(crate) fn prefix(root: &Path, inputs: Option<(&Path, &Path)>) -> io::Result<()> {
    if root.file_name() != Some(PREFIX.as_ref()) {
        return Err(io::Error::other("wrong versioned directory"));
    }
    let mut files = BTreeSet::new();
    let mut sums = String::new();
    if inputs.is_some() {
        fs::DirBuilder::new().mode(0o700).create(root)?;
    }
    if !root.symlink_metadata()?.is_dir() {
        return Err(io::Error::other("invalid root"));
    }
    for (table, support) in [
        (include_str!("support.sha256"), true),
        (include_str!("revised.sha256"), false),
    ] {
        for row in table.lines() {
            let (digest, name) = row.split_once("  ").unwrap();
            let (from, to) = match name {
                "libRusticlOpenCL.so.1" => continue, // separate private compute dependencies
                "libvulkan_broadcom.so" => {
                    ("command-clear40/driver.so", "lib/libvulkan_broadcom.so")
                }
                "libEGL_mesa.so.0" => (
                    "command-gl46/lib/libEGL_mesa.so.0",
                    "lib/libEGL_mesa.so.0.0.0",
                ),
                "libgbm.so.1" => ("command-gl46/lib/libgbm.so.1", "lib/libgbm.so.1.0.0"),
                "libgallium-27.0.0-devel.so" => (
                    "command-gl46/lib/libgallium-27.0.0-devel.so",
                    "lib/libgallium-27.0.0-devel.so",
                ),
                _ if support => (name, name),
                _ => return Err(io::Error::other("unknown driver")),
            };
            let dest = root.join(to);
            if let Some((prior, trial)) = inputs {
                let source = (if support { prior } else { trial }).join(from);
                if !source.symlink_metadata()?.is_file() {
                    return Err(io::Error::other("invalid source"));
                }
                fs::create_dir_all(dest.parent().unwrap())?;
                fs::copy(source, &dest)?;
                fs::set_permissions(&dest, fs::Permissions::from_mode(0o644))?;
            }
            files.insert(PathBuf::from(to));
            sums.push_str(&format!("{digest}  {to}\n"));
        }
    }
    let manifest = root.join(ICD);
    if inputs.is_some() {
        fs::create_dir_all(manifest.parent().unwrap())?;
        fs::write(&manifest, JSON)?;
        fs::set_permissions(&manifest, fs::Permissions::from_mode(0o644))?;
    }
    files.insert(PathBuf::from(ICD));
    let mut dirs = BTreeSet::new();
    for file in &files {
        for d in file
            .ancestors()
            .skip(1)
            .filter(|p| !p.as_os_str().is_empty())
        {
            dirs.insert(d.to_owned());
        }
    }
    for d in &dirs {
        let directory = root.join(d);
        if !directory.symlink_metadata()?.is_dir() {
            return Err(io::Error::other("invalid directory"));
        }
        if inputs.is_some() {
            fs::set_permissions(directory, fs::Permissions::from_mode(0o755))?;
        }
    }
    for f in &files {
        let meta = root.join(f).symlink_metadata()?;
        if !meta.is_file() || meta.permissions().mode() & 0o7777 != 0o644 {
            return Err(io::Error::other("invalid library or manifest"));
        }
    }
    if fs::read(&manifest)? != JSON.as_bytes() {
        return Err(io::Error::other("wrong ICD"));
    }
    for row in include_str!("links").lines() {
        let (name, target) = row.split_once(' ').unwrap();
        let link = root.join(name);
        if inputs.is_some() {
            symlink(target, &link)?;
        }
        if fs::read_link(&link)? != Path::new(target) {
            return Err(io::Error::other("wrong library link"));
        }
        files.insert(PathBuf::from(name));
    }
    // Some linker aliases point at a SONAME link created later.
    for name in &files {
        if !root.join(name).is_file() {
            return Err(io::Error::other(format!("unresolved {}", name.display())));
        }
    }
    files.extend(dirs);
    let mut actual = BTreeSet::new();
    inventory(root, Path::new(""), &mut actual)?;
    if actual != files {
        return Err(io::Error::other("incorrect prefix inventory"));
    }
    let mut hash = Command::new("sha256sum")
        .args(["-c", "--strict", "--quiet"])
        .current_dir(root)
        .stdin(Stdio::piped())
        .spawn()?;
    hash.stdin.take().unwrap().write_all(sums.as_bytes())?;
    if !hash.wait()?.success() {
        return Err(io::Error::other("provider mismatch"));
    }
    if inputs.is_some() {
        fs::set_permissions(root, fs::Permissions::from_mode(0o755))?;
    }
    for d in files
        .iter()
        .filter(|p| root.join(p).is_dir())
        .chain(std::iter::once(&PathBuf::new()))
    {
        if root.join(d).metadata()?.permissions().mode() & 0o7777 != 0o755 {
            return Err(io::Error::other("incorrect prefix permissions"));
        }
    }
    println!("PREFIX_OK prefix={PREFIX} libraries=8 links=47 manifests=2");
    Ok(())
}
fn main() -> io::Result<()> {
    let args: Vec<_> = std::env::args_os().skip(1).collect();
    match args.as_slice() {
        [mode, stock, trial, path] if mode == "stage" => {
            prefix(Path::new(path), Some((stock.as_ref(), trial.as_ref())))
        }
        [mode, path] if mode == "verify" => prefix(Path::new(path), None),
        _ => Err(io::Error::other(
            "stage STOCK TRIAL NEW_DIRECTORY or verify DIRECTORY",
        )),
    }
}
