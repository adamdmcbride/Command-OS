// SPDX-License-Identifier: GPL-2.0
// Offline fixture generator and independent reader. Never run as a writer on the Pi.
use std::io::{Write,BufWriter};
use std::{fs,env};
fn main(){
    let args:Vec<_>=env::args().collect();
    let mut sum=0u64;
    let mut data=BufWriter::new(std::io::stdout().lock());
    let generate=args.len()==2 && args[1]=="fixture";
    for i in 0..2097152u64 {
        let word=i.wrapping_mul(0x9e3779b97f4a7c15) ^ (i/512) ^ 0x525032314155544f;
        sum=sum.wrapping_add(word);
        if generate {data.write_all(&word.to_le_bytes()).unwrap();}
    }
    if generate {data.flush().unwrap();return;}
    assert!(args.len()==3 && matches!(args[1].as_ref(),"buffered"|"direct"));
    let text=fs::read_to_string(&args[2]).unwrap();
    let mut lines=text.lines();
    let mut wall=0;
    for block in [4096u64,65536,1048576] {
        let n=16777216/block;
        let row=lines.next().unwrap();
        let p:Vec<u64>=row.split_ascii_whitespace().skip(6).map(|w|w.split_once('=').unwrap().1.parse().unwrap()).collect();
        let [r,t,c,a,b,m]=p[..] else {panic!("fields")};
        assert_eq!(row,format!("READ mode={} block={block} count={n} bytes=16777216 sum={sum} read_ns={r} wall_ns={t} cpu_us={c} p50_ns={a} p99_ns={b} max_ns={m}",args[1]));
        assert!(a>0 && a<=b && b<=m && m<=r && r<=t && t<=15_000_000_000 && c>0 && c<=15_000_000);
        let j=(99*n).div_ceil(100)-1;
        assert!((j-(n-1)/2)*a+(n-j-1)*b+m<=r && r<=n*m);
        wall+=t;
    }
    assert!(wall<=15_000_000_000 && lines.next()==Some("READ_PASS bytes=50331648") && lines.next().is_none() && text.ends_with('\n'));
    eprintln!("STREAM_PASS {}",args[1]);
}
