// SPDX-License-Identifier: MIT
//! Verify the first recorded batch and the separate, untraced DRM model runs.
//! These checks cannot certify any output pixels.
use std::{env, fs, path::Path};

const SUBMIT: &str = "MODEL bos=6 relocs=2576 no_reloc=0";
const DRAW: &str = "3DPRIMITIVE";
const VERTEX: &str = "3DSTATE_VERTEX_BUFFERS";
const ELEMENTS: &str = "3DSTATE_VERTEX_ELEMENTS";
const SHADER: &str = "3DSTATE_PS";
const BIND: &str = "3DSTATE_BINDING_TABLE_POINTERS_PS";

fn check_batch(trace: &str, reuse: bool) -> Option<usize> {
    let mut lines = trace.lines();
    if lines.next_back()? != SUBMIT {
        return None;
    }
    let mut packets =
        lines.filter(|s| matches!(*s, DRAW | VERTEX | ELEMENTS | SHADER | BIND | SUBMIT));
    let mut programs = 0;
    for i in 0..512 {
        if packets.next()? != VERTEX {
            return None;
        }
        // mixed.cpp changes alignment or format at indices 5–7 of each group.
        // The first aligned fill after those must also reestablish state.
        if !reuse || i == 0 || (5..=8).contains(&(i % 16)) {
            if packets.next()? != ELEMENTS || packets.next()? != SHADER {
                return None;
            }
            programs += 1;
        }
        if packets.next()? != BIND || packets.next()? != DRAW {
            return None;
        }
    }
    packets.next().is_none().then_some(programs)
}

fn model(log: &str, reuse: bool) -> bool {
    let digest = if reuse {
        "7d5d1567f2c78059"
    } else {
        "08e69643bf30e959"
    };
    let mut lines = log.lines().skip_while(|s| !s.starts_with("MODEL "));
    if lines.next() != Some("MODEL bos=1 relocs=0 no_reloc=1") || lines.next() != Some(SUBMIT) {
        return false;
    }
    let expected = format!("WORDS verified=2576 digest={digest}");
    for i in 0..24 {
        if i != 0
            && (lines.next() != Some(expected.as_str())
                || lines.next() != Some("MODEL bos=6 relocs=2576 no_reloc=1"))
        {
            return false;
        }
        if lines.next() != Some("MODEL bos=2 relocs=0 no_reloc=1")
            || lines.next() != Some("model signal handle=1")
        {
            return false;
        }
    }
    // No GPU runs in this model. A claimed readback pass here is an error.
    lines.next() == Some("fill_words=1048576 mismatches=243520") && lines.next().is_none()
}

fn main() {
    let dir = env::args_os().nth(1).expect("offline receipt directory");
    let read = |name: &str| fs::read_to_string(Path::new(&dir).join(name)).unwrap();
    for bits in [32, 64] {
        let baseline = read(&format!("plain-base-{bits}-0.log"));
        assert_eq!(read(&format!("plain-base-{bits}-0.exit")).trim(), "16");
        for switch in [0, 1] {
            let key = format!("fill-{bits}-{switch}");
            let trace = read(&format!("{key}.trace"));
            assert_eq!(trace, read(&format!("fill-32-{switch}.trace")));
            let programs =
                check_batch(&trace, switch == 1).expect("unexpected draw or state sequence");
            let log = read(&format!("plain-{key}.log"));
            assert_eq!(read(&format!("plain-{key}.exit")).trim(), "16");
            assert!(model(&log, switch == 1));
            if switch == 0 {
                assert_eq!(log, baseline);
            }
            println!("{key} draws=512 state_emissions={programs} model_submits=24 GPU_readback=unavailable");
        }
    }
}

#[test]
fn reject_unsafe_skips() {
    let mut trace = String::new();
    for i in 0..512 {
        trace.push_str("3DSTATE_VERTEX_BUFFERS\n");
        if i == 0 || matches!(i % 16, 5 | 6 | 7 | 8) {
            trace.push_str("3DSTATE_VERTEX_ELEMENTS\n3DSTATE_PS\n");
        }
        trace.push_str("3DSTATE_BINDING_TABLE_POINTERS_PS\n3DPRIMITIVE\n");
    }
    trace.push_str(SUBMIT);
    assert_eq!(check_batch(&trace, true), Some(129));
    assert_eq!(check_batch(&trace, false), None);
    for token in [VERTEX, ELEMENTS, SHADER, BIND, DRAW, SUBMIT] {
        assert_eq!(check_batch(&trace.replacen(token, "", 1), true), None);
        assert_eq!(
            check_batch(
                &trace.replacen(token, &format!("{token}\n{token}"), 1),
                true
            ),
            None
        );
    }
}
