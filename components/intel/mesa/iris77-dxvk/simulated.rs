// SPDX-License-Identifier: MIT
//! Offline Wine receipts. A no-op driver must never qualify an image.
use super::{pin, require, sha256, vm_inputs};
use std::collections::BTreeMap;

const OLD: &str = "7c6742fcb1c2dc5c4a76c74ca8a2b92fbc32fdbbd9f9149f3c60904810b840e2";
const RANGE: &str = "a05d862a79bfea2ee305e70cfed940f09ca797a5b54598f7ae8ca86a2f20f968";
const X64: &str = "047d4a30e8fcf08a988247bfbc8550b406f909b187659e3d8c69a7cab4e65d5c";
const USER32: &str = "a918b11f627ae773edd0d595855290acc1ff79448eb6c1bbc362ffb983c29192";
const USER64: &str = "e54fd9c3cdfd293fc630b0c8ce1702abd38b1a9f87074eaa603e293b8cd239ee";
const DEFER: &str = "VM_ONLY_D3D9_DEFER\n8d39b7bd3fe54ab40818bfa951c4a54cb9012ac27307eca2f39ab12e5c2ae372  dxvk.conf\n";

enum Model {
    Original,
    Mapped,
    Imported,
    Timing32,
}

fn profile<'a>(log: &'a str, route: &str, bits: u32, model: Model) -> Result<&'a str, String> {
    let label = format!("\nVM TEST {route} {bits}\n");
    require(log.matches(&label).count() == 1, "expected one VM profile")?;
    let block = log
        .split_once(&label)
        .unwrap()
        .1
        .split("\nVM TEST ")
        .next()
        .unwrap();
    let (_, rest) = block
        .split_once("\nSIMULATED_NO_GPU\n")
        .ok_or("missing simulator label")?;
    let manifest = if matches!(model, Model::Timing32) {
        super::TIMING32
    } else {
        super::KIT
    };
    vm_inputs(rest, route, bits, manifest)?;
    let shim = match (bits, model) {
        (32, Model::Imported | Model::Timing32) => USER32,
        (64, Model::Imported) => USER64,
        (64, _) => X64,
        (32, Model::Original) => OLD,
        (32, Model::Mapped) => RANGE,
        _ => return Err("ABI".into()),
    };
    require(
        rest.lines()
            .any(|l| l == format!("{shim}  /tmp/extra/sim{bits}.so")),
        "simulator pin",
    )?;
    Ok(rest)
}
fn draw<'a>(part: &'a str, route: &str, b: u32, api: u32, exit: u32) -> Result<&'a str, String> {
    let start = format!("\nCOMPILE_START profile={route} bits={b} d3d={api}\n");
    let end = format!("\nCOMPILE_END {route} {b} {api} rc={exit}");
    require(part.matches(&start).count() == 1, "ambiguous draw")?;
    let (_, rest) = part.split_once(&start).ok_or("missing draw")?;
    let (data, tail) = rest
        .split_once(&end)
        .ok_or_else(|| format!("wrong exit {route} {b} {api}"))?;
    require(
        tail.is_empty() || tail.starts_with('\n'),
        "malformed draw exit",
    )?;
    let name = format!("d{api}-{b}.exe");
    let digest = pin(&format!("{route}/{b}/{name}"))?;
    require(
        data.lines().next() == Some(&format!("{digest}  {name}")),
        "probe digest",
    )?;
    require(
        !data.contains("COMPILE_") && !data.contains("PASS d3d"),
        "unexpected result in no-op draw",
    )?;
    require(
        data.lines().any(|s| s == "adapter=8086:0a2e"),
        "Iris identity",
    )?;
    let extra = if api == 11 { " present=0" } else { "" };
    require(
        data.lines()
            .any(|s| s == format!("api=d3d{api} bits={b}{extra}")),
        "draw path",
    )?;
    Ok(data)
}
fn binary(digest: &str) -> bool {
    digest.len() == 64 && digest.bytes().all(|c| c.is_ascii_hexdigit())
}
type Blobs = BTreeMap<String, (u32, String)>;
fn objects(part: &str, api: u32, expected: usize, paired: bool) -> Result<Blobs, String> {
    let mut found = Blobs::new();
    let prefix = format!("bins{api}/");
    let mut traced = 0;
    for obj in part.lines().filter_map(|l| l.strip_prefix("OBJECT ")) {
        let cols: Vec<_> = obj.split_whitespace().collect();
        let [size, sha, path] = cols[..] else {
            return Err("malformed shader record".into());
        };
        let id = path
            .strip_prefix(&prefix)
            .and_then(|s| s.strip_suffix(".bin"))
            .ok_or("shader filename")?;
        let n = size.parse::<u32>().map_err(|_| "size")?;
        require(n > 0 && binary(id) && binary(sha), "shader hashes")?;
        if part
            .lines()
            .any(|s| s.starts_with("Native code for ") && s.contains(&format!("(blake3 {id})")))
        {
            traced += 1;
        }
        require(
            found.insert(id.to_owned(), (n, sha.to_owned())).is_none(),
            "duplicate object",
        )?;
        if paired {
            require(
                part.lines().any(|s| s == format!("EQUAL {path}")),
                "guest byte comparison failed",
            )?;
        }
    }
    require(found.len() == expected, "incomplete set of objects")?;
    let stages = if api == 11 { 3 } else { 0 };
    require(
        traced == stages
            && part
                .lines()
                .filter(|s| s.starts_with("Native code for "))
                .count()
                == stages,
        "assembly to object mismatch",
    )?;
    require(
        part.lines().filter(|s| s.starts_with("EQUAL ")).count()
            == if paired { expected } else { 0 },
        "unexpected byte comparisons",
    )?;
    Ok(found)
}
fn stages(part: &str) -> Result<(), String> {
    for s in [
        "Native code for unnamed vertex shader ",
        "Native code for unnamed fragment shader ",
        "urb MsgDesc:",
        "RT write SIMD8 LastRT",
        "RT write SIMD16 LastRT",
        "VS vec4 shader:",
        "SIMD8 shader:",
        "SIMD16 shader:",
    ] {
        require(part.contains(s), s)?;
    }
    for kind in [
        "urb MsgDesc:",
        "RT write SIMD8 LastRT",
        "RT write SIMD16 LastRT",
    ] {
        require(
            part.lines()
                .any(|s| s.contains(kind) && s.contains(" EOT ")),
            "incomplete shader",
        )?;
    }
    require(
        !part.contains("Unhandled page fault") && part.contains("feature=b000"),
        "device or crash",
    )
}
fn pixel_stop(part: &str) -> Result<(), String> {
    require(
        part.contains("FAIL dither code=00000000")
            && part.contains("frame=1 x=0 y=0")
            && !part.contains("VK_ERROR_DEVICE_LOST")
            && !part.contains("BAD object="),
        "expected first-pixel mismatch from no-op driver",
    )
}

