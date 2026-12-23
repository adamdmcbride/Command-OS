use super::*;
pub fn accepted(p: &Plan) -> bool {
    if !p.args.is_empty() || p.cwd.is_some() || p.timeout_s > 15 || p.tier != "probe" {
        return false;
    }
    let has = |file: &str, sha: &str| {
        let expected = Path::new("/suite/shaders/glsl").join(&p.case).join(file);
        p.assets
            .iter()
            .any(|a| a.path == expected && a.sha256 == sha)
    };
    match p.case.as_str() {
        "computeheadless" => {
            p.executable.sha256
                == "41823e238be328fcf5677e05961e4d60ddbc5a6ada33468244f66706d2025338"
                && has(
                    "headless.comp.spv",
                    "d27a4fa7c7fc7dca086f0ceecbb8a3fb1463348537691352514b1bcab5ce3b8b",
                )
        }
        "renderheadless" => {
            p.executable.sha256
                == "bc7c75b416a9769718066c9566296d5aefc55b5ba315d1d54fcac66eee212fe0"
                && p.image.as_deref() == Some("headless.ppm")
                && has(
                    "triangle.frag.spv",
                    "b558b35e356673ce4b4dcf9890907e3f16382878278f940649589c8ec9f7d416",
                )
                && has(
                    "triangle.vert.spv",
                    "a92c2361d6dbe3b122794cc07161ed39270739395c15f5ee65ed6df275a5bbd2",
                )
        }
        _ => false,
    }
}
pub fn correct(case: &str, dir: &Path, out: &str) -> bool {
    if case == "computeheadless" {
        let values = |key: &str| -> Option<Vec<u32>> {
            out.split_once(key)?
                .1
                .lines()
                .next()?
                .split_whitespace()
                .map(|n| n.parse().ok())
                .collect()
        };
        let (mut a, mut b) = (0, 1);
        let expected = (0..32)
            .map(|_| {
                let v = a;
                (a, b) = (b, a + b);
                v
            })
            .collect::<Vec<_>>();
        values("Compute input:\n") == Some((0..32).collect())
            && values("Compute output:\n") == Some(expected)
    } else {
        let Ok(file) = fs::read(dir.join("headless.ppm")) else {
            return false;
        };
        let Some(pixels) = file.strip_prefix(b"P6\n1024\n1024\n255\n") else {
            return false;
        };
        let background = pixels
            .chunks_exact(3)
            .filter(|&rgb| rgb == [0, 0, 51])
            .count();
        pixels.len() == 1024 * 1024 * 3 && background > 10000 && background < 1024 * 1024 - 10000
    }
}
#[test]
fn rejects_constant_output() {
    let text = "Compute input:\n0 1 2\nCompute output:\n0 0 0\n";
    assert!(!correct("computeheadless", Path::new("."), text))
}
