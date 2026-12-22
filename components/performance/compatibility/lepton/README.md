# Public Lepton for Command OS

Build the host tools in native ARM64 Linux using Git, Cargo, a C toolchain, pkg-config, liblzma development files, Python and zstd. The script exports Valve's pinned Git tree, builds all three Rust programs with their locked dependencies and tests an APK manifest before producing the archive. The package includes Valve's license notices and the dependency version and license lists. [Valve source](https://gitlab.steamos.cloud/frame-public/lepton) · [License overview](https://gitlab.steamos.cloud/frame-public/lepton/-/blob/273ad7d11f67f30205f2e5274775fe17a0cc7d9f/LICENSE.md)

```sh
git clone --branch v3.3.3 --depth 1 https://gitlab.steamos.cloud/frame-public/lepton.git lepton-source
bash components/performance/compatibility/lepton/build-host.sh lepton-source lepton-host.tar.zst
sudo bash components/performance/compatibility/lepton/install-host.sh "$mounted_command_root" lepton-host.tar.zst "$build_sha256"
```

The launcher lives at `/opt/command-os/lepton-host/lepton`. The installed APK helper can inspect a game directly with `/opt/command-os/lepton-host/liblepton/apk_extractor/bin/apk-info-extractor --print-app-id game.apk`. The host archive also contains the mDNS helper, Binder control program, seccomp profile and container overlay.

Launching an Android game through Lepton additionally requires the matching Lepton Android filesystem. Valve publishes build definitions for Android 11 and 14. Their license overview assigns MIT to the compatibility tool and GPL-3.0 to the combined image, with the components inside it retaining their respective terms. The Command host archive contains the host tools and overlay only. [Image build definitions](https://gitlab.steamos.cloud/frame-public/lepton/-/tree/273ad7d11f67f30205f2e5274775fe17a0cc7d9f/image-14) · [Android image license](https://gitlab.steamos.cloud/frame-public/lepton/-/blob/273ad7d11f67f30205f2e5274775fe17a0cc7d9f/LICENSES/image.md)
