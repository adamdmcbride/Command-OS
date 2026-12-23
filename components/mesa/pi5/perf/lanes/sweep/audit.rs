// SPDX-License-Identifier: MIT
// Offline compiler and dispatch audit. No GPU timing derived from these traces.
use std::{env, fs, process::Command};
fn main() {
    let path = env::args().nth(1).unwrap();
    env::set_current_dir(path).unwrap();
    let mut report=String::from("suite,mode,scalar_updates_per_iteration,iterations,paired_instructions,backward_span_words,inst_min,inst_max\n");
    for (suite, folder) in ["t1.root", "t2.long", "t3.pairedrun"].iter().enumerate() {
        for mode in 0..6 {
            let work = if suite == 2 { 8192 } else { 1024 };
            let block = match suite {
                0 => 64,
                1 => 8 << mode,
                _ => [64, 64, 128, 256, 512, 32][mode],
            };
            let components = match suite {
                0 => [1, 1, 1, 1, 2, 4][mode],
                1 => 1,
                _ => 4,
            };
            let asm = fs::read_to_string(format!("b{}.out/{mode}.asm", suite + 1)).unwrap();
            assert_eq!(asm.matches("OpLoopMerge").count(), 1);
            assert!(asm.contains("SpecId 0\n") && asm.contains("BuiltIn WorkgroupSize"));
            let mut protected = 0;
            for line in asm
                .lines()
                .filter(|l| l.contains("OpFMul ") || l.contains("OpVectorTimesScalar "))
            {
                let id = line.split_whitespace().next().unwrap();
                assert!(asm.contains(&format!("OpDecorate {id} NoContraction\n")));
                protected += components;
            }
            assert_eq!(protected, block);
            let limit = format!("%int_{}", work / block);
            assert!(asm
                .lines()
                .any(|l| l.contains("OpSLessThan ") && l.ends_with(&limit)));
            let mut cfg = String::new();
            let meta = "SUBMIT groups=1,1,1 cfg3=00000101 wg=1 per_sg=1 batches=1 cfg4=1 flags=1\n";
            for i in 0..80 {
                let w = [16, 32, 48, 64, 96, 128, 192, 256]
                    [([0, 1, 7, 2, 6, 3, 5, 4][i % 8] + i / 8 + 6) % 8];
                let packed = ((w - 1) << 12) | (w & 255);
                if i < 8 {
                    cfg += meta;
                }
                cfg+=&format!("SUBMIT groups={},1,1 cfg3={packed:08x} wg={} per_sg=16 batches={w} cfg4=3072 flags={}\n",49152/w,w&255,if suite==2{0}else{1});
                if i < 8 {
                    cfg += meta;
                }
            }
            for pass in ["a", "b"] {
                assert_eq!(
                    fs::read_to_string(format!("{folder}/{mode}.{pass}.cfg")).unwrap(),
                    cfg
                );
            }
            let stats = fs::read_to_string(format!("{folder}/{mode}.a.stats")).unwrap();
            assert_eq!(
                stats,
                fs::read_to_string(format!("{folder}/{mode}.b.stats")).unwrap()
            );
            let raw = Command::new("gzip")
                .args(["-cd", &format!("{folder}/{mode}.gz")])
                .output()
                .unwrap();
            assert!(raw.status.success());
            let decoded = String::from_utf8(raw.stdout).unwrap();
            let mut samples = Vec::new();
            let mut shape = None;
            for prog in decoded.split("MESA_SHADER_COMPUTE prog ").skip(1) {
                let Some((_, body)) = prog.split_once(" QPU:\n") else {
                    continue;
                };
                let Some((instructions, info)) = body.split_once("MESA: info: SHADER-DB-") else {
                    continue;
                };
                let id = info.split_whitespace().next().unwrap();
                if id.len() != 64 || !id.bytes().all(|v| v.is_ascii_hexdigit()) {
                    continue;
                }
                let row = info.lines().next().unwrap();
                assert!(
                    stats.contains(row)
                        && row.contains("0:0 spills:fills")
                        && row.contains("1 loops,")
                );
                let n: usize = row
                    .split_once("shader: ")
                    .unwrap()
                    .1
                    .split_whitespace()
                    .next()
                    .unwrap()
                    .parse()
                    .unwrap();
                let mut pairs = 0;
                let mut back = Vec::new();
                for s in instructions
                    .lines()
                    .filter(|s| s.starts_with("MESA: info: 0x"))
                {
                    if s.contains("fadd ") && s.contains("fmul ") {
                        pairs += 1;
                    }
                    if let Some((_, t)) = s.split_once("bu  -") {
                        let bytes: usize = t.split(',').next().unwrap().parse().unwrap();
                        assert_eq!(bytes % 8, 0);
                        back.push(bytes / 8);
                    }
                }
                assert_eq!(back.len(), 1);
                assert_eq!(*shape.get_or_insert((pairs, back[0])), (pairs, back[0]));
                samples.push(n);
            }
            assert_eq!(samples.len(), 8);
            let (pairs, span) = shape.unwrap();
            report += &format!(
                "{},{mode},{block},{},{pairs},{span},{},{}\n",
                suite + 1,
                work / block,
                samples.iter().min().unwrap(),
                samples.iter().max().unwrap()
            );
        }
    }
    print!("{report}");
}
