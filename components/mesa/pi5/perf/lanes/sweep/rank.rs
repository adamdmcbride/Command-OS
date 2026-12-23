// SPDX-License-Identifier: MIT
// Offline screening only. Physical admission and matched clocks are external.
mod read;
use std::{collections::HashSet, env};

type Runs = [[f64; 8]; 5];

fn shortlist(wall: Runs, csd: Runs, tail: Runs) -> String {
    let mut report =
        String::from("width,median_gflops,median_paired_gain_pct,matched_wins,screen\n");
    for (k, w) in [16, 32, 48, 64, 96, 128, 192, 256].into_iter().enumerate() {
        let mut gain = [0.; 5];
        let mut score = [0.; 5];
        let mut wins = 0;
        for j in 0..5 {
            gain[j] = 100. * (wall[j][k] / wall[j][0] - 1.);
            score[j] = wall[j][k];
            if wall[j][k] > wall[j][0] && csd[j][k] > csd[j][0] && tail[j][k] <= tail[j][0] {
                wins += 1
            }
        }
        gain.sort_by(f64::total_cmp);
        score.sort_by(f64::total_cmp);
        let decision = if k == 0 {
            "reference"
        } else if wins >= 4 && gain[2] >= 2. {
            "retest"
        } else {
            "hold"
        };
        report += &format!("{w},{:.4},{:.3},{wins},{decision}\n", score[2], gain[2]);
    }
    report
}

fn run(a: &[String]) -> Result<String, ()> {
    if a.len() != 13 || !a[1].starts_with("command") {
        return Err(());
    }
    let mut clients = HashSet::new();
    let mut wall = [[0.; 8]; 5];
    let mut csd = wall;
    let mut tail = wall;
    let mut end = 0u64;
    for (j, pair) in a[3..].chunks_exact(2).enumerate() {
        let out = read::read(&pair[0])?;
        let validated = read::check(&a[1], &a[2], &out, &read::read(&pair[1])?)?;
        let mut checkpoints = out
            .lines()
            .filter(|s| s.starts_with("DRM "))
            .map(|s| s.split(' ').collect::<Vec<_>>());
        let first = checkpoints.next().ok_or(())?;
        let second = checkpoints.next().ok_or(())?;
        if first[5].parse::<u64>().map_err(|_| ())? <= end
            || !clients.insert(first[2].to_owned())
            || !clients.insert(second[2].to_owned())
        {
            return Err(());
        }
        end = checkpoints.last().ok_or(())?[6].parse().map_err(|_| ())?;
        for (k, row) in validated.lines().skip(1).enumerate() {
            let cols: Vec<_> = row.split(',').collect();
            wall[j][k] = cols[6].parse().map_err(|_| ())?;
            csd[j][k] = cols[9].parse().map_err(|_| ())?;
            tail[j][k] = cols[5].parse().map_err(|_| ())?;
        }
    }
    Ok(shortlist(wall, csd, tail))
}
fn main() {
    match run(&env::args().collect::<Vec<_>>()) {
        Ok(s) => print!("{s}"),
        Err(_) => {
            eprintln!("REJECT: expected arm mode and five ordered stdout stderr pairs");
            std::process::exit(1)
        }
    }
}
#[test]
fn tail_and_engine_veto() {
    let wall = [[60., 60., 61., 64., 66., 63., 75., 58.]; 5];
    let mut engine = wall;
    let mut p95 = [[1500.; 8]; 5];
    for j in 0..2 {
        engine[j][3] = 59.;
        p95[j][4] = 1600.;
    }
    p95[0][6] = 1700.;
    let r = shortlist(wall, engine, p95);
    assert!(r.contains("192,75.0000,25.000,4,retest"));
    assert!(r.contains("96,66.0000,10.000,3,hold"));
    assert!(r.contains("64,64.0000,6.667,3,hold"));
    assert!(r.contains("48,61.0000,1.667,5,hold"));
}

#[test]
fn five_independent_launches() {
    let root = std::env::temp_dir().join(format!("sweep-rank-{}", std::process::id()));
    std::fs::create_dir(&root).unwrap();
    let mut args = vec![
        "rank".to_string(),
        "command-long".to_string(),
        "1".to_string(),
    ];
    for j in 0..5 {
        let base = j * 2000000 + 1;
        let id = 20 + 2 * j;
        let mut out = format!(
            "DRM 0 {} 7 1 {base} {base} 0 0/0/0\nDRM 1 {id} 8 1 {base} {base} 0 0/0/0\n",
            id - 1
        );
        let mut ns = 0u64;
        for seq in 0..80 {
            let round = seq / 8;
            let slot = ([0, 1, 7, 2, 6, 3, 5, 4][seq % 8] + round + 6) % 8;
            let width = [16, 32, 48, 64, 96, 128, 192, 256][slot];
            let elapsed = if width == 192 { 11000000 } else { 14000000 };
            ns += elapsed;
            let t = base + (seq + 1) * 16000;
            out += &format!(
                "DRM {} {id} 8 1 {t} {t} {ns} 0/0/0\nROW {} {round} {width} {} {} {elapsed}\n",
                seq + 2,
                seq + 1,
                49152 / width,
                if round == 0 { 49152 } else { 0 }
            );
        }
        let t = base + 1500000;
        out += &format!("DRM 82 {id} 8 1 {t} {t} {ns} 0/0/0\nEND command-long 1 80\n");
        let err = String::from("READY sweep arm=command-long mode=1 dispatches=80 items=49152\n");
        for (kind, data) in [("out", out), ("err", err)] {
            let f = root.join(format!("{j}.{kind}"));
            std::fs::write(&f, data).unwrap();
            args.push(f.to_str().unwrap().to_owned());
        }
    }
    let report = run(&args).unwrap();
    assert!(report.contains("192,73.2097,27.273,5,retest"), "{report}");
    args[11] = args[3].clone();
    assert!(run(&args).is_err());
    std::fs::remove_dir_all(root).unwrap();
}