fn stale_word(line: &str) -> bool {
    let Some((word, expected)) = line
        .strip_prefix("BAD object=1 reloc=0 word=")
        .and_then(|s| s.split_once(" expected="))
    else {
        return false;
    };
    match (
        u32::from_str_radix(word, 16),
        u32::from_str_radix(expected, 16),
    ) {
        (Ok(a), Ok(b)) => b != 0 && a ^ b == 4096,
        _ => false,
    }
}

fn import_checks(load: &impl Fn(&str) -> Result<String, String>) -> Result<(), String> {
    let build = load("simword-build.log")?;
    let shared = load("simsame-build.log")?;
    for bytes in [
        include_bytes!("sim_word.cpp").as_slice(),
        include_bytes!("sim_word.patch").as_slice(),
    ] {
        let hash = sha256::hash(bytes);
        for log in [&build, &shared] {
            require(
                log.lines().any(|l| l.starts_with(&hash)) && log.contains("\nREVERSED\n"),
                "imported source/reversal",
            )?;
        }
    }
    for (bits, id) in [(32, USER32), (64, USER64)] {
        require(
            build.contains(&format!(
                "WORD PASS bits={bits} alias=1 unaligned=1 guards=1 rejected=9"
            )) && shared.contains(&format!("{id}  exports/sim{bits}.so")),
            "imported word test or shim",
        )?;
    }
    let padded = load("vmoffsets.log")?.replace('\r', "");
    let (control, reserved) = padded
        .split_once("\nARM padded\n")
        .ok_or("missing padding experiment")?;
    require(
        control.contains("ARM control\n")
            && reserved.contains("SIM PADDING bytes=69632")
            && !padded.contains("SIM RANGE start="),
        "address control",
    )?;
    for arm in [control, reserved] {
        require(
            arm.contains("BAD object=1 reloc=0 word=0 expected=")
                && arm.contains("VK_ERROR_DEVICE_LOST")
                && arm.contains("COMPILE_END stock 32 11 rc=124"),
            "stock failure control",
        )?;
    }
    let log = load("vmimport.log")?.replace('\r', "");
    let arms = profile(&log, "stock", 32, Model::Mapped)?;
    require(
        arms.contains("\nSTEP_DONE\n") && arms.matches("\nARM ").count() == 2,
        "import controls",
    )?;
    let (_, cases) = arms
        .split_once(&format!("{USER32}  /tmp/extra/import.so\nARM imported"))
        .ok_or("imported arm")?;
    let (valid, damaged) = cases
        .split_once(&format!("{USER32}  /tmp/extra/import.so\nARM stale"))
        .ok_or("stale arm")?;
    let good = draw(valid, "stock", 32, 11, 1)?;
    let bad = draw(damaged, "stock", 32, 11, 124)?;
    stages(good)?;
    pixel_stop(good)?;
    require(
        good.contains("IMPORT object=1 relocs=10 cold=0")
            && good.contains("WORDS verified=52 digest=")
            && good.contains("MODEL bos=7 relocs=52 no_reloc=1"),
        "imported relocation check",
    )?;
    require(
        bad.lines().any(stale_word)
            && bad.contains("VK_ERROR_DEVICE_LOST")
            && !bad.contains("FAIL dither"),
        "corrupted word accepted",
    )?;
    Ok(())
}
fn programs(pair: &str, r: &str, bits: u32, rc: u32) -> Result<(Blobs, Blobs), String> {
    configured_programs(pair, r, bits, rc, DEFER)
}
fn configured_programs(
    pair: &str,
    r: &str,
    bits: u32,
    rc: u32,
    defer: &str,
) -> Result<(Blobs, Blobs), String> {
    let compile = draw(pair, r, bits, 11, rc)?;
    stages(compile)?;
    let (vs, fs, n11, n9) = match r {
        "iris77" => (
            "vs.b39c3594656761357238588f130e4ebf",
            "fs.8290fffa6807056dd9a57f8bd2c0eba6",
            6,
            11,
        ),
        _ => (
            "VS_d1121eb48911067df3c22da70e6586f63fea2a7b",
            "FS_1827c02c63e89108d1a90508967f7423eeb5c47c",
            8,
            5,
        ),
    };
    require(
        compile
            .matches(&format!("Native code for unnamed vertex shader {vs} "))
            .count()
            == 1
            && compile
                .matches(&format!("Native code for unnamed fragment shader {fs} "))
                .count()
                == 2,
        "unexpected Project 4 shaders",
    )?;
    let d9 = draw(pair, r, bits, 9, 1)?;
    require(d9.contains(defer), "missing VM D3D9 setting")?;
    require(
        if r == "stock" {
            d9.contains("Failed to create surface")
        } else {
            d9.contains("FAIL D3D9 readback") && d9.contains("VK_ERROR_OUT_OF_HOST_MEMORY")
        },
        "D3D9 simulation stop",
    )?;
    Ok((
        objects(compile, 11, n11, bits == 64)?,
        objects(d9, 9, n9, bits == 64)?,
    ))
}

