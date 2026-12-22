//! Verify the M5 evidence and compare with earlier physical Iris captures.
//! The unchanged level 15 test must remain explicitly unresolved.
use std::{env, fs, path::Path};
#[path = "../iris68/verify.rs"]
#[allow(dead_code)]
mod hardware;

const ID: &str = include_str!("../iris69/tests/sweep-skips.txt");
const TREE: &str = "b24005586e10fa1635f7170a7f966531b36249fc";
const BUSY: &str = "MODEL nonblocking poll busy";
const PAGE: &str = "hasvk page idle bytes=67108864 rc=0";
fn read(dir: &Path, file: &str) -> String {
    let p = dir.join(file);
    fs::read_to_string(&p).unwrap_or_else(|e| panic!("{} {e}", p.display()))
}

fn programs(s: &str) -> Vec<&str> {
    let v: Vec<_> = s
        .split("SIMD8 shader:")
        .skip(1)
        .map(|section| {
            let (body, _) = section
                .split_once(" 1Q EOT };")
                .expect("missing shader end");
            assert!(body.starts_with(" 1015 instructions.") && !body.contains("Native code for"));
            body
        })
        .collect();
    assert_eq!(v.len(), 3);
    v
}

fn queues(s: &str, busy: bool, retry: bool) {
    for mark in ["queue begin", "queue end", "mapped begin", "mapped end"] {
        assert_eq!(s.matches(mark).count(), 1);
    }
    let (pre, tail) = s.split_once("queue begin").unwrap();
    let (queue, tail) = tail.split_once("queue end").unwrap();
    let (between, tail) = tail.split_once("mapped begin").unwrap();
    let (mapped, post) = tail.split_once("mapped end").unwrap();
    assert!(between.trim().is_empty());
    for part in [queue, mapped] {
        assert!(part.contains("MODEL bos=6 relocs=13"));
        assert!(part.contains("MODEL bos=2 relocs=0"));
    }
    assert!(mapped.contains("WORDS verified=13 digest="));
    assert!(!mapped.contains("hasvk page") && !mapped.contains(BUSY));
    assert_eq!(pre.matches(PAGE).count(), if busy { 2 } else { 3 });
    assert_eq!(s.matches(BUSY).count(), if busy { 3 } else { 0 });
    assert_eq!(queue.matches(PAGE).count(), usize::from(!busy || retry));
    assert_eq!(post.matches(PAGE).count(), usize::from(!busy));
    if busy {
        assert!(pre.contains(BUSY) && post.contains(BUSY));
        let (before, after) = queue.split_once(BUSY).unwrap();
        assert!(!before.contains(PAGE));
        assert_eq!(after.contains(PAGE), retry);
    }
    assert!(post.contains("queue idle=1 device idle=1 copy_unverified=2"));
}

fn probe(s: &str, mode: &str, abi: u32, retry: bool) {
    let cpu = if abi == 64 { "x86_64" } else { "i686" };
    assert!(s.contains(&format!(
        "M5 QEMU {cpu} Mesa intel_stub_gpu offline compiler only"
    )));
    assert!(s.contains(&format!(
        "abi={abi} gpu=8086:0a2e maxBufferSize=1073741824 maxStorageBufferRange=1073741824"
    )));
    assert!(s.contains("allocation_limit=2147483648 indexing_extension=0"));
    assert_eq!(s.matches("project4 graphics_pipeline=1 draws=0").count(), 1);
    let n = if mode == "big" {
        1u64 << 30
    } else {
        64u64 << 20
    };
    let expected = usize::from(!matches!(mode, "reject" | "normal"));
    assert_eq!(s.matches("hasvk resident acquire").count(), expected);
    assert_eq!(
        s.matches(&format!("hasvk resident acquire bytes={n}\n"))
            .count(),
        expected
    );
    assert_eq!(s.matches("hasvk resident release").count(), expected);
    assert!(s
        .lines()
        .filter(|l| l.starts_with("hasvk page"))
        .all(|l| l == format!("hasvk page idle bytes={n} rc=0")));
    if mode == "reject" {
        assert!(s.contains("vkAllocateMemory(dev,&ai,nullptr,&mem) returned -1\n"));
        assert!(!s.contains("PASS") && !s.contains("hasvk page"));
        return;
    }
    assert!(!s.contains(" returned -") && !s.contains("check failed"));
    let queued = matches!(mode, "queue" | "busy");
    let maps = if queued { 4 } else { 3 };
    assert!(s.contains(&format!(
        "PASS vulkan bytes={n} maps={maps} words={} dispatch=0\n",
        3 * n / 8
    )));
    if queued {
        queues(s, mode == "busy", retry);
    } else {
        assert_eq!(
            s.matches("hasvk page idle").count(),
            if matches!(mode, "disk" | "big") { 3 } else { 0 }
        );
        assert!(!s.contains(BUSY));
    }
}

