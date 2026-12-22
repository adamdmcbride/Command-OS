//! Opt-in Vulkan profiles for a single game process. Match inside the game's
//! runtime so that host-only files cannot silently identify container drivers.
mod proton;
#[path = "../updates/sha256.rs"]
mod sha256;
use std::{
    collections::{BTreeMap, BTreeSet},
    env,
    ffi::{OsStr, OsString},
    fs,
    io::{self, Read},
    os::unix::{ffi::OsStrExt, fs::DirBuilderExt, process::CommandExt},
    path::{Path, PathBuf},
    process::Command,
};
type Result<T> = std::result::Result<T, Box<dyn std::error::Error>>;
const CACHE: [(&str, &str); 3] = [
    ("MESA_SHADER_CACHE_DIR", "mesa"),
    ("DXVK_STATE_CACHE_PATH", "dxvk"),
    ("VKD3D_SHADER_CACHE_PATH", "vkd3d"),
];
const SELECT: [&str; 2] = ["VK_DRIVER_FILES", "VK_ICD_FILENAMES"];

fn ensure(ok: bool, why: &str) -> Result<()> {
    if !ok {
        return Err(why.to_owned().into());
    }
    Ok(())
}
fn pin(value: &str) -> Result<()> {
    ensure(
        value.len() == 64
            && value
                .bytes()
                .all(|b| b.is_ascii_hexdigit() && !b.is_ascii_uppercase())
            && value.trim_matches('0') != "",
        "expected a nonzero lowercase SHA-256",
    )
}
fn elf(path: &Path, library: bool) -> Result<&'static str> {
    let mut header = [0u8; 20];
    fs::File::open(path)?.read_exact(&mut header)?;
    ensure(
        &header[..4] == b"\x7fELF"
            && header[5..7] == [1, 1]
            && header[17] == 0
            && (header[16] == 3 || (!library && header[16] == 2)),
        "expected little-endian ELF executable or shared object",
    )?;
    match (header[4], u16::from_le_bytes([header[18], header[19]])) {
        (1, 3) => Ok("i686"),
        (2, 62) => Ok("x86_64"),
        (2, 183) => Ok("aarch64"),
        _ => Err("unsupported ABI".into()),
    }
}
fn verify(path: &Path, want: &str) -> Result<()> {
    verify_file(path, want, 512 << 20).map(|_| ())
}
fn verify_file(path: &Path, want: &str, budget: u64) -> Result<u64> {
    pin(want)?;
    ensure(path.is_file(), "expected regular profile input")?;
    let file = fs::File::open(path)?;
    let meta = file.metadata()?;
    ensure(
        meta.is_file() && (1..=budget).contains(&meta.len()),
        "unavailable profile input",
    )?;
    ensure(
        sha256::transfer(file, io::sink(), meta.len())? == want,
        "profile input hash mismatch",
    )?;
    Ok(meta.len())
}

// A sha256sum list lets the launcher check the actual runtime components
// inside the container. Parse exactly the bytes that matched the profile.
fn runtime_files(path: &Path, want: &str) -> Result<BTreeSet<PathBuf>> {
    pin(want)?;
    ensure(
        path.is_absolute() && path.is_file(),
        "invalid runtime file list",
    )?;
    let mut bytes = Vec::new();
    fs::File::open(path)?.take(65537).read_to_end(&mut bytes)?;
    ensure(
        bytes.len() <= 65536 && sha256::hash(&bytes) == want,
        "runtime file list size or digest mismatch",
    )?;
    let mut paths = BTreeSet::new();
    let mut remaining = 512 << 20;
    for line in std::str::from_utf8(&bytes)?.lines() {
        let (hash, name) = line.split_once("  ").ok_or("invalid runtime file row")?;
        let file = Path::new(name);
        ensure(
            paths.len() < 128
                && file.is_absolute()
                && !name.chars().any(char::is_control)
                && !file
                    .components()
                    .any(|c| c == std::path::Component::ParentDir)
                && paths.insert(file.to_owned()),
            "invalid, duplicate or excessive runtime paths",
        )?;
        remaining -= verify_file(file, hash, remaining)?;
    }
    ensure(!paths.is_empty(), "empty runtime file list")?;
    Ok(paths)
}

