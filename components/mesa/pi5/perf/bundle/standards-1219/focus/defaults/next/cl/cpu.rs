// SPDX-License-Identifier: MIT
// Standalone check of the exact software trace only. Never accepts a device transcript.
use std::{env,fmt::Write,fs};
fn main() {
    let mut expected = String::from("CPU_CHAIN_REFERENCE platform=rusticl device=llvmpipe (LLVM 19.1.7, 128 bits)\n");
    for n in 1..=10_u32 {
        write!(expected, "CL31_WORDS stamp={n}").unwrap();
        for j in 0..80_u32 {
            let x = match j {
                0..=3|76..=79 => [0x5a,0,n as u8,j as u8],
                4..=7|72..=75 => [0xa5;4],
                _ => [n as u8,0,(j-8) as u8,((j-8)*37+n) as u8]
            };
            write!(expected," {:08x}",u32::from_be_bytes(x)).unwrap();
        }
        writeln!(expected,"\nCL31_ROW stamp={n} values=64 guards=16 events=4").unwrap();
    }
    expected.push_str("CPU_CHAIN_PASS dispatches=10 events=40 values=640 guards=160\n");
    let files:Vec<_>=env::args().skip(1).collect();
    if files.len()!=2 || files.iter().any(|f| fs::read(f).as_deref().ok()!=Some(expected.as_bytes())) {std::process::exit(2);}
    println!("CPU_ONLY_MATCH runs=2 words=800");
}
