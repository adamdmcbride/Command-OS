// Passive observer of pixmap completions on one known local Xwayland window.
// Wire layout from xorgproto presentproto.h and presenttokens.h.
use std::{
    io::{self, Read, Write},
    os::unix::net::UnixStream,
    time::{Duration, Instant},
};
fn u32at(packet: &[u8], offset: usize) -> u32 {
    u32::from_le_bytes(packet[offset..offset + 4].try_into().unwrap())
}
fn main() -> io::Result<()> {
    let mut args = std::env::args().skip(1);
    let window = u32::from_str_radix(args.next().unwrap().trim_start_matches("0x"), 16).unwrap();
    let secs = args.next().unwrap().parse::<u64>().unwrap();
    assert!((1..=600).contains(&secs));
    assert_eq!(std::env::var("DISPLAY").unwrap(), ":0");
    let mut s = UnixStream::connect("/tmp/.X11-unix/X0")?;
    s.set_read_timeout(Some(Duration::from_secs(2)))?;
    s.write_all(&[108, 0, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0])?;
    let mut h = [0; 8];
    s.read_exact(&mut h)?;
    assert_eq!(h[0], 1, "X connection refused");
    let mut init = vec![0; 4 * u16::from_le_bytes([h[6], h[7]]) as usize];
    s.read_exact(&mut init)?;
    let eid = u32at(&init, 4);
    s.write_all(b"\x62\0\x04\0\x07\0\0\0Present\0")?;
    let mut p = [0; 32];
    s.read_exact(&mut p)?;
    assert_eq!((p[0], p[8]), (1, 1));
    let op = p[9];
    s.write_all(&[op, 3, 4, 0])?;
    for v in [eid, window, 2] {
        s.write_all(&v.to_le_bytes())?;
    }
    let start = Instant::now();
    while start.elapsed().as_secs() < secs {
        match s.read_exact(&mut p) {
            Err(e)
                if matches!(
                    e.kind(),
                    io::ErrorKind::WouldBlock | io::ErrorKind::TimedOut
                ) =>
            {
                break
            }
            r => r?,
        }
        assert_eq!(p[0], 35, "not a generic event {:?}", p);
        let n = 4 * u32at(&p, 4) as usize;
        assert!(n <= 4096);
        s.read_exact(&mut vec![0; n])?;
        if p[1] == op && p[8..11] == [1, 0, 0] && u32at(&p, 12) == eid && u32at(&p, 16) == window {
            println!(
                "f {} {} {}",
                start.elapsed().as_micros(),
                u64::from_le_bytes(p[24..32].try_into().unwrap()),
                p[11]
            );
        }
    }
    Ok(())
}
