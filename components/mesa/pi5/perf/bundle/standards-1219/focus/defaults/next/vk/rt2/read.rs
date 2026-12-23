// SPDX-License-Identifier: MIT
// Independent host oracle. Coordinates are in sixteenths of a unit.
use std::io::{self, Read, Write};
const BYTES: usize = 10 * 192 * 4;

fn edge(a: (i32,i32), b: (i32,i32), p: (i32,i32)) -> i32 {
    (b.0-a.0)*(p.1-a.1) - (b.1-a.1)*(p.0-a.0)
}

fn reference() -> Vec<u8> {
    let tris = [[(-1,0), (15,0), (-1,8)], [(7,8), (23,8), (7,16)]];
    let mut out = Vec::with_capacity(BYTES);
    let mut hits = [0usize; 2];
    for row in 0..10u32 {
        for index in 0..192 {
            let value = if (64..128).contains(&index) {
                let pos = (2*((index-64)%8),4+8*((index-64)/8%2));
                let mut tag=0x4433_2211u32;
                for (id,v) in tris.iter().enumerate() {
                    let edges = [edge(v[0],v[1],pos),edge(v[1],v[2],pos),edge(v[2],v[0],pos)];
                    assert!(!edges.contains(&0));
                    if edges.iter().all(|&e| e>0) {
                        assert_eq!(tag,0x4433_2211,"ambiguous hit");
                        hits[id] += 1;
                        tag=0x8000_0000 | id as u32;
                    }
                }
                tag
            } else {
                0x7198_0000 | row
            };
            out.extend_from_slice(&value.to_le_bytes());
        }
    }
    assert_eq!(hits,[160,160]);
    assert_eq!(out.len(),BYTES);
    out
}

fn compare(expected: &[u8], observed: &[u8]) -> Result<(),String> {
    if observed.len() != BYTES { return Err(format!("RT_LENGTH bytes={}",observed.len())); }
    if let Some(i) = observed.iter().zip(expected).position(|(a,b)| a!=b) {
        return Err(format!("RT_MISMATCH row={} word={} byte={}",i/768,(i/4)%192,i%4));
    }
    Ok(())
}

fn main() -> Result<(),String> {
    let args: Vec<_> = std::env::args_os().skip(1).collect();
    if args.len()!=1 {return Err("expected a file, --selftest or --expected".into())}
    let expected = reference();
    if args[0]=="--expected" {
        io::stdout().write_all(&expected).map_err(|e| e.to_string())?;
    } else if args[0]=="--selftest" {
        let mut trial = expected.clone();
        compare(&expected,&trial)?;
        for i in 0..BYTES {
            trial[i] ^= 1;
            assert!(compare(&expected,&trial).is_err());
            trial[i] ^= 1;
        }
        assert!(compare(&expected,&trial[1..]).is_err());
        trial.push(0);
        assert!(compare(&expected,&trial).is_err());
        println!("RT_ORACLE_SELFTEST rejected={}",BYTES+2);
    } else {
        let mut trial = Vec::new();
        std::fs::File::open(&args[0]).map_err(|e| e.to_string())?
            .take((BYTES+1) as u64).read_to_end(&mut trial).map_err(|e| e.to_string())?;
        compare(&expected,&trial)?;
        println!("RT2_ORACLE_OK bytes=7680 rows=10 prim0=160 prim1=160 misses=320 guard_words=1280");
    }
    Ok(())
}
