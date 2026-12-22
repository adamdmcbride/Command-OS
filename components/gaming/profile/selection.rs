use super::*;
use std::os::unix::fs::symlink;

#[test]
#[ignore = "needs the Linux CMake probe and Proton fixtures"]
fn proton_selection() -> Result<()> {
    let root = env::temp_dir().join(format!("profile selection {}", std::process::id()));
    fs::create_dir(&root)?;
    let dir = env::current_exe()?.parent().unwrap().to_owned();
    let loader = PathBuf::from(env::var_os("TEST_LOADER").unwrap());
    let proton = PathBuf::from(env::var_os("TEST_PROTON").unwrap());
    let play = root.join("command-play");
    symlink(env::var_os("TEST_PLAY").unwrap(), &play)?;
    symlink(
        dir.join("command-game-profile"),
        root.join("command-game-profile"),
    )?;
    let lib = root.join(if cfg!(target_arch = "aarch64") {
        "libvulkan_broadcom.so"
    } else {
        "libvulkan_intel_hasvk.so"
    });
    fs::copy(&loader, &lib)?;
    let other = root.join("other").join(lib.file_name().unwrap());
    fs::create_dir(root.join("other"))?;
    fs::copy(&loader, &other)?;
    let icd = root.join("test.json");
    fs::write(&icd, "fixture")?;
    let game = root.join("test game.exe");
    let mut pe = [0u8; 96];
    pe[..2].copy_from_slice(b"MZ");
    pe[60] = 64;
    pe[64..70].copy_from_slice(b"PE\0\0\x64\x86");
    pe[86] = 2;
    pe[88..90].copy_from_slice(&[0x0b, 2]);
    fs::write(&game, pe)?;
    let data=format!("app=123\nexecutable={}\nlibrary={}\nlibrary_sha256={}\nicd={}\nicd_sha256={}\nruntime_sha256={}\nreason=fixture\nsarek_proton={}\nproton_sha256={}",
        game.display(),lib.display(),sha256::hash(&fs::read(&lib)?),icd.display(),sha256::hash(b"fixture"),sha256::hash(b"runtime"),proton.display(),sha256::hash(&fs::read(&proton)?));
    let profile = root.join("fixture.profile");
    fs::write(&profile, &data)?;
    let launch = |mode: &str, driver: &Path| {
        let mut cmd = Command::new("bash");
        cmd.env_clear()
            .env("PATH", "/usr/bin:/bin")
            .env("SteamAppId", "123")
            .env("HOME", &root)
            .env("TEST_GPU", mode)
            .env("TEST_LIBRARY", driver)
            .env("LD_LIBRARY_PATH", loader.parent().unwrap())
            .arg(&play)
            .arg("--windowed")
            .arg("--profile")
            .arg(&profile)
            .arg("--")
            .arg(&proton)
            .arg("waitforexitandrun")
            .arg(&game)
            .arg("a b");
        cmd
    };
    let run = |cmd: &mut Command, expected: &str| -> Result<String> {
        let out = cmd.output()?;
        assert!(
            out.status.success(),
            "{:?}: {}",
            cmd,
            String::from_utf8_lossy(&out.stderr)
        );
        let text = String::from_utf8(out.stdout)?;
        let lines: Vec<_> = text.lines().collect();
        assert_eq!(lines[0], expected);
        assert_eq!(
            &lines[2..],
            &["waitforexitandrun", game.to_str().unwrap(), "a b"]
        );
        assert!(Path::new(lines[1]).is_dir());
        Ok(lines[1].to_owned())
    };
    let normal = run(&mut launch("modern", &lib), "unset")?;
    let fallback = run(&mut launch("old", &lib), "1")?;
    assert_ne!(normal, fallback);
    for mode in ["no-index", "no-storage"] {
        assert_eq!(run(&mut launch(mode, &lib), "1")?, fallback);
    }
    for mode in ["multiple", "cpu", "wrong-vendor", "broken", "modern"] {
        assert_eq!(run(&mut launch(mode, &lib), "unset")?, normal);
    }
    assert_eq!(run(&mut launch("old", &other), "unset")?, normal);
    run(launch("old", &lib).env(proton::SWITCH, "0"), "0")?;
    for var in [
        "PROTON_USE_WINED3D",
        "DXVK_FILTER_DEVICE_NAME",
        "DXVK_CONFIG_FILE",
    ] {
        run(launch("old", &lib).env(var, "1"), "unset")?;
    }
    assert!(!launch("old", &lib)
        .env("STEAM_COMPAT_APP_ID", "999")
        .output()?
        .status
        .success());
    fs::write(
        &profile,
        data.replace(
            &sha256::hash(&fs::read(&proton)?),
            &sha256::hash(b"other launcher"),
        ),
    )?;
    assert!(!launch("old", &lib).output()?.status.success());
    fs::write(&profile, &data)?;
    pe[68] = 0x4c;
    pe[69] = 1;
    fs::write(&game, pe)?;
    assert!(!launch("old", &lib).output()?.status.success());
    // A standard runtime keeps its own DXVK choice, even on the same
    // feature-limited device used by the Sarek test.
    let receipt = root.join("runtime receipt");
    fs::write(&receipt, b"runtime")?;
    let standard = data.replace("sarek_proton=", "proton=");
    let standard = format!("{standard}\nruntime_receipt={}", receipt.display());
    let wow = standard.replace("\nproton=", "\nproton_wow64=");
    fs::write(&profile, &wow)?;
    // i386 machine with PE32+ magic is still invalid.
    assert!(!launch("old", &lib).output()?.status.success());
    pe[89] = 1;
    fs::write(&game, pe)?;
    let wow_cache = run(&mut launch("old", &lib), "unset")?;
    assert_ne!(wow_cache, normal);
    assert_ne!(wow_cache, fallback);
    assert_ne!(
        run(launch("old", &lib).env("FEX_ROOTFS", "/test"), "unset")?,
        wow_cache
    );
    run(launch("old", &lib).env(proton::SWITCH, "0"), "0")?;
    for bad in [
        data.clone(),
        standard.clone(),
        format!("{wow}\nsarek_proton={}", proton.display()),
        wow.split("\nruntime_receipt=").next().unwrap().to_owned(),
        wow.replace(receipt.to_str().unwrap(), "relative"),
        wow.replace(&sha256::hash(b"runtime"), &sha256::hash(b"wrong")),
    ] {
        fs::write(&profile, bad)?;
        assert!(!launch("old", &lib).output()?.status.success());
    }
    fs::write(&profile, &wow)?;
    fs::write(&receipt, b"changed")?;
    assert!(!launch("old", &lib).output()?.status.success());
    fs::write(&receipt, b"runtime")?;
    assert_eq!(run(&mut launch("modern", &lib), "unset")?, wow_cache);
    pe[68..70].copy_from_slice(&[0x64, 0x86]);
    pe[89] = 2;
    fs::write(&game, pe)?;
    assert!(!launch("old", &lib).output()?.status.success());
    fs::write(&profile, &standard)?;
    let standard_cache = run(&mut launch("old", &lib), "unset")?;
    assert_ne!(standard_cache, wow_cache);
    assert_ne!(standard_cache, normal);
    // Simulate separate thunk and DXVK builds at stable paths. Replacing
    // either file behind an unchanged receipt must block the child.
    let host = root.join("host bridge.so");
    let guest = root.join("dxvk").join("d3d11.dll");
    fs::create_dir(guest.parent().unwrap())?;
    fs::write(&host, b"host")?;
    fs::write(&guest, b"guest")?;
    let list = format!(
        "{}  {}\n{}  {}\n",
        sha256::hash(b"host"),
        host.display(),
        sha256::hash(b"guest"),
        guest.display()
    );
    fs::write(&receipt, &list)?;
    let pinned = standard.replace(&sha256::hash(b"runtime"), &sha256::hash(list.as_bytes()));
    fs::write(&profile, &pinned)?;
    let receipt_cache = run(&mut launch("old", &lib), "unset")?;
    let checked = pinned.replace("runtime_receipt=", "runtime_files=");
    fs::write(&profile, &checked)?;
    let checked_cache = run(&mut launch("old", &lib), "unset")?;
    assert_ne!(receipt_cache, checked_cache);
    let config = root.join("per game.conf");
    let timing = b"dxvk.enablePresentTiming = False\n";
    fs::write(&config, timing)?;
    let with_config = format!("{list}{}  {}\n", sha256::hash(timing), config.display());
    fs::write(&receipt, &with_config)?;
    let with_config_profile = checked.replace(
        &sha256::hash(list.as_bytes()),
        &sha256::hash(with_config.as_bytes()),
    );
    fs::write(
        &profile,
        format!("{with_config_profile}\ndxvk_config={}", config.display()),
    )?;
    let configured = run(
        launch("old", &lib).env("TEST_DXVK_CONFIG", &config),
        "unset",
    )?;
    assert_ne!(configured, checked_cache);
    fs::write(&receipt, &list)?;
    fs::write(&profile, &checked)?;
    for (file, original) in [(&host, "host"), (&guest, "guest")] {
        fs::write(file, "changed")?;
        assert!(!launch("old", &lib).output()?.status.success());
        fs::write(file, original)?;
        assert_eq!(run(&mut launch("old", &lib), "unset")?, checked_cache);
    }
    fs::write(
        &profile,
        format!("{checked}\nruntime_receipt={}", receipt.display()),
    )?;
    assert!(!launch("old", &lib).output()?.status.success());
    fs::remove_dir_all(root)?;
    Ok(())
}
