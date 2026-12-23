// SPDX-License-Identifier: MIT
//! Compare the first complete mixed-fill batch against the pinned Iris86 trace.
use std::{env, fs, path::Path};

const DRAW: &str = "3DPRIMITIVE";
const BASE: &str = "STATE_BASE_ADDRESS";
const SUBMIT: &str = "MODEL bos=6 relocs=2576 no_reloc=0";
const ZERO: [&str; 4] = [
    "3DSTATE_BINDING_TABLE_POINTERS_VS",
    "3DSTATE_BINDING_TABLE_POINTERS_HS",
    "3DSTATE_BINDING_TABLE_POINTERS_DS",
    "3DSTATE_BINDING_TABLE_POINTERS_GS",
];
const PS: &str = "3DSTATE_BINDING_TABLE_POINTERS_PS";

fn verify(reference: &str, observed: &str) -> Result<usize, String> {
    let mut next = observed.lines().peekable();
    let (mut draws, mut removed, mut resets, mut destinations) = (0, 0, 0, 0);
    let (mut reset, mut pipeline) = (false, false);
    for packet in reference.lines() {
        if next.peek() == Some(&BASE) {
            if reset || draws != 128 * resets {
                return Err(format!("unexpected base change at {draws}"));
            }
            next.next();
            reset = true;
            resets += 1;
        }
        if packet == "3DSTATE_PS" {
            pipeline = true;
        }
        if ZERO.contains(&packet) && !pipeline && !reset {
            removed += 1;
            continue;
        }
        if next.next() != Some(packet) {
            return Err(format!("expected {packet} at draw {draws}"));
        }
        if packet == PS {
            destinations += 1;
        }
        if packet == DRAW {
            if reset != (draws % 128 == 0) || destinations != draws + 1 {
                return Err(format!("invalid draw {draws}"));
            }
            draws += 1;
            reset = false;
            pipeline = false;
        }
    }
    if reference.lines().last() != Some(SUBMIT)
        || next.next().is_some()
        || (draws, resets, removed, destinations) != (512, 4, 1520, 512)
    {
        return Err("incomplete batch".into());
    }
    Ok(removed)
}
fn main() {
    let dir = env::args_os().nth(1).expect("lab87 directory");
    let read = |path: &str| fs::read_to_string(Path::new(&dir).join(path)).unwrap();
    for abi in [32, 64] {
        let reference = read(&format!("../lab86/offline/fill-{abi}-1.trace"));
        assert_eq!(
            reference,
            read(&format!("offline/batch-compact-{abi}-1-0.trace"))
        );
        let trace = read(&format!("offline/address-compact-{abi}-1-1.trace"));
        let compact = read(&format!("offline/batch-compact-{abi}-1-1.trace"));
        assert!(trace.lines().filter(|s| *s != BASE).eq(compact.lines()));
        let count = verify(&reference, &trace).unwrap();
        for remove in ZERO
            .into_iter()
            .chain([PS, DRAW, BASE, "3DSTATE_VERTEX_BUFFERS"])
        {
            let bad = trace.replacen(&format!("{remove}\n"), "", 1);
            assert!(verify(&reference, &bad).is_err());
        }
        for reuse in [0, 1] {
            let control = read(&format!("../lab86/offline/plain-fill-{abi}-{reuse}.log"));
            for enabled in [0, 1] {
                let prefix = format!("offline/plain-compact-{abi}-{reuse}-{enabled}");
                assert_eq!(read(&format!("{prefix}.exit")).trim(), "16");
                assert_eq!(read(&format!("{prefix}.log")), control);
            }
        }
        println!("ABI {abi} draws=512 destinations=512 base_updates=4 skipped_empty_packets={count} GPU_readback=unavailable");
    }
}