// The interactive guest shell can prefix a marker with a colored prompt.
// Never normalize the binary records or assembly lines themselves.
fn capture_order(log: &str) -> bool {
    let mut lines = log
        .lines()
        .map(|s| s.rsplit_once("# ").map_or(s, |(_, tail)| tail));
    [
        "KERNEL_OUTPUT_SEPARATE",
        "VM TEST iris77 32",
        "COMPILE_END stock 64 9 rc=1",
        "TEST_SCRIPT_EXIT 0",
        "KERNEL_MESSAGES",
        "END_KERNEL_MESSAGES",
        "STEP_DONE",
    ]
    .iter()
    .all(|marker| lines.any(|line| line == *marker))
}

// This measures allocated filesystem blocks in the x86 VM. It does not
// include resident process pages or predict a GPU's memory charge.
fn wine_blocks(log: &str, bits: u32) -> Result<u64, String> {
    let arch = if bits == 32 { "i386" } else { "x86_64" };
    let record = format!("FOOTPRINT bits={bits}");
    require(
        log.lines().filter(|l| *l == record).count() == 1,
        "Wine footprint label",
    )?;
    let mut lines = log.lines().skip_while(|l| *l != record).skip(1);
    let mut total = 0u64;
    for path in [
        format!("work/prefix{bits}"),
        "opt/wine-devel/bin".into(),
        "opt/wine-devel/share".into(),
        format!("opt/wine-devel/lib/wine/{arch}-unix"),
        format!("opt/wine-devel/lib/wine/{arch}-windows"),
    ] {
        let n = lines
            .next()
            .and_then(|l| l.strip_suffix(&format!("\t/tmp/vol/{path}")))
            .and_then(|s| s.parse::<u64>().ok())
            .filter(|&n| n > 0)
            .ok_or("Wine footprint")?;
        total = total.checked_add(n).ok_or("Wine size overflow")?;
    }
    Ok(total)
}
fn service_peak(log: &str, bits: u32) -> Result<u64, String> {
    const CAP: u64 = 2880 * 1024 * 1024;
    let begin = format!("MEMORY_START bits={bits} max={CAP}\n");
    let end = format!("MEMORY_END bits={bits} rc=0 peak=");
    let (_, section) = log.split_once(&begin).ok_or("memory limit")?;
    let section = section.split("\nMEMORY_START ").next().unwrap();
    let (run, stats) = section.split_once(&end).ok_or("service exit")?;
    require(
        run.contains(&format!("\nFOOTPRINT bits={bits}\n")),
        "missing service workload",
    )?;
    let (row, events) = stats.split_once('\n').ok_or("memory events")?;
    let (peak, current) = row.split_once(" current=").ok_or("memory peak")?;
    let peak = peak.parse::<u64>().map_err(|_| "invalid peak")?;
    let current = current.parse::<u64>().map_err(|_| "invalid usage")?;
    require(peak > 0 && peak < CAP && current <= peak, "memory budget")?;
    for field in ["max", "oom", "oom_kill", "oom_group_kill"] {
        require(
            super::one(events, &format!("{field} "))? == "0",
            "memory event",
        )?;
    }
    Ok(peak)
}

