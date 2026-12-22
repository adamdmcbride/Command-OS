// SPDX-License-Identifier: GPL-2.0
//! Writes a new regular file in the test workspace, never an existing device.
use std::{
    env,
    fs::{File, OpenOptions},
    io::{self, Seek, SeekFrom, Write},
};
fn main() -> io::Result<()> {
    let (name, slot, id, start) = match env::args().nth(1).as_deref() {
        Some("inner") => ("Command.img", 1, 0x434d4435u32, 4096u32),
        Some("outer") => ("carrier.img", 0, 0x6a352280, 2048),
        _ => panic!("expected inner or outer"),
    };
    let mut src = File::open("fixture.ext4")?;
    let len = src.metadata()?.len();
    assert!(src.metadata()?.is_file() && len <= 256 << 20 && len % 512 == 0);
    let mut header = [0u8; 512];
    header[440..444].copy_from_slice(&id.to_le_bytes());
    let off = 446 + 16 * slot;
    header[off + 4] = 0x83;
    header[off + 8..off + 12].copy_from_slice(&start.to_le_bytes());
    header[off + 12..off + 16].copy_from_slice(&((len / 512) as u32).to_le_bytes());
    header[510..512].copy_from_slice(&[0x55, 0xaa]);
    let mut out = OpenOptions::new().write(true).create_new(true).open(name)?;
    out.write_all(&header)?;
    out.seek(SeekFrom::Start(512 * u64::from(start)))?;
    assert_eq!(io::copy(&mut src, &mut out)?, len);
    Ok(())
}
