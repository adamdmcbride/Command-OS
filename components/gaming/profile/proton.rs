//! Match each pinned Proton launcher to its Windows game architecture.
//! The probe runs inside the current runtime, before Proton starts Wine.
use super::*;
use std::{
    io::{Seek, SeekFrom},
    process::Stdio,
    thread,
    time::{Duration, Instant},
};

pub(super) const SWITCH: &str = "PROTON_DXVK_SAREK";

pub(super) fn validate(
    launcher: &Path,
    args: &[OsString],
    fields: &BTreeMap<&str, &str>,
    key: &str,
) -> Result<&'static str> {
    ensure(
        launcher.is_absolute() && launcher.as_os_str() == fields[key],
        "wrong Proton launcher",
    )?;
    verify(launcher, fields["proton_sha256"])?;
    let [action, game, ..] = args else {
        return Err("missing Proton action or game".into());
    };
    ensure(
        (action == "run" || action == "waitforexitandrun")
            && Path::new(game).is_absolute()
            && game == fields["executable"],
        "wrong Proton action or game",
    )?;

    // Do not infer the features of a separate 32-bit ICD from a 64-bit probe.
    let mut file = fs::File::open(game)?;
    let mut dos = [0; 64];
    file.read_exact(&mut dos)?;
    ensure(&dos[..2] == b"MZ", "missing DOS header")?;
    let offset = u32::from_le_bytes(dos[60..64].try_into()?);
    file.seek(SeekFrom::Start(offset.into()))?;
    let mut pe = [0; 26];
    file.read_exact(&mut pe)?;
    let (machine, magic) = if key == "proton_wow64" {
        (0x014cu16, 0x010bu16)
    } else {
        (0x8664u16, 0x020bu16)
    };
    ensure(
        offset >= 64
            && &pe[..4] == b"PE\0\0"
            && pe[4..6] == machine.to_le_bytes()
            && pe[24..] == magic.to_le_bytes()
            && pe[22] & 2 != 0
            && pe[23] & 0x20 == 0,
        "Windows executable does not match Proton profile ABI",
    )?;
    match env::consts::ARCH {
        "aarch64" | "x86_64" => Ok(env::consts::ARCH),
        _ => Err("unsupported host ABI for Proton probe".into()),
    }
}

pub(super) fn automatic(vars: &Vars) -> bool {
    ![
        SWITCH,
        "PROTON_USE_WINED3D",
        "PROTON_USE_WINED3D11",
        "PROTON_NO_D3D11",
        "DXVK_FILTER_DEVICE_NAME",
        "DXVK_FILTER_DEVICE_UUID",
        "DXVK_CONFIG",
        "DXVK_CONFIG_FILE",
        "MESA_VK_DEVICE_SELECT",
        "DRI_PRIME",
        "VK_ADD_DRIVER_FILES",
    ]
    .iter()
    .any(|&k| vars.contains_key(OsStr::new(k)))
}

pub(super) fn missing(lib: &Path, changes: &Vars) -> bool {
    let Ok(path) = env::current_exe() else {
        return false;
    };
    let Ok(mut probe) = Command::new(path.with_file_name("command-vulkan-check"))
        .arg("--expect-driver")
        .arg(lib)
        .envs(changes)
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .spawn()
    else {
        return false;
    };
    let start = Instant::now();
    loop {
        match probe.try_wait() {
            Ok(Some(status)) => return status.code() == Some(10),
            Ok(None) if start.elapsed() < Duration::from_secs(5) => {
                thread::sleep(Duration::from_millis(20))
            }
            _ => {
                let _ = probe.kill();
                let _ = probe.wait();
                return false;
            }
        }
    }
}
