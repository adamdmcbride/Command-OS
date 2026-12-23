// SPDX-License-Identifier: MIT
//! Build or verify a new disposable Pi 5 standards root on Linux.
//! Never merge into an existing root.
use std::collections::BTreeSet;
use std::fs;
use std::io::{self, Write};
use std::os::unix::fs::{symlink, DirBuilderExt};
use std::path::Path;
use std::process::{Command, Stdio};

const MESA: &str = "opt/command-os/mesa-standards/lib";
const CL: &str = "opt/command-os/rusticl/lib";
const LINK: &str = "opt/command-os/graphics/current";
const VK: &str = "usr/share/vulkan/icd.d/command-os-broadcom.aarch64.json";
const EGL: &str = "usr/share/glvnd/egl_vendor.d/10_command_os_broadcom.json";
const VENDOR: &str = "etc/OpenCL/vendors/rusticl.icd";
const FILES: &[(&str, &str)] = &[
    (
        VK,
        concat!(
            r#"{"file_format_version":"1.0.1","ICD":{"library_path":"/opt/command-os/graphics/current/lib/libvulkan_broadcom.so","library_arch":"64","api_version":"1.4.370"}}"#,
            "\n"
        ),
    ),
    (
        EGL,
        concat!(
            r#"{"file_format_version":"1.0.0","ICD":{"library_path":"/opt/command-os/graphics/current/lib/libEGL_mesa.so.0"}}"#,
            "\n"
        ),
    ),
    (
        VENDOR,
        "/opt/command-os/rusticl/lib/libRusticlOpenCL.so.1\n",
    ),
    (
        "etc/ld.so.conf.d/00-command-os-graphics.conf",
        "/opt/command-os/graphics/current/lib\n/opt/command-os/rusticl/lib\n",
    ),
    ("etc/ld.so.conf", "include /etc/ld.so.conf.d/*.conf\n"),
];

fn regular(path: &Path) -> io::Result<()> {
    if fs::symlink_metadata(path)?.is_file() {
        return Ok(());
    }
    Err(io::Error::other(format!(
        "expected regular file {}",
        path.display()
    )))
}

fn check(root: &Path, input: Option<&Path>) -> io::Result<()> {
    if input.is_some() {
        fs::DirBuilder::new().mode(0o700).create(root)?;
        for (path, body) in FILES {
            let p = root.join(path);
            fs::create_dir_all(p.parent().unwrap())?;
            fs::write(p, body)?;
        }
        fs::create_dir_all(root.join(LINK).parent().unwrap())?;
        symlink("../mesa-standards", root.join(LINK))?;
    }
    if fs::read_link(root.join(LINK))? != Path::new("../mesa-standards") {
        return Err(io::Error::other("incorrect graphics selection"));
    }
    for (path, body) in FILES {
        let p = root.join(path);
        regular(&p)?;
        if fs::read(&p)? != body.as_bytes() {
            return Err(io::Error::other(format!("incorrect record {path}")));
        }
        if [VK, EGL, VENDOR].contains(path) && fs::read_dir(p.parent().unwrap())?.count() != 1 {
            return Err(io::Error::other(format!("competing record near {path}")));
        }
    }
    let mut manifest = String::new();
    let mut names = BTreeSet::new();
    for (source, compute) in [
        (include_str!("drivers.sha256"), false),
        (include_str!("../../../libclc/extra.sha"), true),
    ] {
        for line in source.lines() {
            let (hash, name) = line.split_once("  ").unwrap();
            assert!(name.starts_with("lib") && !name.contains('/') && names.insert(name));
            let dir = if compute || name == "libRusticlOpenCL.so.1" {
                CL
            } else {
                MESA
            };
            let dst = root.join(dir).join(name);
            if let Some(src) = input {
                regular(&src.join(name))?;
                fs::create_dir_all(root.join(dir))?;
                fs::copy(src.join(name), &dst)?;
            }
            regular(&dst)?;
            manifest.push_str(&format!("{hash}  {dir}/{name}\n"));
        }
    }
    assert_eq!(names.len(), 12);
    if fs::read_dir(root.join(MESA))?.count() != 4 || fs::read_dir(root.join(CL))?.count() != 8 {
        return Err(io::Error::other("unexpected library inventory"));
    }
    let mut verify = Command::new("sha256sum")
        .args(["--check", "--strict", "--quiet"])
        .current_dir(root)
        .stdin(Stdio::piped())
        .spawn()?;
    verify
        .stdin
        .take()
        .unwrap()
        .write_all(manifest.as_bytes())?;
    if !verify.wait()?.success() {
        return Err(io::Error::other("library digest mismatch"));
    }
    println!("LAYOUT_OK drivers=5 supplements=7 vendors=3");
    Ok(())
}

fn main() -> io::Result<()> {
    let args: Vec<_> = std::env::args_os().skip(1).collect();
    match args.as_slice() {
        [action, src, out] if action == "stage" => check(Path::new(out), Some(Path::new(src))),
        [action, out] if action == "verify" => check(Path::new(out), None),
        _ => Err(io::Error::other("stage INPUT NEW_ROOT or verify ROOT")),
    }
}
