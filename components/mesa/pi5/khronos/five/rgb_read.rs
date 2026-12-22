// SPDX-License-Identifier: MIT
// Independent, little-endian oracle for rgb.comp and the patched texel client.
use std::{
    env,
    fs::File,
    io::{Read, Write},
    process::ExitCode,
};

fn expected() -> Vec<u8> {
    let seeds = [
        [0x23456781_u32, 17, 0x45678abc, 197],
        [0xfedcba98, 103, 0x01234567, 271],
    ];
    let mut bytes = Vec::new();
    for id in [0, 1, 0, 1, 1, 0, 0, 1, 0, 1] {
        let channels = [1, 3][id];
        let mut texels = vec![[0, 0, 0, 1]; 4 + id];
        let mut address = 48_u32;
        for texel in &mut texels {
            for component in &mut texel[..channels] {
                *component = seeds[id][address as usize % 4] ^ address.wrapping_mul(0x9e3779b9);
                address += 1;
            }
        }
        let mut row = [0x7f1234fe_u32; 288];
        for (pixel, dst) in texels.iter().cycle().zip(row[16..272].chunks_exact_mut(4)) {
            dst.copy_from_slice(pixel);
        }
        for (index, word) in row[16..272].iter_mut().enumerate() {
            *word ^= (texels.len() as u32) << 24;
            *word ^= index as u32;
        }
        for word in row {
            bytes.extend(word.to_le_bytes());
        }
    }
    bytes
}

fn check() -> std::io::Result<bool> {
    let mut args = env::args_os().skip(1);
    let (Some(name), None) = (args.next(), args.next()) else {
        return Ok(false);
    };
    let oracle = expected();
    if name == "--expected" {
        std::io::stdout().write_all(&oracle)?;
        return Ok(true);
    }
    let file = File::open(name)?;
    if !file.metadata()?.is_file() {
        return Ok(false);
    }
    let mut bytes = Vec::new();
    file.take(oracle.len() as u64 + 1).read_to_end(&mut bytes)?;
    if bytes != oracle {
        return Ok(false);
    }
    println!("RGB_OK texel=0101100101 dispatches=160 data=2560 guards=320");
    Ok(true)
}
fn main() -> ExitCode {
    if matches!(check(), Ok(true)) {
        ExitCode::SUCCESS
    } else {
        eprintln!("RGB_REFUSED");
        ExitCode::FAILURE
    }
}
