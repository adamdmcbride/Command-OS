use super::*;

#[test]
fn verify_runtime_file_list() -> Result<()> {
    let root = env::temp_dir().join(format!("component list {}", std::process::id()));
    fs::create_dir(&root)?;
    let file = root.join("libvulkan-guest.so");
    let manifest = root.join("manifest");
    fs::write(&file, b"bridge")?;
    let hash = sha256::hash(b"bridge");
    let row = format!("{hash}  {}\n", file.display());
    let check = |text: &str| -> Result<()> {
        fs::write(&manifest, text)?;
        runtime_files(&manifest, &sha256::hash(text.as_bytes())).map(|_| ())
    };
    check(&row)?;
    assert_eq!(verify_file(&file, &hash, 6)?, 6);
    assert!(verify_file(&file, &hash, 5).is_err());
    assert!(runtime_files(&manifest, &hash).is_err());
    for bad in [
        String::new(),
        format!("{hash}  relative"),
        format!("{hash}  {}/../missing", root.display()),
        format!("{hash}  {}", root.display()),
        format!("{hash}  {}\t", file.display()),
        format!("{row}{row}"),
        format!("{row}\n"),
        row.replace("  /", " /"),
        row.replace(&hash, &sha256::hash(b"wrong")),
        "x".repeat(65537),
    ] {
        assert!(check(&bad).is_err());
    }
    fs::remove_file(file)?;
    assert!(check(&row).is_err());
    fs::remove_dir_all(root)?;
    Ok(())
}

fn native(data: &str, exe: &Path, vars: &Vars) -> Result<Plan> {
    plan(data, exe, &[], vars, |_, _| panic!("probed a native game"))
}

#[test]
fn proton_host_driver_and_guest_abi() -> Result<()> {
    let root = env::temp_dir().join(format!("wow64-{}", std::process::id()));
    fs::create_dir(&root)?;
    let game = root.join("board.exe");
    let launcher = root.join("proton");
    let receipt = root.join("receipt");
    let icd = root.join("vulkan.json");
    let (machine, name) = match env::consts::ARCH {
        "aarch64" => (183, "broadcom"),
        "x86_64" => (62, "intel_hasvk"),
        _ => return fs::remove_dir(root).map_err(Into::into),
    };
    let lib = root.join(format!("libvulkan_{name}.so"));
    let mut elf = [0u8; 64];
    elf[..7].copy_from_slice(b"\x7fELF\x02\x01\x01");
    elf[16] = 3;
    elf[18] = machine;
    fs::write(&lib, elf)?;
    fs::write(&launcher, b"launcher")?;
    fs::write(&receipt, b"runtime")?;
    fs::write(&icd, b"icd")?;
    let vars = Vars::from([
        ("SteamAppId".into(), "123".into()),
        ("HOME".into(), root.clone().into()),
    ]);
    let args = ["run".into(), game.clone().into_os_string()];
    let mut caches = std::collections::BTreeSet::new();
    for (key, cpu, magic) in [("proton_wow64", 0x14cu16, 1), ("proton", 0x8664u16, 2)] {
        let mut pe = [0u8; 96];
        pe[..2].copy_from_slice(b"MZ");
        pe[60] = 64;
        pe[64..66].copy_from_slice(b"PE");
        pe[68..70].copy_from_slice(&cpu.to_le_bytes());
        pe[86] = 2;
        pe[88..90].copy_from_slice(&[0x0b, magic]);
        fs::write(&game, pe)?;
        let data = format!(
            "app=123\nexecutable={}\nlibrary={}\nlibrary_sha256={}\nicd={}\nicd_sha256={}\n\
             runtime_sha256={}\nreason=test\n{key}={}\nproton_sha256={}\nruntime_receipt={}",
            game.display(),
            lib.display(),
            sha256::hash(&elf),
            icd.display(),
            sha256::hash(b"icd"),
            sha256::hash(b"runtime"),
            launcher.display(),
            sha256::hash(b"launcher"),
            receipt.display()
        );
        let check = || {
            plan(&data, &launcher, &args, &vars, |_, _| {
                panic!("unexpected probe")
            })
        };
        let launch = check()?;
        assert_eq!(launch.abi, env::consts::ARCH);
        assert!(!launch.changes.contains_key(OsStr::new(proton::SWITCH)));
        assert!(caches.insert(launch.key));
        let config = root.join("per game.conf");
        let option = b"dxvk.enablePresentTiming = False\n";
        fs::write(&config, option)?;
        let manifest = format!("{}  {}\n", sha256::hash(option), config.display());
        fs::write(&receipt, &manifest)?;
        let listed = data.replace("runtime_receipt=", "runtime_files=").replace(
            &sha256::hash(b"runtime"),
            &sha256::hash(manifest.as_bytes()),
        );
        let selected = format!("{listed}\ndxvk_config={}", config.display());
        let launch_with = |text: &str, vars: &Vars| {
            plan(text, &launcher, &args, vars, |_, _| {
                panic!("implicit Sarek override")
            })
        };
        let custom = launch_with(&selected, &vars)?;
        assert!(launch_with(&format!("{selected}/"), &vars).is_err());
        assert_ne!(launch_with(&listed, &vars)?.key, custom.key);
        assert_eq!(
            custom.changes[OsStr::new("DXVK_CONFIG_FILE")],
            config.as_os_str()
        );
        assert!(launch_with(&format!("{listed}\ndxvk_config={}", game.display()), &vars).is_err());
        assert!(launch_with(&format!("{data}\ndxvk_config={}", config.display()), &vars).is_err());
        let mut inherited = vars.clone();
        inherited.insert("DXVK_CONFIG_FILE".into(), config.clone().into_os_string());
        assert_eq!(launch_with(&selected, &inherited)?.key, custom.key);
        inherited.insert("DXVK_CONFIG_FILE".into(), "/other".into());
        assert!(launch_with(&selected, &inherited).is_err());
        inherited.remove(OsStr::new("DXVK_CONFIG_FILE"));
        inherited.insert("DXVK_CONFIG".into(), "explicit".into());
        assert!(launch_with(&selected, &inherited).is_err());
        if key == "proton" {
            let sarek = selected.replace("\nproton=", "\nsarek_proton=");
            assert!(!launch_with(&sarek, &vars)?
                .changes
                .contains_key(OsStr::new(proton::SWITCH)));
        }
        fs::write(&config, b"changed")?;
        assert!(launch_with(&selected, &vars).is_err());
        fs::write(&receipt, b"runtime")?;
        pe[87] = 0x20;
        fs::write(&game, pe)?;
        assert!(check().is_err());
    }
    fs::remove_dir_all(root)?;
    Ok(())
}

