//! Assemble one private, relocatable pair of Intel graphics and compute packages.
use std::fs::{self, File};
use std::io::{self, Read};
use std::os::unix::fs::{symlink, DirBuilderExt};
use std::path::Path;
use std::process::Command;

fn require(ok: bool, msg: &str) -> io::Result<()> {
    if ok {
        Ok(())
    } else {
        Err(io::Error::other(msg))
    }
}
fn elf(p: &Path, bits: u8) -> io::Result<()> {
    let mut h = [0u8; 20];
    File::open(p)?.read_exact(&mut h)?;
    let (class, machine) = match bits {
        32 => (1, 3),
        64 => (2, 62),
        _ => return Err(io::Error::other("width")),
    };
    require(
        &h[..4] == b"\x7fELF"
            && h[4] == class
            && h[5] == 1
            && matches!(u16::from_le_bytes([h[16], h[17]]), 2 | 3)
            && u16::from_le_bytes([h[18], h[19]]) == machine,
        &format!("wrong {bits}-bit ELF at {}", p.display()),
    )
}
fn copy(src: &Path, dst: &Path) -> io::Result<()> {
    let kind = src.symlink_metadata()?.file_type();
    if kind.is_dir() {
        fs::create_dir(dst)?;
        for e in fs::read_dir(src)? {
            let e = e?;
            copy(&e.path(), &dst.join(e.file_name()))?;
        }
    } else if kind.is_symlink() {
        let target = src.read_link()?;
        require(target.is_relative(), "absolute library link")?;
        symlink(target, dst)?;
    } else {
        require(kind.is_file(), "expected regular file")?;
        fs::copy(src, dst)?;
    }
    Ok(())
}
fn sum(dir: &Path, name: &str) -> io::Result<String> {
    let out = Command::new("sha256sum")
        .current_dir(dir)
        .args(["--", name])
        .output()?;
    require(out.status.success(), "sha256sum failed")?;
    String::from_utf8(out.stdout).map_err(io::Error::other)
}
fn manifest(dir: &Path) -> io::Result<()> {
    fn scan(dir: &Path, root: &Path, list: &mut Vec<String>) -> io::Result<()> {
        for e in fs::read_dir(dir)? {
            let p = e?.path();
            let name = p
                .strip_prefix(root)
                .unwrap()
                .to_str()
                .ok_or_else(|| io::Error::other("path encoding"))?;
            if p.is_symlink() {
                require(
                    p.canonicalize()?.starts_with(root),
                    "library link escaped package",
                )?;
            } else if p.is_dir() {
                scan(&p, root, list)?
            } else {
                list.push(name.to_owned())
            }
        }
        Ok(())
    }
    let mut files = Vec::new();
    scan(dir, dir, &mut files)?;
    files.sort();
    let mut sums = String::new();
    for f in files {
        sums.push_str(&sum(dir, &f)?);
    }
    fs::write(dir.join("installed.sums"), sums)?;
    require(
        Command::new("sha256sum")
            .current_dir(dir)
            .args(["--quiet", "-c", "installed.sums"])
            .status()?
            .success(),
        "package check failed",
    )
}
fn icd(file: &str) -> String {
    format!("{{\"file_format_version\":\"1.0.1\",\"ICD\":{{\"library_path\":\"{file}\",\"api_version\":\"1.4.371\"}}}}\n")
}
fn stage(bin: &Path, rt: &Path, out: &Path) -> io::Result<()> {
    let g = out.join("graphics");
    let c = out.join("compute");
    fs::create_dir(&g)?;
    fs::create_dir(&c)?;
    fs::create_dir(c.join("clbg"))?;
    for (dest, name) in [(&g, "iris-graphics-unified"), (&c, "iris-opencl31-unified")] {
        elf(&bin.join(name), 64)?;
        copy(&bin.join(name), &dest.join(name))?;
    }
    fs::write(g.join("hasvk.json"), icd("libcommand_hasvk27.so"))?;
    fs::write(
        g.join("egl.json"),
        "{\"file_format_version\":\"1.0.0\",\"ICD\":{\"library_path\":\"libEGL_mesa.so.0\"}}\n",
    )?;
    for name in ["vendors", "kernel.spv", "libc", "libc32", "icd", "icd32"] {
        copy(&rt.join(name), &c.join(name))?;
    }
    for bits in [64, 32] {
        let lib = format!("lib{bits}");
        let gl = g.join(&lib);
        copy(&bin.join(&lib), &gl)?;
        for name in [
            "libgallium-27.0.0-devel.so",
            "libEGL_mesa.so.0",
            "libGLX_mesa.so.0",
            "libgbm.so.1",
            "dri/crocus_dri.so",
            "gbm/dri_gbm.so",
        ] {
            elf(&gl.join(name), bits)?;
        }
        let vk = bin.join(format!("hasvk{bits}.so"));
        elf(&vk, bits)?;
        let target = gl.join("libcommand_hasvk27.so");
        require(
            !target.try_exists()?,
            "keep HasVK separate from the GL install",
        )?;
        fs::copy(&vk, &target)?;
        fs::hard_link(target, c.join(format!("clbg/hasvk{bits}.so")))?;
        fs::write(
            c.join(format!("clbg/driver{bits}.json")),
            icd(&format!("./hasvk{bits}.so")),
        )?;
        for program in [
            "big", "fan", "formats", "fp64", "many", "rw", "samplers", "work",
        ] {
            let name = format!("{program}{bits}");
            elf(&rt.join(&name), bits)?;
            copy(&rt.join(&name), &c.join(&name))?;
        }
        let pack = format!("pack{bits}.zst");
        fs::hard_link(rt.join(&pack), c.join(&pack))?;
        let sub = format!("typed{bits}");
        let typed = c.join(&sub);
        fs::create_dir(&typed)?;
        let cl = bin.join(format!("rusticl{bits}.so"));
        elf(&cl, bits)?;
        let name = "libRusticlOpenCL.so.1";
        fs::copy(cl, typed.join(name))?;
        let original = fs::read_to_string(rt.join(sub).join("files.sums"))?;
        let mut seen = 0;
        let mut sums = String::new();
        for line in original.lines() {
            if line.ends_with("  libRusticlOpenCL.so.1") {
                seen += 1;
                sums.push_str(&sum(&typed, name)?);
            } else {
                sums.push_str(line);
                sums.push('\n');
            }
        }
        require(seen == 1, "expected exactly one original Rusticl entry")?;
        fs::write(typed.join("files.sums"), sums)?;
    }
    manifest(&g)?;
    manifest(&c)
}
fn main() -> io::Result<()> {
    let args: Vec<_> = std::env::args_os().collect();
    require(
        args.len() == 4,
        "usage: stage BINARIES IRIS66_RUNTIME NEW_DIRECTORY",
    )?;
    let bin = Path::new(&args[1]).canonicalize()?;
    let runtime = Path::new(&args[2]).canonicalize()?;
    let dest = Path::new(&args[3]);
    fs::DirBuilder::new().mode(0o700).create(dest)?;
    let dest = dest.canonicalize()?;
    if let Err(err) = stage(&bin, &runtime, &dest) {
        fs::remove_dir_all(&dest)?;
        return Err(err);
    }
    println!("IRIS67_STAGE_PASS {}", dest.display());
    Ok(())
}