type Vars = BTreeMap<OsString, OsString>;
struct Plan {
    changes: Vars,
    key: String,
    abi: &'static str,
}
fn plan(
    data: &str,
    exe: &Path,
    args: &[OsString],
    vars: &Vars,
    missing: impl FnOnce(&Path, &Vars) -> bool,
) -> Result<Plan> {
    let mut fields = BTreeMap::new();
    for line in data
        .lines()
        .filter(|line| !line.is_empty() && !line.starts_with('#'))
    {
        let (k, v) = line.split_once('=').ok_or("invalid profile row")?;
        ensure(
            !v.is_empty() && fields.insert(k, v).is_none(),
            "duplicate or empty field",
        )?;
    }
    let required = [
        "app",
        "executable",
        "library",
        "library_sha256",
        "icd",
        "icd_sha256",
        "runtime_sha256",
        "reason",
    ];
    // The standard launcher never gets the Sarek-specific override. A 32-bit
    // game needs an explicit WoW64 profile using the 64-bit host driver.
    let mut launchers = ["sarek_proton", "proton", "proton_wow64"]
        .into_iter()
        .filter(|key| fields.contains_key(key));
    let launcher = launchers.next();
    let receipt = fields.get("runtime_receipt");
    let files = fields.get("runtime_files");
    let config = fields.get("dxvk_config").copied();
    ensure(
        launchers.next().is_none()
            && !(files.is_some() && receipt.is_some())
            && (config.is_none() || files.is_some())
            && launcher.is_some() == fields.contains_key("proton_sha256")
            && fields.len()
                == required.len()
                    + 2 * usize::from(launcher.is_some())
                    + usize::from(receipt.is_some() || files.is_some())
                    + usize::from(config.is_some())
            && required.iter().all(|&k| fields.contains_key(k)),
        "unknown or missing profile field",
    )?;
    if let Some(path) = files {
        let checked = runtime_files(Path::new(path), fields["runtime_sha256"])?;
        if let Some(name) = config {
            ensure(
                checked
                    .get(Path::new(name))
                    .is_some_and(|p| p.as_os_str() == name)
                    && !name.contains([',', ';']),
                "need one verified DXVK configuration file",
            )?;
            ensure(
                !vars.contains_key(OsStr::new("DXVK_CONFIG"))
                    && vars
                        .get(OsStr::new("DXVK_CONFIG_FILE"))
                        .is_none_or(|v| v == name),
                "existing DXVK configuration differs, leaving it unchanged",
            )?;
        }
    } else if let Some(path) = receipt {
        let path = Path::new(path);
        ensure(path.is_absolute(), "need absolute runtime receipt")?;
        verify(path, fields["runtime_sha256"])?;
    } else if matches!(launcher, Some("proton" | "proton_wow64")) {
        return Err("standard Proton profiles require a runtime receipt".into());
    }
    let app = fields["app"];
    ensure(
        app.parse::<u32>()
            .is_ok_and(|id| id > 0 && id.to_string() == app)
            && vars.get(OsStr::new("SteamAppId")).is_some_and(|v| v == app),
        "wrong Steam app",
    )?;
    let abi = if let Some(key) = launcher {
        ensure(
            vars.get(OsStr::new("STEAM_COMPAT_APP_ID"))
                .is_none_or(|v| v == app),
            "wrong compatibility app",
        )?;
        proton::validate(exe, args, &fields, key)?
    } else {
        ensure(
            exe.is_absolute() && exe.as_os_str() == fields["executable"],
            "wrong game executable",
        )?;
        elf(exe, false)?
    };
    let lib = Path::new(fields["library"]);
    let icd = Path::new(fields["icd"]);
    ensure(
        lib.is_absolute() && icd.is_absolute() && !fields["icd"].contains(':'),
        "invalid driver path",
    )?;
    let expected = if abi == "aarch64" {
        "libvulkan_broadcom.so"
    } else {
        "libvulkan_intel_hasvk.so"
    };
    ensure(
        lib.file_name() == Some(OsStr::new(expected)) && elf(lib, true)? == abi,
        "wrong driver or ABI",
    )?;
    for name in SELECT {
        if let Some(value) = vars.get(OsStr::new(name)) {
            ensure(
                value == icd.as_os_str(),
                "existing Vulkan selection differs, leaving it unchanged",
            )?;
        }
    }
    verify(lib, fields["library_sha256"])?;
    verify(icd, fields["icd_sha256"])?;
    pin(fields["runtime_sha256"])?;
    // Both file pins come from the approved provider record. Do not rewrite an
    // ICD or manufacture a loader path. A Vulkan probe must confirm actual maps.
    let mut identity = Vec::new();
    let mut field = |value: &[u8]| {
        identity.extend_from_slice(&(value.len() as u64).to_le_bytes());
        identity.extend_from_slice(value);
    };
    field(abi.as_bytes());
    for k in required.into_iter().filter(|k| *k != "reason") {
        field(fields[k].as_bytes());
    }
    if files.is_some() {
        field(b"runtime-files-v1");
    }
    let mut changes = Vars::new();
    if let Some(name) = config {
        field(b"dxvk-config-v1");
        field(name.as_bytes());
        changes.insert("DXVK_CONFIG_FILE".into(), name.into());
    }
    for name in SELECT {
        if !vars.contains_key(OsStr::new(name)) {
            changes.insert(name.into(), icd.as_os_str().into());
        }
    }
    if let Some(key) = launcher {
        let sarek = key == "sarek_proton";
        field(if sarek { b"proton-v1" } else { key.as_bytes() });
        field(fields[key].as_bytes());
        field(fields["proton_sha256"].as_bytes());
        let fallback =
            sarek && config.is_none() && proton::automatic(vars) && missing(lib, &changes);
        field(&[fallback as u8]);
        if fallback {
            changes.insert(proton::SWITCH.into(), "1".into());
            eprintln!(
                "command-game-profile app={app} requesting DXVK Sarek for missing Vulkan features"
            );
        }
    }
    for (k, v) in vars {
        let bytes = k.as_bytes();
        if config.is_some() && bytes == b"DXVK_CONFIG_FILE" {
            continue; // Already included in the key, whether inherited or set here.
        }
        if [
            "MESA_",
            "V3D_",
            "V3DV_",
            "HASVK_",
            "INTEL_",
            "FEX_",
            "FEXCONFIG_",
            "DXVK_",
            "VKD3D_",
            "PROTON_",
            "LD_LIBRARY_PATH",
            "LD_PRELOAD",
        ]
        .iter()
        .any(|prefix| bytes.starts_with(prefix.as_bytes()))
        {
            field(bytes);
            field(v.as_bytes());
        }
    }
    let key = sha256::hash(&identity);
    let base = vars
        .get(OsStr::new("XDG_CACHE_HOME"))
        .filter(|v| !v.is_empty())
        .map(PathBuf::from)
        .or_else(|| {
            vars.get(OsStr::new("HOME"))
                .map(|s| Path::new(s).join(".cache"))
        })
        .ok_or("missing cache root")?;
    ensure(base.is_absolute(), "need absolute cache root")?;
    let root = base
        .join("command-os/games/v1")
        .join(app)
        .join(abi)
        .join(&key);
    for (name, dir) in CACHE {
        if !vars.contains_key(OsStr::new(name)) {
            changes.insert(name.into(), root.join(dir).into());
        }
    }
    Ok(Plan { changes, key, abi })
}
fn main() -> Result<()> {
    let args: Vec<_> = env::args_os().skip(1).collect();
    let [profile, sep, app, rest @ ..] = args.as_slice() else {
        return Err("usage: command-game-profile PROFILE -- GAME [ARGS...]".into());
    };
    ensure(sep == "--", "expected --")?;
    let mut data = String::new();
    fs::File::open(profile)?
        .take(16385)
        .read_to_string(&mut data)?;
    ensure(data.len() <= 16384, "oversize profile")?;
    let launch = plan(
        &data,
        Path::new(app),
        rest,
        &env::vars_os().collect(),
        proton::missing,
    )?;
    for (k, _) in CACHE {
        if let Some(dir) = launch.changes.get(OsStr::new(k)) {
            fs::DirBuilder::new()
                .mode(0o700)
                .recursive(true)
                .create(dir)?;
        }
    }
    eprintln!("command-game-profile abi={} key={}", launch.abi, launch.key);
    Err(Command::new(app)
        .args(rest)
        .envs(launch.changes)
        .exec()
        .into())
}
#[cfg(all(test, target_os = "linux"))]
mod selection;
#[cfg(test)]
mod tests;
