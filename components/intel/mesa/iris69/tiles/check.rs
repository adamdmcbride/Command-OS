//! Validate the separate bounded-memory experiment without changing any CTS verdict.
use super::hardware;

pub fn verify_tiled(log: &str, bits: u32, level: u32) -> Result<(), String> {
    if !matches!(bits, 32 | 64) || !matches!(level, 10 | 15) {
        return Err("unsupported test profile".into());
    }
    let rays = 1u64 << (2 * level);
    let tiles = rays >> 20;
    let signature = format!("PASS tiled level={level} first=0 tiles={tiles} checked={rays}");
    let expected = [
        "Iris(R) Graphics 5100".to_string(),
        "maxStorageBufferRange=1073741824 max4=15".to_string(),
        format!("level={level} map_bytes={}", rays / 4 + 256),
        "BLAS primitives=1".to_string(),
        "TLAS primitives=2".to_string(),
        "control=1 hits=0 miss=1048576".to_string(),
        "control=2 hits=524288 miss=524288".to_string(),
        signature,
    ];
    hardware::verify(
        log,
        &format!("lab69/z/graphics/lib{bits}/libcommand_hasvk27.so"),
        &expected,
    )?;
    let mut previous = 0.0;
    let mut count = 0;
    let mut passed = false;
    for line in log.lines() {
        if let Some(row) = line.strip_prefix("verified_tiles=") {
            let (value, ms) = row.split_once(" gpu_ms=").ok_or("incomplete checkpoint")?;
            let time = ms.parse::<f64>().map_err(|_| "bad checkpoint")?;
            count += 64;
            if passed || value != count.to_string() || !time.is_finite() || time <= previous {
                return Err("inconsistent tile sequence or GPU timing".into());
            }
            previous = time;
        }
        if line.starts_with("PASS ") {
            let ms = line
                .split_once(" gpu_ms=")
                .and_then(|(_, v)| v.parse::<f64>().ok())
                .ok_or("missing timer")?;
            if passed || !ms.is_finite() || ms <= 0.0 || (tiles >= 64 && ms != previous) {
                return Err("inconsistent final result".into());
            }
            passed = true;
        }
    }
    if !passed || count != (tiles / 64) * 64 {
        return Err("missing tile checkpoints".into());
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn square_fold_is_bijective() {
        // Inverse uniquely identifies a centroid by lattice cell and orientation.
        for side in [2u32, 4, 32, 1024, 32768] {
            let rows: Vec<u32> = if side <= 1024 {
                (0..side).collect()
            } else {
                vec![0, 1, 16383, 16384, 32766, 32767]
            };
            for y in rows {
                for x in 0..side {
                    let flip = x + y >= side;
                    let (i, j) = if flip {
                        (side - 1 - x, side - 1 - y)
                    } else {
                        (x, y)
                    };
                    assert!(i + j + u32::from(flip) < side);
                    let t = if flip { 2.0_f32 / 3.0 } else { 1.0_f32 / 3.0 };
                    let u = (i as f32 + t) / side as f32;
                    let v = (j as f32 + t) / side as f32;
                    assert!(u > 0.0 && v > 0.0 && u + v < 1.0);
                    let a = u * side as f32;
                    let b = v * side as f32;
                    assert_eq!(a.fract() + b.fract() > 1.0, flip);
                    let unfold = |w: f32| if flip { side - 1 - w as u32 } else { w as u32 };
                    assert_eq!((unfold(a), unfold(b)), (x, y));
                }
            }
        }
    }

    #[test]
    fn rejects_incomplete_progress_and_wrong_device() {
        let mut log =
            "device=Intel(R) Iris(R) Graphics 5100 maxStorageBufferRange=1073741824 max4=15
level=15 map_bytes=268435712
BLAS primitives=1
TLAS primitives=2
control=1 hits=0 miss=1048576
control=2 hits=524288 miss=524288
"
            .to_string();
        for i in (64..=1024).step_by(64) {
            log.push_str(&format!("verified_tiles={i} gpu_ms={i}\n"));
        }
        log.push_str("PASS tiled level=15 first=0 tiles=1024 checked=1073741824 gpu_ms=1024
i915_max_active_KiB=4 active_samples=2
library=/path/lab69/z/graphics/lib32/libcommand_hasvk27.so loaded=1 lvp=0 gl=0 exit=0 timed_stop=0 killed=0
max_package_mC=52000 thermal_stop=0\n");
        assert!(verify_tiled(&log, 32, 15).is_ok());
        assert!(verify_tiled(&log, 64, 15).is_err());
        for field in [
            "verified_tiles=128",
            "checked=1073741824",
            "hits=524288",
            "lvp=0",
            "max4=15",
            "timed_stop=0",
        ] {
            assert!(verify_tiled(&log.replace(field, "missing"), 32, 15).is_err());
        }
    }
}
