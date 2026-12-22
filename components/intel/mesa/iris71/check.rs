//! Classify the original CTS records. A reproduced failure stays a failure.
#[path = "../iris67/cases.rs"]
#[allow(dead_code)]
mod cases;
#[path = "../iris68/verify.rs"]
#[allow(dead_code)]
mod hardware;
use std::{env, fs, path::Path};

const CASE: &str = include_str!("../iris69/tests/sweep-skips.txt");
const BINARIES64: &str = "2c31af8442b5ccfe35c9ee9f977bfcb864eab8db2aeeff000dc4e8c870de4d9e  deqp-vk\na27a5397d2158ba9204e1553a74f4ef43f589085cb853e97d72d486a7b5f3cd4  libcommand_hasvk27.so\n";
const BINARIES32: &str = "d7f3339d0393f3bd3ada28c32f9a07f6d9bff9529618ab0c4b57ccc1d0faacc9  deqp-vk\nf63de466d44bb4fffe5bab7375d4e8ace003d72b87c8949fd1b7bc5094e07e65  libcommand_hasvk27.so\n";

fn read(root: &Path, name: &str) -> Result<String, String> {
    let path = root.join(name);
    fs::read_to_string(&path).map_err(|e| format!("{}: {e}", path.display()))
}

fn status(qpa: &str, list: &str, required: &str) -> Result<(), String> {
    let records = cases::verify(list, qpa)?;
    if records.is_empty() || records.values().any(|code| code != required)
        || !qpa.contains("#sessionInfo releaseName vulkan-cts-1.4.7.1-0-g0d18b347943e5e843529a05c95220e27fe30c538\n")
        || !qpa.contains("#sessionInfo deviceID 0xa2e\n")
        || !qpa.contains("#sessionInfo vendorID 0x8086\n")
        || !qpa.trim_end().ends_with("#endSession")
        || qpa.contains("Bounded replay")
    {
        return Err(format!("unexpected CTS result or device for {}", list.trim()));
    }
    Ok(())
}

fn verify_run(root: &Path, group: &str, id: &str, expected: &str) -> Result<(), String> {
    let dir = root.join(group);
    let error = expected == "ResourceError";
    let exit = if error { "1" } else { "0" };
    let log = read(&dir, "run.log")?;
    let process = format!("exit={exit} timed_stop=0 killed=0");
    let (bits, binaries) = if group.ends_with("-32") {
        (32, BINARIES32)
    } else {
        (64, BINARIES64)
    };
    if read(&dir, "bin.sums")? != binaries
        || read(&dir, "exit.status")?.trim() != exit
        || !log.contains(&format!(
            "/lab69/z/graphics/lib{bits}/libcommand_hasvk27.so loaded=1 lvp=0 gl=0"
        ))
        || !log.contains(&process)
        || !log.contains("thermal_stop=0")
    {
        return Err(format!("invalid driver or process in {group}"));
    }
    let qpa = read(&dir, "results.qpa")?;
    status(&qpa, id, expected)?;
    let ray_count = if id.contains("level_14") {
        268435456
    } else {
        1073741824
    };
    match expected {
        "NotSupported" if !qpa.contains("Requires a higher supported 4 state subdivision level") =>
            return Err("unexpected skip reason".into()),
        "ResourceError" if !qpa.contains("vk.createBuffer(device, pCreateInfo, pAllocator, &amp;object): VK_ERROR_OUT_OF_DEVICE_MEMORY")
            || !qpa.contains("OpRayQueryInitializeKHR")
            || !qpa.contains(&format!("while (index &lt; {ray_count})"))
            || !qpa.contains("ArrayStride 16") =>
            return Err("missing original shader or buffer rejection".into()),
        "Pass" => {
            hardware::verify(&log,&format!("lab69/z/graphics/lib{bits}/libcommand_hasvk27.so"), &["Test run totals:".into()])?;
            if qpa.matches("while (index &lt; 67108864)").count() != id.lines().count() {
                return Err("missing full level-13 loop".into());
            }
        }
        _ => {}
    }
    println!("{group} {expected}");
    Ok(())
}