fn dxvk_words(draw: &str) -> bool {
    draw.contains("WORDS verified=14 digest=31032956a43bf3e0")
        && draw.contains("WORDS verified=43 digest=995aaef38e8859d5")
}

// The relocation digest includes the GPU addresses. Check it separately
// from executable shader bytes, which must match the original replay.
fn verify_arena(log: &str, original: &str, timing: bool) -> Result<(), String> {
    require(
        capture_order(log)
            && log.matches("\nARENA_256\n").count() == 1
            && !log.contains("DISPLAY_DIAGNOSTIC")
            && !log.contains("X connection to ")
            && !log.contains("VK_ERROR_DEVICE_LOST")
            && !log.contains("BAD object="),
        "arena VM capture",
    )?;
    let launcher = super::ARENA32
        .lines()
        .find(|l| l.ends_with("  route"))
        .ok_or("route digest")?;
    require(
        log.lines().filter(|l| *l == launcher).count() == 2,
        "arena launchers",
    )?;
    for bits in [32, 64] {
        service_peak(log, bits)?;
        require(
            log.contains(&format!("\nARENA_REFUSED {bits}\n")),
            "inherited arena accepted",
        )?;
        for route in ["stock", "iris77"] {
            let compact = route == "iris77" && bits == 32;
            let setting = if compact { "256" } else { "default" };
            let timing_off = timing && compact;
            let pair = profile(
                log,
                route,
                bits,
                if timing_off {
                    Model::Timing32
                } else {
                    Model::Imported
                },
            )?;
            let base = profile(original, route, bits, Model::Imported)?;
            let changed = format!(
                "VM_ONLY_D3D9_DEFER\n{}  dxvk.conf\n",
                sha256::hash(
                    concat!(
                        include_str!("dxvk-i386.conf"),
                        "d3d9.deferSurfaceCreation = True\n"
                    )
                    .as_bytes()
                )
            );
            require(
                configured_programs(
                    pair,
                    route,
                    bits,
                    1,
                    if timing_off { &changed } else { DEFER },
                )? == programs(base, route, bits, 1)?,
                "arena shader mismatch",
            )?;
            for api in [11, 9] {
                require(
                    log.contains(&format!("\nROUTE {route} {bits} {api} {setting}\n"))
                        && log.contains(&format!("\nXVFB_LIVE {route} {bits} {api}\n")),
                    "arena scope",
                )?;
            }
            let eleven = draw(pair, route, bits, 11, 1)?;
            let nine = draw(pair, route, bits, 9, 1)?;
            for draw in [nine, eleven] {
                require(
                    draw.contains("dxvk.enablePresentTiming = False") == timing_off,
                    "unexpected timing setting",
                )?;
            }
            pixel_stop(eleven)?;
            require(
                eleven.contains("IMPORT object=") && nine.contains("IMPORT object="),
                "arena imports",
            )?;
            if compact {
                require(
                    nine.contains("WORDS verified=14 digest=5475109c143bf3e0")
                        && nine.contains("WORDS verified=43 digest=53ff78338e8859d5")
                        && nine.contains("FAIL D3D9 readback"),
                    "compact i386 relocations",
                )?;
            } else if route == "iris77" {
                require(dxvk_words(nine), "default x64 relocations")?;
            } else {
                require(
                    eleven.contains("WORDS verified=52 digest=ae92111ac8c16bef")
                        && nine.contains("FAIL dev->Present("),
                    "default Sarek relocations",
                )?;
            }
        }
    }
    Ok(())
}

