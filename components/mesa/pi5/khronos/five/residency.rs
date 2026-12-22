// SPDX-License-Identifier: MIT
// Verify the no-device submission trace independently of the recorded object numbers.
use std::{collections::BTreeSet, env, fs};

const DEVICE: &str = "DEVICE name=V3D 7.1.10.2 vendor=14e4 api=1.4.370 driver=109457507";

fn id(text: &str) -> Option<u32> {
    let n = text.parse::<u32>().ok()?;
    (n != 0 && n.to_string() == text).then_some(n)
}

fn verify(text: &str) -> Option<[u32; 4]> {
    let mut lines = text.strip_suffix('\n')?.split('\n');
    if lines.next()? != DEVICE {
        return None;
    }
    let mut required = Vec::new();
    let mut allocated = BTreeSet::new();
    let mut phase = 0;
    let mut inside = false;
    let mut jobs = 0;
    let labels = ["buffer", "buffer", "buffer", "pool", "set"];
    while let Some(line) = lines.next() {
        if let Some(raw) = line.strip_prefix("BO ") {
            let bo = id(raw)?;
            if !allocated.insert(bo) {
                return None;
            }
            if inside {
                required.push(bo)
            }
        } else if let Some(label) = line.strip_prefix("OPEN ") {
            if inside || label != *labels.get(phase)? {
                return None;
            }
            inside = true;
        } else if let Some(label) = line.strip_prefix("CLOSE ") {
            if !inside || label.strip_suffix(" 0")? != *labels.get(phase)? {
                return None;
            }
            phase += 1;
            if phase <= 3 && required.len() != phase {
                return None;
            }
            inside = false;
        } else if let Some(row) = line.strip_prefix("CSD 1,1,1,16 ") {
            if phase != 5 || required.len() != 4 {
                return None;
            }
            let mut seen = BTreeSet::new();
            for field in row.split(' ') {
                let bo = id(field)?;
                if !seen.insert(bo) || !allocated.contains(&bo) {
                    return None;
                }
            }
            if seen.len() != 6 || !required.iter().all(|b| seen.contains(b)) {
                return None;
            }
            jobs += 1;
        } else if line == "SHIM_RECORD_ONLY" && jobs == 160 && lines.next().is_none() {
            return required.try_into().ok();
        } else {
            return None;
        }
    }
    None
}

fn main() {
    let text = fs::read_to_string(env::args_os().nth(1).unwrap()).unwrap();
    let handles = verify(&text).expect("unexpected trace");
    println!(
        "RESIDENT jobs=160 buffers={:?} table={}",
        &handles[..3],
        handles[3]
    );
}

#[test]
fn mutations() {
    let mut t = format!("{DEVICE}\nBO 5\nBO 6\nBO 7\n");
    for (i, kind) in ["buffer", "buffer", "buffer", "pool"].iter().enumerate() {
        t += &format!("OPEN {kind}\nBO {}\nCLOSE {kind} 0\n", i + 1);
    }
    t += "OPEN set\nCLOSE set 0\n";
    let job = "CSD 1,1,1,16 1 2 3 4 5 6\n";
    t += &job.repeat(160);
    t += "SHIM_RECORD_ONLY\n";
    assert_eq!(verify(&t), Some([1, 2, 3, 4]));
    for handle in 1..=4 {
        let bad = job.replace(&format!(" {handle} "), " 7 ");
        for position in 0..160 {
            let mut changed = t.clone();
            let start = t.find(job).unwrap() + position * job.len();
            changed.replace_range(start..start + job.len(), &bad);
            assert!(verify(&changed).is_none());
        }
    }
    for bad in [
        "",
        "CSD 1,1,1,16 1 2 3 4 4 6\n",
        "CSD 1,1,1,16 1 2 3 4 5 8\n",
        "CSD 1,1,1,32 1 2 3 4 5 6\n",
    ] {
        assert!(verify(&t.replacen(job, bad, 1)).is_none());
    }
    assert!(verify(&t.replace("CLOSE pool 0", "CLOSE pool 1")).is_none());
}