fn verify_limits(root: &Path, bits: u32) -> Result<(), String> {
    let host = read(root, &format!("host{bits}.log"))?;
    let (o, m, reserve) = if bits == 32 {
        (0, 0, "length_error")
    } else {
        (16u64 << 30, 4u64 << 30, "representable_untested")
    };
    if !host.starts_with(&format!(
        "bits={bits} rays=1073741824 host_payload=25769803776 buffer_payload=21474836480\n"
    )) || !host.contains(&format!("origins size_expression={o} "))
        || !host.contains(&format!("modes size_expression={m} "))
        || host.matches(&format!("reserve={reserve}\n")).count() != 2
    {
        return Err(format!("unexpected ABI probe {bits}"));
    }
    for (group, level) in [("regular", 12), ("extended", 15)] {
        let dir = root.join(format!("{group}-{bits}"));
        let log = read(&dir, "run.log")?;
        if read(&dir,"exit.status")?.trim() != "0" || !log.starts_with(&host)
            || !read(&dir,"loader.log")?.contains("libcommand_hasvk27.so")
            || !log.contains(&format!("GPU=Intel(R) Iris(R) Graphics 5100 (HSW GT3) map4={level} maxBufferSize=1073741824 maxStorageBufferRange=1073741824 maxMemoryAllocationSize=2147483648\n"))
            || !log.contains("indexing_extension=0 shader64BitIndexing=0\n")
            || !log.contains("heap=0 bytes=1610612736\n") {
            return Err(format!("physical limits differ in {group}-{bits}"));
        }
    }
    println!("{bits}-bit host results match on M5 guest and Command OS");
    Ok(())
}

fn main() -> Result<(), String> {
    let path = env::args_os().nth(1).ok_or("usage: check LAB71")?;
    let root = Path::new(&path);
    let boundary = CASE.replace(".level_15", ".level_13");
    let over = CASE.replace(".level_15", ".level_14");
    let controls = [21, 16, 0]
        .map(|flags| reference::Case { flags, level: 13 }.id() + "\n")
        .concat();
    if read(root, "target.txt")? != CASE
        || read(root, "boundary.txt")? != boundary
        || read(root, "over.txt")? != over
        || read(root, "controls.txt")? != controls
    {
        return Err("wrong target".into());
    }
    verify_run(root, "standard-64", CASE, "NotSupported")?;
    verify_run(root, "raised-64", CASE, "ResourceError")?;
    verify_run(root, "larger-64", CASE, "ResourceError")?;
    verify_run(root, "over-64", &over, "ResourceError")?;
    for bits in [32, 64] {
        verify_limits(root, bits)?;
        verify_run(root, &format!("boundary-{bits}"), &boundary, "Pass")?;
        verify_run(root, &format!("controls-{bits}"), &controls, "Pass")?;
        let project = root.join(format!("project-{bits}"));
        if read(&project, "exit.status")?.trim() != "0" {
            return Err("project process failed".into());
        }
        hardware::verify(
            &read(&project, "run.log")?,
            &format!("lab69/z/graphics/lib{bits}/libcommand_hasvk27.so"),
            &[
                "PASS 200 frames, 13107200 pixels, 13107200 fill words,".into(),
                "hash a3c2b1aa51212b25".into(),
            ],
        )?;
    }
    println!("Both Project 4 checks passed. Level 15 remains unresolved.");
    Ok(())
}

#[allow(dead_code)]
#[path = "../iris70/reference.rs"]
mod reference;

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn never_convert_a_resource_error_to_a_pass() {
        let qpa = format!("#sessionInfo releaseName vulkan-cts-1.4.7.1-0-g0d18b347943e5e843529a05c95220e27fe30c538\n#sessionInfo deviceID 0xa2e\n#sessionInfo vendorID 0x8086\n#beginTestCaseResult {CASE}<Result StatusCode=\"ResourceError\">error</Result>\n#endTestCaseResult\n#endSession\n");
        assert!(status(&qpa, CASE, "ResourceError").is_ok());
        assert!(status(&qpa, CASE, "Pass").is_err());
        assert!(status(&qpa, CASE, "NotSupported").is_err());
        assert!(status(&qpa.replace("#endSession", ""), CASE, "ResourceError").is_err());
        assert!(status(&format!("Bounded replay\n{qpa}"), CASE, "ResourceError").is_err());
    }
}