pub fn verify(load: &impl Fn(&str) -> Result<String, String>) -> Result<(), String> {
    let build = load("simmap-build.log")?;
    for bytes in [
        include_bytes!("sim_mapping.cpp").as_slice(),
        include_bytes!("sim_mapping.patch").as_slice(),
    ] {
        require(
            build.lines().any(|s| s.starts_with(&sha256::hash(bytes))),
            "mapping source",
        )?;
    }
    for bits in [32, 64] {
        require(
            build.contains(&format!(
                "SHIM PASS bits={bits} alias=1 independent_unmap=1 high_offset=1 rejected=6"
            )),
            "map regression",
        )?;
    }
    require(build.contains("\nREVERSED\n"), "reversal")?;
    let before = load("vmdraw.log")?.replace('\r', "");
    let after = load("vmmapped.log")?.replace('\r', "");
    let full = load("vmobjects.log")?.replace('\r', "");
    // Keep the failed serial-only capture as a negative control. RCU text
    // interrupts two assembly identifiers, even though all files matched.
    let mixed = load("vmsame.log")?.replace('\r', "");
    let noisy = profile(&mixed, "stock", 32, Model::Imported)?;
    require(
        noisy.contains("rcu: INFO: rcu_preempt detected stalls")
            && programs(noisy, "stock", 32, 1).is_err(),
        "interleaved evidence accepted",
    )?;
    let same = load("vmseparate.log")?.replace('\r', "");
    require(capture_order(&same), "missing separate VM capture")?;
    verify_arena(&load("wine9/vm.log")?.replace('\r', ""), &same, false)?;
    verify_arena(&load("wine10/vm.log")?.replace('\r', ""), &same, true)?;
    let compact = load("wine8/vm.log")?.replace('\r', "");
    require(capture_order(&compact), "missing compact VM capture")?;
    // The first capped run finished the memory check and compiled all objects,
    // but the 32-bit D3D9 client disconnected before the reuse checks.
    let interrupted = load("wine8/cap.log")?.replace('\r', "");
    let interrupted_pair = profile(&interrupted, "iris77", 32, Model::Imported)?;
    let missing = draw(interrupted_pair, "iris77", 32, 9, 1)?;
    require(
        missing.contains("X connection to :22 broken") && !dxvk_words(missing),
        "lost display negative control",
    )?;
    let capped = load("wine8/cap2.log")?.replace('\r', "");
    require(
        capture_order(&capped)
            && capped.matches("\nMEMORY_START ").count() == 2
            && capped.matches("\nMEMORY_END ").count() == 2
            && !capped.contains("DISPLAY_DIAGNOSTIC ")
            && !capped.contains("X connection to "),
        "missing capped replay",
    )?;
    for pin in super::COMPACT.lines().filter(|s| s.ends_with(".tar.gz")) {
        require(
            capped
                .lines()
                .any(|s| s.rsplit_once("# ").map_or(s, |(_, tail)| tail) == pin),
            "capped archive",
        )?;
    }
    for bits in [32, 64] {
        service_peak(&interrupted, bits)?;
        for route in ["stock", "iris77"] {
            for api in [11, 9] {
                let marker = format!("XVFB_LIVE {route} {bits} {api}");
                require(capped.lines().any(|l| l == marker), &marker)?;
            }
        }
        let blocks = wine_blocks(&compact, bits)?;
        let peak = service_peak(&capped, bits)?;
        let tmpfs = wine_blocks(&capped, bits)?;
        require(
            blocks < 700 * 1024 * 1024 && tmpfs < 700 * 1024 * 1024 && tmpfs <= peak,
            "compact Wine footprint",
        )?;
        println!("Wine {bits} runtime plus prefix = {blocks} bytes on VM disk, {tmpfs} on tmpfs. Service peak {peak} bytes.");
    }
    import_checks(load)?;
    let variants = load("vmvariants.log")?.replace('\r', "");
    for mode in ["baseline", "noGPL", "noDB", "cached"] {
        let label = format!("\nMODE {mode}\n");
        let case = variants
            .split_once(&label)
            .ok_or("missing mode")?
            .1
            .split("\nMODE ")
            .next()
            .unwrap();
        require(
            case.contains("debug: Mapped memory region 0xffff - 0x40fffe")
                && case.contains("COMPILE_END iris77 32 11 rc=5"),
            mode,
        )?;
    }
    for log in [&before, &after, &full, &same, &compact, &capped] {
        require(
            log.contains("\nSTEP_DONE\n") && log.matches("\nVM TEST ").count() == 4,
            "partial VM",
        )?;
    }
    for r in ["iris77", "stock"] {
        let mut first = None;
        for bits in [32, 64] {
            let old = profile(&before, r, bits, Model::Original)?;
            let fixed = profile(&after, r, bits, Model::Mapped)?;
            let pair = profile(&full, r, bits, Model::Mapped)?;
            let stock_timeout = r == "stock" && bits == 32;
            let rc = if stock_timeout { 124 } else { 1 };
            if r == "iris77" && bits == 32 {
                require(
                    !draw(old, r, bits, 11, 5)?.contains("Native code for "),
                    "original failure",
                )?;
            } else {
                stages(draw(old, r, bits, 11, rc)?)?;
            }
            let result = draw(fixed, r, bits, 11, rc)?;
            stages(result)?;
            if stock_timeout {
                require(
                    result.contains("VK_ERROR_DEVICE_LOST"),
                    "stock model submission",
                )?;
            } else {
                pixel_stop(result)?;
            }
            let nine = draw(fixed, r, bits, 9, 1)?;
            require(
                if r == "stock" {
                    nine.contains("Failed to create surface")
                } else {
                    nine.contains("FAIL D3D9 readback")
                },
                "unexpected D3D9 outcome",
            )?;
            let group = programs(pair, r, bits, rc)?;
            for log in [&same, &compact, &capped] {
                let final_pair = profile(log, r, bits, Model::Imported)?;
                let current = draw(final_pair, r, bits, 11, 1)?;
                let current9 = draw(final_pair, r, bits, 9, 1)?;
                pixel_stop(current)?;
                require(
                    !final_pair.contains("VK_ERROR_DEVICE_LOST")
                        && !final_pair.contains("BAD object=")
                        && current.contains("IMPORT object=")
                        && current9.contains("IMPORT object="),
                    "missing or rejected import",
                )?;
                if r == "stock" {
                    require(
                        current.contains("WORDS verified=52 digest=ae92111ac8c16bef")
                            && current9.contains("FAIL dev->Present("),
                        "Sarek relocation or Present outcome",
                    )?;
                } else {
                    require(dxvk_words(current9), "DXVK relocation outcome")?;
                }
                require(
                    programs(final_pair, r, bits, 1)? == group,
                    "import fix or compact runtime altered binary output",
                )?;
            }
            if let Some(previous) = &first {
                require(previous == &group, "cross-ABI shader mismatch")?;
            }
            first = Some(group);
        }
        let (eleven, nine) = first.unwrap();
        println!("{r} identical binary pairs across ABIs, D3D11 {} including vertex, SIMD8 and SIMD16, D3D9 {}. Zero verified GPU frames.",eleven.len(),nine.len());
    }
    println!("Imported memory passed relocation checks and rejected a stale word. Xvfb presentation and no-op pixel failures retained.");
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reject_unbounded_or_oom_service() {
        let captured = "MEMORY_START bits=32 max=3019898880\nwork\nFOOTPRINT bits=32\nMEMORY_END bits=32 rc=0 peak=123 current=12\nmax 0\noom 0\noom_kill 0\noom_group_kill 0\n";
        assert_eq!(service_peak(captured, 32).unwrap(), 123);
        for (old, new) in [
            ("max=3019898880", "max=max"),
            ("peak=123", "peak=3019898880"),
            ("oom_kill 0", "oom_kill 1"),
            ("oom 0", "oom 0\noom 1"),
            ("rc=0", "rc=1"),
        ] {
            assert!(service_peak(&captured.replace(old, new), 32).is_err());
        }
    }

    #[test]
    fn guest_markers_preserve_order_and_exit() {
        let ok = "guest# KERNEL_OUTPUT_SEPARATE\nVM TEST iris77 32\nCOMPILE_END stock 64 9 rc=1\nguest# TEST_SCRIPT_EXIT 0\n# KERNEL_MESSAGES\n# END_KERNEL_MESSAGES\nSTEP_DONE\n";
        assert!(capture_order(ok));
        assert!(!capture_order(&ok.replace("EXIT 0", "EXIT 10")));
        assert!(!capture_order(&ok.replace("# KERNEL_MESSAGES\n", "")));
        assert!(!capture_order(&ok.replace(
            "END_KERNEL_MESSAGES\nSTEP_DONE",
            "STEP_DONE\nEND_KERNEL_MESSAGES"
        )));
    }

    #[test]
    fn injected_bit_requires_the_intended_difference() {
        for (word, ok) in [
            ("ffbac000", true),
            ("ffbad000", false),
            ("ffbac001", false),
            ("0", false),
            ("invalid", false),
        ] {
            assert_eq!(
                stale_word(&format!(
                    "BAD object=1 reloc=0 word={word} expected=ffbad000"
                )),
                ok
            );
        }
    }

    #[test]
    fn shader_objects_require_every_matching_file() {
        let mut record = String::new();
        for i in 0..3 {
            let id = format!("{i:064x}");
            let digest = format!("{:064x}", i + 5);
            record.push_str(&format!("Native code for test (blake3 {id})\nOBJECT 112 {digest}  bins11/{id}.bin\nEQUAL bins11/{id}.bin\n"));
        }
        assert!(objects(&record, 11, 3, true).is_ok());
        assert!(objects(&record, 11, 4, true).is_err());
        for (from, to) in [
            ("OBJECT 112", "OBJECT 0"),
            ("EQUAL ", "UNCHECKED "),
            ("blake3 ", "missing "),
            ("bins11/", "bins9/"),
        ] {
            assert!(objects(&record.replacen(from, to, 1), 11, 3, true).is_err());
        }
        assert!(objects(&record.repeat(2), 11, 6, true).is_err());
    }

    #[test]
    fn draw_cannot_hide_profile_changes_or_software_pass() {
        let digest = pin("iris77/32/d11-32.exe").unwrap();
        let marker = format!("\nCOMPILE_START profile=iris77 bits=32 d3d=11\n{digest}  d11-32.exe\napi=d3d11 bits=32 present=0\nadapter=8086:0a2e\nCOMPILE_END iris77 32 11 rc=1\n");
        assert!(draw(&marker, "iris77", 32, 11, 1).is_ok());
        for (from, to) in [
            ("iris77", "stock"),
            ("present=0", "present=1"),
            ("8086", "ffff"),
            ("rc=1", "rc=0"),
            ("rc=1", "rc=10"),
            ("adapter=", "PASS d3d11\nadapter="),
        ] {
            assert!(draw(&marker.replacen(from, to, 1), "iris77", 32, 11, 1).is_err());
        }
    }
}
