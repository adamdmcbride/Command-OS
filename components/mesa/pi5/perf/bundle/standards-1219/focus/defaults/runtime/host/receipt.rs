// SPDX-License-Identifier: MIT
// Correlate a single transcript to the operator's independently sampled clients.
use std::{env, fs};
#[cfg(test)]
use std::fmt::Write;

const DEV:&str="DEVICE name=V3D 7.1.10.2 api=1.4.370 driver=109457507 page=4096";
const IMPORT:&str="HOST_BUFFER index=0 type=2 mask=4 required=65792 allocated=69632";
const LOCAL:&str="HOST_BUFFER index=1 type=0 mask=5 required=65792 allocated=65792";
const DONE:&str="HOST_PASS pairs=5 copies=10 words=163840 resets=31";
fn n(v:&str)->Option<u64>{
    let x=v.parse::<u64>().ok()?;
    (v==x.to_string()).then_some(x)
}
fn verify(out:&str,err:&str,rc:&str,ids:[u64;2],lo:u64,hi:u64)->Option<u64>{
    if ids.contains(&0)||ids[0]==ids[1]||lo==0||hi<=lo||rc!="0\n"||
       !out.ends_with('\n')||!err.ends_with('\n'){return None}
    let mut rows=out.split_terminator('\n');
    let mut reset=err.split_terminator('\n');
    let mut fd=[0,0];
    let mut start=[0,0];
    let mut prev=0;
    let mut last=lo;
    if rows.next()?!=DEV{return None}
    for step in 0..33{
        if step==2 && (rows.next()?!="CLEAR_READY" || rows.next()?!=IMPORT || rows.next()?!=LOCAL){return None}
        if step==32 && rows.next()?!="CLEAR_OBSERVE"{return None}
        let who=usize::from(step>0);
        let mut fields=rows.next()?.strip_prefix(&format!("HOST_TFU step={step} "))?.split(' ');
        let mut field=|name:&str|n(fields.next()?.strip_prefix(name)?);
        let descriptor=field("fd=")?;
        if descriptor>i32::MAX as u64 || field("id=")?!=ids[who]{return None}
        let ticks=field("tfu_ns=")?;
        let original=field("original_ns=")?;
        if step<2 {fd[who]=descriptor;start[who]=ticks}
        if fields.next().is_some() || descriptor!=fd[who] || original!=start[0] ||
            (step>0 && fd[0]==fd[1]) || (step>=2 && ticks<prev) {return None}
        prev=ticks;
        if step<2 {continue}
        let phase=["before","finished","readback","final_finish"][if step==32{3}else{(step-2)%3}];
        let stamp=if step==32{10}else{(step-2)/3+1};
        let prefix=format!("RESET_CHECK stamp={stamp} phase={phase} id={} global=0 client=0 global2=0 mono_us=",ids[1]);
        let (a,b)=reset.next()?.strip_prefix(&prefix)?.strip_suffix(" ok=1")?.split_once(',')?;
        let (a,b)=(n(a)?,n(b)?);
        if a<last || b<a || b>hi {return None}
        last=b;
        if phase=="readback"{
            let src=if stamp%2==1{"import"}else{"coherent"};
            if rows.next()?!=format!("HOST_COPY step={stamp} source={src} words=16384 fence=ok"){return None}
        }
    }
    if prev<=start[1] || rows.next()?!=DONE || rows.next().is_some() || reset.next().is_some(){return None}
    Some(prev-start[1])
}

fn main(){
    let a:Vec<_>=env::args().collect();
    assert_eq!(a.len(),8);
    let load=|i:usize|{
        assert!(fs::metadata(&a[i]).unwrap().len()<=49152);
        fs::read_to_string(&a[i]).unwrap()
    };
    let arg=|i:usize|n(&a[i]).unwrap();
    let d=verify(&load(1),&load(2),&load(3),[arg(4),arg(5)],arg(6),arg(7)).expect("host receipt refused");
    println!("HOST_VERIFIED copies=10 resets=31 tfu_delta_ns={d}");
}

#[test]
fn controls(){
    let mut out=format!("{DEV}\n");
    let mut err=String::new();
    for i in 0..33{
        if i==2{writeln!(out,"CLEAR_READY\n{IMPORT}\n{LOCAL}").unwrap()}
        if i==32{out.push_str("CLEAR_OBSERVE\n")}
        let (fd,id,ticks)=if i==0{(5,19,11)}else{(8,20,i*2)};
        writeln!(out,"HOST_TFU step={i} fd={fd} id={id} tfu_ns={ticks} original_ns=11").unwrap();
        if i<=1{continue}
        let (s,p)=if i==32{(10,"final_finish")}else{(1+(i-2)/3,["before","finished","readback"][(i-2)%3])};
        writeln!(err,"RESET_CHECK stamp={s} phase={p} id=20 global=0 client=0 global2=0 mono_us={},{} ok=1",3*i,3*i+1).unwrap();
        if p=="readback"{
            let direction=if s%2==1{"import"}else{"coherent"};
            writeln!(out,"HOST_COPY step={s} source={direction} words=16384 fence=ok").unwrap()
        }
    }
    writeln!(out,"{DONE}").unwrap();
    let check=|o:&str,e:&str|verify(o,e,"0\n",[19,20],5,97);
    assert_eq!(check(&out,&err),Some(62));
    let mut refused=0;
    for row in out.lines(){
        assert!(check(&out.replacen(row,"",1),&err).is_none());
        assert!(check(&out.replacen(row,&format!("{row}\n{row}"),1),&err).is_none());
        refused+=2;
    }
    for row in err.lines(){
        assert!(check(&out,&err.replacen(row,"",1)).is_none());
        assert!(check(&out,&err.replacen(row,&format!("{row}\n{row}"),1)).is_none());
        refused+=2;
    }
    for (a,b) in [("source=import","source=coherent"),("allocated=69632","allocated=65536"),("mask=4","mask=1"),
          ("tfu_ns=6 ","tfu_ns=1 "),("original_ns=11","original_ns=12"),("step=32 fd=8","step=32 fd=7"),("page=4096","page=8192")]{
        assert!(check(&out.replace(a,b),&err).is_none());refused+=1;
    }
    for (a,b) in [("global2=0","global2=1"),("mono_us=6,7","mono_us=6,5"),("phase=finished","phase=before"),("client=0","client=1")]{
        assert!(check(&out,&err.replace(a,b)).is_none());refused+=1;
    }
    assert!(verify(&out,&err,"0\n",[19,20],5,96).is_none());
    assert!(verify(&out,&err,"0\n",[20,19],5,97).is_none());
    assert!(verify(&out,&err,"1\n",[19,20],5,97).is_none());
    println!("HOST_RECEIPT_TEST refused={}",refused+3);
}
