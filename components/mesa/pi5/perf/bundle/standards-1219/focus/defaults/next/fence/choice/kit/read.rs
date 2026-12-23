// SPDX-License-Identifier: MIT
// Read the two separate, raw diagnostic stderr files. The outer supervisor
// must independently verify driver selection, GPU activity and clean exit.
use std::{env, fs, process::ExitCode};

fn check(input: &str, candidate: bool) -> Option<u32> {
    let arm = if candidate { "candidate" } else { "control" };
    let mut events = input.lines().filter(|line| line.contains("STUDIO_FENCE"));
    let workers = events
        .next()?
        .strip_prefix(&format!("STUDIO_FENCE_BEGIN arm={arm} workers="))?;
    let count = workers.parse::<u32>().ok()?;
    if count < 2 || count.to_string() != workers {
        return None;
    }
    let result = events.next()?;
    if events.next().is_some() {
        return None;
    }
    let q = u32::from(candidate);
    let g = 1 - q;
    for waits in 0..=7 {
        if result == format!("STUDIO_FENCE_PASS arm={arm} index={g} preflight=2 queries={q} ready={q} reuse_waits=1 vk_reuse_waits=0 vk_waits={waits} allocations={} growths={g} transfers=3 submits=8 resets=8 drain=2 bytes=122880", 2 + g) {
            return Some(count);
        }
    }
    None
}

fn main() -> ExitCode {
    let args: Vec<_> = env::args_os().skip(1).collect();
    if let [a, b] = &args[..] {
        if let (Ok(first), Ok(second)) = (fs::read_to_string(a), fs::read_to_string(b)) {
            if let Some(count) = check(&first, false) {
                if check(&second, true) == Some(count) {
                    println!("UPLOAD_PAIR workers={count} bytes_each=122880 growths=1->0 reuse_waits_each=1");
                    return ExitCode::SUCCESS;
                }
            }
        }
    }
    eprintln!("Expected separate control and candidate stderr with matching worker counts");
    ExitCode::FAILURE
}

#[test]
fn test_arms() {
    for (candidate, input) in [
        (false, "STUDIO_FENCE_BEGIN arm=control workers=4\nSTUDIO_FENCE_PASS arm=control index=1 preflight=2 queries=0 ready=0 reuse_waits=1 vk_reuse_waits=0 vk_waits=5 allocations=3 growths=1 transfers=3 submits=8 resets=8 drain=2 bytes=122880\n"),
        (true, "STUDIO_FENCE_BEGIN arm=candidate workers=4\nSTUDIO_FENCE_PASS arm=candidate index=0 preflight=2 queries=1 ready=1 reuse_waits=1 vk_reuse_waits=0 vk_waits=0 allocations=2 growths=0 transfers=3 submits=8 resets=8 drain=2 bytes=122880\n")
    ] {
        assert_eq!(check(input, candidate), Some(4));
        assert_eq!(check(input, !candidate), None);
        assert_eq!(check(&input.repeat(2), candidate), None);
        assert_eq!(check(&format!("{input}STUDIO_FENCE_FAIL reason=unexpected"), candidate), None);
        for (offset, byte) in input.bytes().enumerate() {
            if byte.is_ascii_digit() {
                let mut bad = input.to_owned();
                bad.replace_range(offset..offset+1, "9");
                if bad.contains("workers=9") {continue;}
                assert_eq!(check(&bad, candidate), None);
            }
        }
    }
}
