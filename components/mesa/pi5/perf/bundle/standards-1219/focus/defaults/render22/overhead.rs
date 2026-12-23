// SPDX-License-Identifier: MIT
// Historical sensitivity calculation, not a benchmark or a time attribution.
// Input is only the six captured r23 and stock glmark2-es2 reports.
use std::{env, fs, path::Path, process::Command};
type Times = [i64; 11];
const REPORTS: [(&str, &str); 6] = [
    ("afesstock01/stock.log", "c87245962e2e4c9abdd5156f7a898b8489aa03d66f64caced7e499c6a7977a5a"),
    ("afesstock02/stock.log", "3b47bd8dcea0e2ab3b20044d728a46a151ccbe1ba83b46190b1c69ccc22c5df5"),
    ("afesstock03/stock.log", "5ebb5294d0317599a73204c03240443b778d28f0097b4eb8c5bc99c00bc5b617"),
    ("afesr23d1/command.log", "61bd7fca2f6ca6d47322c324455da243d4281fdcdc6cca2d359c2becb06a8bcb"),
    ("afesr23d2/command.log", "bb4101006b4cf6584e4ecfb90d424f70a9a6385f05f1bfaf4d13ef9293675000"),
    ("afesr23d3/command.log", "e45c4fa418eea61b03a947429836932b4e031d74fa46f5529af0ef4379c24469"),
];
fn read(root: &Path, (file, pin): (&str, &str)) -> Times {
    let out = Command::new("shasum").args(["-a", "256", file]).current_dir(root).output().unwrap();
    assert!(out.status.success());
    assert_eq!(out.stdout, format!("{pin}  {file}\n").as_bytes());
    let text = fs::read_to_string(root.join(file)).unwrap();
    let mut rows = text.lines().filter_map(|x| x.split_once(" FrameTime: "));
    let times = std::array::from_fn(|_| {
        let (_, time) = rows.next().unwrap();
        let (a,b) = time.strip_suffix(" ms").unwrap().split_once('.').unwrap();
        assert_eq!(b.len(), 3);
        format!("{a}{b}").parse::<i64>().unwrap()
    });
    assert!(rows.next().is_none());
    times
}
fn med(rows: &[Times]) -> Times {
    std::array::from_fn(|i| {
        let mut arr = [rows[0][i],rows[1][i],rows[2][i]];
        arr.sort_unstable();
        arr[1]
    })
}
// Mean of reciprocal scene times differs from glmark2's integer score.
fn proxy(t:&Times, minus:f64) -> f64 {
    t.iter().map(|&v| 1e6 / (v as f64 - minus)).sum::<f64>() / 11.0
}
fn contrast(s:&Times, d:&Times) -> [f64; 7] {
    // Model: command = stock + common + residual[scene], residual >= 0.
    let differences:Times=std::array::from_fn(|i| d[i]-s[i]);
    let cap=*differences.iter().min().unwrap();
    assert!(cap>0 && cap==differences[4]); // Pulsar
    let (stock,base)=(proxy(s,0.0),proxy(d,0.0));
    let (mut lo,mut hi)=(0.0,(*d.iter().min().unwrap()-1) as f64);
    assert!(proxy(d,hi)>stock && base<stock);
    for _ in 0..64 {
        let m = (lo+hi)/2.0;
        if proxy(d,m) < stock {lo=m;} else {hi=m;}
    }
    let corrected=proxy(d,cap as f64);
    let pct=100.0*(corrected-base)/(stock-base);
    [stock,base,cap as f64,corrected,pct,hi,(differences[1]-differences[0]) as f64]
}
fn main() {
    let root=env::args_os().nth(1).expect("pi-updates directory");
    let rows=REPORTS.map(|entry|read(Path::new(&root),entry));
    let (s,d)=rows.split_at(3);
    let mid=contrast(&med(s),&med(d));
    let cross:Vec<_>=s.iter().flat_map(|x|d.iter().map(move|y|contrast(x,y))).collect();
    println!("historical_model_only\tmedian_inputs\tmin_of_9\tmax_of_9");
    for (i,k) in ["stock_proxy_fps","D_proxy_fps","constant_cap_us","D_at_cap_proxy_fps",
                  "max_gap_closed_pct","constant_to_equal_proxy_us","phong_minus_texture_gap_us"]
                  .iter().enumerate() {
        let mut v:Vec<_>=cross.iter().map(|row|row[i]).collect();
        v.sort_by(f64::total_cmp);
        println!("{k}\t{:.3}\t{:.3}\t{:.3}",mid[i],v[0],v[8]);
    }
    // All nine cross-boot combinations are sensitivity checks, not independent pairs.
    assert!(cross.iter().all(|x|x[4]<35.0 && x[5]>410.0 && x[6]>=1535.0));
}