fn verify(dir: &Path) {
    let replay = read(dir, "export.log");
    for count in [15, 26] {
        assert!(replay.contains(&format!(
            "IRIS67_REPLAY_PASS 44 integrated and {count} experimental patches forward and reverse"
        )));
    }
    assert!(replay.contains(&format!("verified {TREE}")));
    assert_eq!(read(dir, "tree").trim(), TREE);
    assert_eq!(read(dir, "compiled.sums"), read(dir, "b/compiled.sums"));
    assert_eq!(read(dir, "b/paging.patch"), include_str!("paging.patch"));
    assert_eq!(
        read(dir, "offline-userptr.patch"),
        include_str!("offline-userptr.patch")
    );
    assert!(!read(dir, "b/paging.patch").contains("intel_noop_drm_shim"));
    assert_eq!(
        read(dir, "project/shader.sums"),
        read(dir, "../lab74/a/project26-64/shader.sums")
    );
    assert_eq!(
        read(dir, "pipeline.sums"),
        read(dir, "../lab72/pipeline.sums")
    );
    assert!(read(dir, "cts.sums")
        .starts_with("456c7236b955f5a83cf94dad56bfe27487b66e97038c3b5c6dee6e05b06c46f9  "));
    for arch in ["arm64", "64", "32"] {
        let abi = if arch == "32" { 32 } else { 64 };
        let log = read(dir, &format!("host/pager{arch}.log"));
        assert!(log.contains(&format!(
            "PASS pager abi={abi} stable=1 words=50331648 busy=3 io_retry=3 idle_checks=11"
        )));
        assert!(log.contains("mincore_before=16384 mincore_after=0\n"));
        let wide = read(dir, &format!("host/wide{arch}.log"));
        for n in [16u64 << 30, 4u64 << 30] {
            let line = if abi == 32 {
                format!("PASS address_width abi=32 rejected={n}")
            } else {
                format!(
                    "PASS wide abi=64 length={n} last={} sample_bytes={} stable=1",
                    n - 8,
                    n / 2048
                )
            };
            assert!(wide.lines().any(|l| l == line));
        }
        println!("{arch} Linux memory, eviction, retry and host address width verified");
    }
    for abi in [64, 32] {
        let suffix = if abi == 64 { "" } else { "-32" };
        assert!(read(dir, &format!("b/build{abi}.log")).is_empty());
        probe(
            &read(dir, &format!("a/busy{suffix}.log")),
            "busy",
            abi,
            false,
        );
        for mode in ["normal", "memfd", "reject", "disk", "big", "queue", "busy"] {
            probe(
                &read(dir, &format!("b/{mode}{suffix}.log")),
                mode,
                abi,
                true,
            );
        }
        let negative = read(dir, &format!("b/negative{suffix}.log"));
        assert!(negative.contains("queue end\ncheck failed on line "));
        assert!(!negative.contains("PASS copy") && !negative.contains("PASS vulkan"));
        let new = read(dir, &format!("b/sim30-{abi}/compiler.txt"));
        let old = read(dir, &format!("../lab74/a/compiler-{abi}/run.log"));
        assert_eq!(programs(&new), programs(&old));
        let compiled = read(dir, &format!("b/sim30-{abi}/compile.log"));
        assert!(compiled.contains(&format!("abi={abi} gpu=8086:0a2e")));
        assert_eq!(compiled.matches("pipeline_created=").count(), 3);
        for level in 13..=15 {
            assert!(compiled.contains(&format!(
                "/{level}.spv words=502 pipeline_created=1 dispatch=0"
            )));
        }
        println!("{abi} offline HasVK mapping, queue retry, Project 4 pipeline and three complete SIMD8 programs verified");
    }
    let reference = read(dir, "reference/transfer.log");
    assert!(reference.starts_with("CPU reference device=llvmpipe "));
    assert!(reference.ends_with(
        "PASS CPU host import transfers=3 fence_checks=3 retirements=6 words=50331648\n"
    ));
    assert_eq!(
        read(dir, "reference/transfer.cpp"),
        include_str!("transfer.cpp")
    );
    assert_eq!(read(dir, "probes/memory.cpp"), include_str!("memory.cpp"));
    assert_eq!(read(dir, "host/pager.cpp"), include_str!("pager.cpp"));
    assert_eq!(read(dir, "host/wide.cpp"), include_str!("wide.cpp"));
    println!("CPU Vulkan reference completed three transfers with six page-outs");
    let stop = read(dir, "../lab74/a/target-64/run.log");
    assert!(
        stop.contains(ID.trim()) && stop.contains("iris72 buffer bytes=17179869184 usage=32 rc=-2")
    );
    assert!(stop.contains("ResourceError") && stop.contains("VK_ERROR_OUT_OF_DEVICE_MEMORY"));
    assert!(!stop.contains("iris72 dispatch"));
    println!("Offline checks complete. Previous original level 15 stopped at vkCreateBuffer.");
}