#[test]
fn abi_and_driver_round_trip() -> Result<()> {
    let root = env::temp_dir().join(format!("profile-{}", std::process::id()));
    fs::create_dir(&root)?;
    let game = root.join("game with spaces");
    let icd = root.join("driver.json");
    let mut vars = Vars::from([
        ("SteamAppId".into(), "123".into()),
        ("HOME".into(), root.clone().into()),
        ("VKD3D_SHADER_CACHE_PATH".into(), "explicit".into()),
    ]);
    let mut keys = std::collections::BTreeSet::new();
    for (class, machine, driver) in [
        (2, 183, "broadcom"),
        (2, 62, "intel_hasvk"),
        (1, 3, "intel_hasvk"),
    ] {
        let lib = root.join(format!("libvulkan_{driver}.so"));
        let mut elf = [0u8; 64];
        elf[..7].copy_from_slice(&[127, 69, 76, 70, class, 1, 1]);
        elf[16] = 3;
        elf[18] = machine;
        fs::write(&game, elf)?;
        let manifest = format!(r#"{{"ICD":{{"library_path":"{}"}}}}"#, lib.display());
        fs::write(&icd, &manifest)?;
        let mut first = None;
        for tag in [1, 2, 1] {
            elf[63] = tag;
            fs::write(&lib, elf)?;
            let data=format!("app=123\nexecutable={}\nlibrary={}\nlibrary_sha256={}\nicd={}\nicd_sha256={}\nruntime_sha256={}\nreason=fixture",
                game.display(),lib.display(),sha256::hash(&elf),icd.display(),sha256::hash(manifest.as_bytes()),sha256::hash(b"native"));
            let result = native(&data, &game, &vars)?;
            assert!(!result
                .changes
                .contains_key(OsStr::new("VKD3D_SHADER_CACHE_PATH")));
            assert!(result
                .changes
                .contains_key(OsStr::new("MESA_SHADER_CACHE_DIR")));
            assert!(result
                .changes
                .contains_key(OsStr::new("DXVK_STATE_CACHE_PATH")));
            assert!(keys.insert(result.key.clone()) || tag == 1);
            if tag == 1 {
                assert_eq!(first.get_or_insert(result.key.clone()), &result.key);
            }
            vars.insert("HASVK_HSW_VA64".into(), "1".into());
            assert_ne!(result.key, native(&data, &game, &vars)?.key);
            vars.remove(OsStr::new("HASVK_HSW_VA64"));
            vars.insert("VK_DRIVER_FILES".into(), "/different".into());
            assert!(native(&data, &game, &vars).is_err());
            vars.remove(OsStr::new("VK_DRIVER_FILES"));
            assert!(native(&data.replace("app=123", "app=42"), &game, &vars).is_err());
            assert!(native(&data, &lib, &vars).is_err());
            assert!(native(&format!("{data}\napp=123"), &game, &vars).is_err());
            fs::write(&lib, [0u8; 64])?;
            assert!(native(&data, &game, &vars).is_err());
        }
    }
    assert_eq!(keys.len(), 6);
    fs::remove_dir_all(root)?;
    Ok(())
}