fn physical_copy(s: &str, abi: u32) -> Result<(), String> {
    let driver = format!("lab75/b/graphics/lib{abi}/libcommand_hasvk27.so");
    hardware::verify(
        s,
        &driver,
        &[
            format!("abi={abi} gpu=8086:0a2e"),
            "PASS copy bytes=33554432 transfers=2 words=50331648 reload=1".to_owned(),
            "PASS vulkan bytes=67108864 maps=5 words=25165824 dispatch=0".to_owned(),
            PAGE.to_owned(),
        ],
    )?;
    if [
        "MODEL ",
        "QEMU",
        "copy_unverified",
        "CPU reference",
        "check failed",
    ]
    .iter()
    .any(|v| s.contains(v))
        || s.matches("hasvk resident acquire bytes=67108864").count() != 1
        || s.lines().filter(|line| *line == PAGE).count() != 6
        || s.matches("hasvk resident release").count() != 1
        || s.lines()
            .any(|l| l.starts_with("hasvk page idle") && l != PAGE)
    {
        return Err("incorrect driver route, allocation or writeback".into());
    }
    let (_, tail) = s.split_once("queue begin\n").ok_or("missing queue")?;
    let (idle, tail) = tail.split_once("queue end\n").ok_or("missing queue end")?;
    let (_, tail) = tail.split_once("mapped begin\n").ok_or("missing map")?;
    let (mapped, tail) = tail.split_once("mapped end\n").ok_or("missing unmap")?;
    if idle.matches(PAGE).count() != 1 || mapped.contains(PAGE) || tail.matches(PAGE).count() != 2 {
        return Err("incorrect retirement around mapped access".into());
    }
    Ok(())
}
fn main() {
    let mut args = env::args_os().skip(1);
    let dir = args.next().expect("usage: check LAB75 [--copies]");
    let dir = Path::new(&dir);
    verify(dir);
    if let Some(option) = args.next() {
        assert!(option == "--copies" && args.next().is_none());
        for abi in [64, 32] {
            let root = dir.join(format!("b/copy-{abi}"));
            assert_eq!(read(&root, "exit.status").trim(), "0");
            physical_copy(&read(&root, "run.log"), abi).expect("unverified physical transfer");
        }
        println!("Both Iris75 physical transfer checks passed. Level 15 is a separate gate.");
    } else {
        println!("No Iris75 hardware pass claimed.");
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn refuse_simulation() {
        assert!(physical_copy("MODEL bos=6\nPASS copy", 64).is_err());
        assert!(physical_copy("PASS CPU host import", 32).is_err());
    }
    #[test]
    #[should_panic]
    fn truncated_program() {
        programs(&"SIMD8 shader: 1015 instructions. EOT".repeat(3));
    }
    #[test]
    #[should_panic]
    fn missing_third_shader() {
        programs(&"SIMD8 shader: 1015 instructions. 1Q EOT };".repeat(2));
    }
    const TRACE: &str = "MODEL nonblocking poll busy
hasvk page idle bytes=67108864 rc=0
hasvk page idle bytes=67108864 rc=0
queue begin
MODEL bos=6 relocs=13
MODEL bos=2 relocs=0
MODEL nonblocking poll busy
hasvk page idle bytes=67108864 rc=0
queue end
mapped begin
WORDS verified=13 digest=test
MODEL bos=6 relocs=13
MODEL bos=2 relocs=0
mapped end
MODEL nonblocking poll busy
queue idle=1 device idle=1 copy_unverified=2";
    #[test]
    fn retry() {
        queues(TRACE, true, true);
    }
    #[test]
    #[should_panic]
    fn no_retry() {
        queues(
            &TRACE.replace(&format!("{PAGE}\nqueue end"), "queue end"),
            true,
            true,
        );
    }
    #[test]
    #[should_panic]
    fn early_retirement() {
        queues(
            &TRACE.replace("mapped begin", &format!("mapped begin\n{PAGE}")),
            true,
            true,
        );
    }
    #[test]
    #[should_panic]
    fn poll_after_eviction() {
        queues(
            &TRACE.replace(
                &format!("{BUSY}\n{PAGE}\nqueue end"),
                &format!("{PAGE}\n{BUSY}\nqueue end"),
            ),
            true,
            true,
        );
    }
}
