//! Run from the Command OS root. Git uses a disposable index and object store.
use std::collections::BTreeMap;
use std::env;
use std::fs;
use std::io;
use std::os::unix::fs::DirBuilderExt;
use std::path::PathBuf;
use std::process::{self, Command};

const HASWELL: &str = "components/intel/mesa/iris69/haswell.patch";
const HASWELL_SHA: &str = "fff2e2965c47f5090aa9b19e72b518e907b51ad71f5aa063fc29c7b95347a4fe";
const HASWELL_TREE: &str = "71310ab0d8c45061bfa5a1bb048a11ba073705ba";
const OMM: &str = "components/intel/mesa/iris69/opacity.patch";
const OMM_SHA: &str = "a032236eb8298c8d60e69c03a1671cb76c8904cb5e0fdf08e9e685edc74949ff";
const OMM_TREE: &str = "2a59dbd9d1b60832220654512025743501e09839";
const DAC: &str = "components/intel/mesa/iris69/address.patch";
const DAC_SHA: &str = "b2c08b752847dcae11fd5e5c7a4f1ac0828f74e59e26c84752e964a812bc5769";
const DAC_TREE: &str = "70ad1f8f9f19a5917e5f54851b90057317888ba5";
const LEGACY: &str = "components/intel/mesa/iris69/legacy.patch";
const LEGACY_SHA: &str = "d119c6610232b5d807ed871e751b86e08a84f8e3496824e883673b4daacdfbd5";
const LEGACY_TREE: &str = "46a8b83fae25302801c3d03b457bc39efe043fe6";
const HEAP: &str = "components/intel/mesa/iris69/heap.patch";
const HEAP_SHA: &str = "5d87b28204e27ae25024a04aaa6cbb9db9d1d5ce67675891f90d7bf102b654b7";
const HEAP_TREE: &str = "57ec32aedfa3b2051ad9c8b0a2175e41be8b6a95";
const STENCIL: &str = "components/intel/mesa/iris69/stencil.patch";
const STENCIL_SHA: &str = "8a21075cfc35fc6440f54e230d133ad527e1161bb4b958068fd957f238d1d1b9";
const STENCIL_TREE: &str = "5ef9972ba3a5585b700bb18aef9c3212a012856b";
const SWEEP: &str = "components/intel/mesa/iris69/sweep.patch";
const SWEEP_SHA: &str = "17ac4db3ba6c01877ecca5ad8187197c138c4c79b5cd3e2256b33cc61f14698f";
const SWEEP_TREE: &str = "7ae08ed2172d7b88f408dfb3e04548073732235a";
const REGIONS: &str = "components/intel/mesa/iris73/regions.patch";
const REGIONS_SHA: &str = "3991d4a80fe3b205259d694ef74294dcc24ad2e48b37795bfe951e5be3e6737b";
const REGIONS_TREE: &str = "b0affd74e21a219dee082833ba5f740f66648d5c";
const RESIDENT: &str = "components/intel/mesa/iris74/resident.patch";
const RESIDENT_SHA: &str = "01198543523eeb18655b6ba28fd6147bc26737f318bf6ab4b8fe156bf2489abf";
const RESIDENT_TREE: &str = "09e44829b2636792c654fb4f87967b4c6e2419dc";
const PAGING: &str = "components/intel/mesa/iris75/paging.patch";
const PAGING_SHA: &str = "09baa2016cd011cfcbc042d2ec9c441fc49a9f4ac0bd06ad5627e1317c795fb4";
const PAGING_TREE: &str = "b24005586e10fa1635f7170a7f966531b36249fc";
const VA64: &str = "components/intel/mesa/iris76/address64.patch";
const VA64_SHA: &str = "e2a800b362f6550413363486d6ec9492c722c3bdb2232d8ac2703c03ce266a53";
const VA64_TREE: &str = "60c5e7b1cd05a60bc6801df6e9b926a238b51400";
const GRID: &str = "components/intel/mesa/iris75/grid/grid.patch";
const GRID_SHA: &str = "8dd7c51434447834bc5c5b496c7c7a9c46c85010827a37c931b661a6bac76c04";
const GRID_TREE: &str = "084bc2aae5141e8b8e4409bca6811b2be00daeb5";
const RUNTIME_GRID: &str = "components/intel/mesa/iris77/runtime.patch";
const RUNTIME_GRID_SHA: &str = "e0259cb2e0b5f9b040c2f76f86faeb7781e1d79621042b6276b9ff1b9ca4a1c3";
const RUNTIME_GRID_TREE: &str = "5edae0616c3b46a5a16dfe4f5f1e8b3e44f48d95";
const ROBUST_GRID: &str = "components/intel/mesa/iris77-robust/robust-grid.patch";
const ROBUST_GRID_SHA: &str = "02853ca46292ffa691a7ec7ada735a3866a352e667a75a27a7bf6aabd395c326";
const ROBUST_GRID_TREE: &str = "6a728cab7bfef6b9e5beddd43270693bbdf42cda";
const NARROW: &str = "components/intel/mesa/iris68/narrow.patch";
const NARROW_SHA: &str = "daac685316f1a702ac435f54637dbe04b66dc2d09925c83c7a01cfd7bf433429";
const NARROW_TREE: &str = "03d605a8331807cd0e898bec61bb4d9fe6a0f26c";
const RT64: &str = "components/intel/mesa/iris68/fp64-as.patch";
const RT64_SHA: &str = "978fe7b89b25de778b3a6945b654b7549c36c11839e7939b7bb9fa86a50c345b";
const RT64_TREE: &str = "2a8254a37d51face1f18757b6658eb8d92ad062c";
const GENERIC: &str = "components/intel/mesa/iris68/generic.patch";
const GENERIC_SHA: &str = "0f5394bea098ffa236a29ffba86670fa7387c12f7ecf489cd9418bff8f16d96d";
const GENERIC_TREE: &str = "4305f221c51366d11be379135bbe17ef6f17206c";
const LOOPS: &str = "components/intel/mesa/iris68/loops.patch";
const LOOPS_SHA: &str = "d30de433ea1a207c6d3c035a4b50e0014fec267913d8c58b672f6f2d80e8ca6f";
const VK68_TREE: &str = "93d4378727df65e7e63824d522da9687dd2f340d";
const GALLIUM68_TREE: &str = "655f486424bdf1ff00b797d03ab1e64ec9b4d3a2";

// This separate experiment has its own source owner. Pin it only when selected.
const HIGHWATER: &str = "components/intel/mesa/vulkan/final/post/hasvk-hsw-highwater.patch";
const HIGHWATER_SHA: &str = "c7e38906dd49a1396e2e869557fa80327156605f2f064cb7f05c5b1f8380831a";
const HIGHWATER_TREE: &str = "4819f188c4e6412f61fc9aa28a3c48f2b15b2467";
const BYTE: &str = "components/intel/mesa/iris67/BYTE.sha256";
const BYTE_TREE: &str = "16c21c5e1efc1dce0aa4397b0bf6713f61c3a1a3";
const BYTE_SHA: &str = "bb31ffbbc359bb39d52f65d5e3c4b4529debca445035939ceb429d73cda7e451";
const EXTRA: &str = "components/intel/mesa/iris67/EXTRA.sha256";
const OPTIONAL: &str = "ea1c397de99e2d4315b78510a6d502c0a655c241";
const EXTRA_SHA: &str = "678e4e4dc276756197f08bc64fda4fb959066d210813f949ef5021ab49cf584e";
const SERIES: &str = "components/intel/mesa/COMBINED.sha256";
const BASE: &str = "d8ea3a6ac31f9766977b513978bcb18e35147fff";
const CLAUDE: &str = "bd9fcb89e06e281aa4223244a38d714fb88bb831";
const MERGED: &str = "5aaa45bcceda5f9b612e7b0fba484ebfb65d8bb6";
const SHA: &str = "83661df21915e77036908df8d556ccad0b9a6f6a62126d819769d5cdef2c04f7";

struct Scratch(PathBuf);
impl Drop for Scratch {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}
fn run(cmd: &mut Command) -> io::Result<String> {
    let out = cmd.output()?;
    if !out.status.success() {
        return Err(io::Error::other(format!(
            "{cmd:?} failed\n{}{}",
            String::from_utf8_lossy(&out.stdout),
            String::from_utf8_lossy(&out.stderr)
        )));
    }
    Ok(String::from_utf8_lossy(&out.stdout).trim().to_owned())
}
fn check(actual: &str, expected: &str) -> io::Result<()> {
    if actual == expected {
        Ok(())
    } else {
        Err(io::Error::other(format!(
            "expected {expected}, got {actual}"
        )))
    }
}

type Patch = (&'static str, &'static str, &'static str, &'static str);

fn vk_plan(mode: &str) -> Option<Vec<Patch>> {
    let mut series = vec![
        ("--export-iris68-vk", LOOPS, LOOPS_SHA, VK68_TREE),
        ("--export-iris68-rt", RT64, RT64_SHA, RT64_TREE),
        ("--export-iris69", HASWELL, HASWELL_SHA, HASWELL_TREE),
        ("--export-iris69-omm", OMM, OMM_SHA, OMM_TREE),
        ("--export-iris69-address", DAC, DAC_SHA, DAC_TREE),
        ("--export-iris69-legacy", LEGACY, LEGACY_SHA, LEGACY_TREE),
        ("--export-iris69-heap", HEAP, HEAP_SHA, HEAP_TREE),
        (
            "--export-iris69-stencil",
            STENCIL,
            STENCIL_SHA,
            STENCIL_TREE,
        ),
        ("--export-iris69-sweep", SWEEP, SWEEP_SHA, SWEEP_TREE),
        (
            "--export-iris73-regions",
            REGIONS,
            REGIONS_SHA,
            REGIONS_TREE,
        ),
        (
            "--export-iris74-resident",
            RESIDENT,
            RESIDENT_SHA,
            RESIDENT_TREE,
        ),
        ("--export-iris75-paging", PAGING, PAGING_SHA, PAGING_TREE),
        ("--export-iris76-va64", VA64, VA64_SHA, VA64_TREE),
        ("--export-iris76-grid", GRID, GRID_SHA, GRID_TREE),
    ];
    if let Some(last) = series.iter().position(|row| row.0 == mode) {
        series.truncate(last + 1);
        return Some(series);
    }

    // The dispatch and fill experiments extend only the runtime variant.
    if mode == "--export-iris77-robust" {
        series.push((
            "--export-iris77-robust",
            ROBUST_GRID,
            ROBUST_GRID_SHA,
            ROBUST_GRID_TREE,
        ));
        return Some(series);
    }
    let runtime: [Patch; 9] = [
        (
            "--export-iris77-runtime",
            RUNTIME_GRID,
            RUNTIME_GRID_SHA,
            RUNTIME_GRID_TREE,
        ),
        (
            "--export-iris78-logical",
            "components/intel/mesa/iris82/logical.patch",
            "64d079e643e63bad4e75d88ee274a5c97768d964bc809984c26e65d990761e39",
            "442cc4660da2e07859645bf8781225161bad98cf",
        ),
        (
            "--export-iris79-paged",
            "components/intel/mesa/iris82/paged.patch",
            "3e5b11c90bbb69d01f54ca5f13d996de921fd19e2c4572bbd4b6c754b5ecd818",
            "c9b6eca0c156b5f7b1eaf2b80dc14c141a5d40d8",
        ),
        (
            "--export-iris80-windows",
            "components/intel/mesa/iris82/windows.patch",
            "e387b5ade986722fa1a1c86ab7e02e472a8af73204312add98b39b3fa3cdca82",
            "2ad4eac727181e3d5ba5237a6107f377870c2402",
        ),
        (
            "--export-iris81-proof",
            "components/intel/mesa/iris82/proof.patch",
            "ccfe470a30de16832ded9080ab20feafa62410b1a694701ecc7f37e2a3f1e407",
            "a014685390ef49d0d69a757b07ab55ed28850548",
        ),
        (
            "--export-iris82-dispatch",
            "components/intel/mesa/iris82/dispatch.patch",
            "039b18f39086e01a9754a4be2b9b00a1a43441c0b29f2270d1f2efd0302d3f82",
            "88ae56069308747dc3244fade0f89356ceb6ccec",
        ),
        (
            "--export-iris86-fill",
            "components/intel/mesa/iris86/fill.patch",
            "61942644f4fa2af407a24bbe940b00e515dd9948049eb27a58d03fff3c33d162",
            "5b1f4357916725988aedc6bcf7570e76f7696166",
        ),
        (
            "--export-iris87-bindings",
            "components/intel/mesa/iris87/bindings.patch",
            "4b708f95bef8f055ac10649f13cdec802387e79752857f7a0dc52becd98b7f46",
            "a5fc23d576002fb632a8467203efd701bca2ef13",
        ),
        (
            "--export-iris88-spans",
            "components/intel/mesa/iris88/spans.patch",
            "5a5ee7a028d4966846c860b9dea57f87b3a9acbe055eb233ed130afb27d5e6e8",
            "2b516e7d6f8f56fd0e51cd40491568c1b260bf8d",
        ),
    ];
    let last = runtime.iter().position(|row| row.0 == mode)?;
    series.extend_from_slice(&runtime[..=last]);
    Some(series)
}

fn main() -> io::Result<()> {
    let usage = || {
        io::Error::other(
            "usage: replay MESA_REPO [--export|--export-extra|--export-byte|--export-highwater|--export-iris68-vk|--export-iris68|--export-iris68-cl|--export-iris68-rt|--export-iris69|--export-iris69-omm|--export-iris69-address|--export-iris69-legacy|--export-iris69-heap|--export-iris69-stencil|--export-iris69-sweep|--export-iris73-regions|--export-iris74-resident|--export-iris75-paging|--export-iris76-va64|--export-iris76-grid|--export-iris77-runtime|--export-iris77-robust|--export-iris78-logical|--export-iris79-paged|--export-iris80-windows|--export-iris81-proof|--export-iris82-dispatch|--export-iris86-fill|--export-iris87-bindings|--export-iris88-spans NEW_DIRECTORY]",
        )
    };
    let mut args = env::args_os().skip(1);
    let mesa = args.next().ok_or_else(usage)?;
    let (mode, destination) = match (args.next(), args.next(), args.next()) {
        (None, None, None) => (String::new(), None),
        (Some(flag), Some(dir), None) => (
            flag.into_string().map_err(|_| usage())?,
            Some(PathBuf::from(dir)),
        ),
        _ => return Err(usage()),
    };
    let vk_series = vk_plan(&mode);
    let vk68 = vk_series.is_some();
    let mut checkpoints = BTreeMap::from([(39, CLAUDE), (44, MERGED), (58, OPTIONAL)]);
    if !vk68 {
        checkpoints.insert(59, BYTE_TREE);
    }
    let sum = || {
        if cfg!(target_os = "macos") {
            let mut s = Command::new("shasum");
            s.args(["-a", "256"]);
            s
        } else {
            Command::new("sha256sum")
        }
    };
    let mut patches = Vec::new();
    for (manifest, digest, count) in [
        (SERIES, SHA, 44),
        (EXTRA, EXTRA_SHA, 58),
        (BYTE, BYTE_SHA, 59),
    ] {
        if vk68 && count == 59 {
            break;
        }
        check(
            run(sum().arg(manifest))?
                .split_whitespace()
                .next()
                .unwrap_or(""),
            digest,
        )?;
        run(sum().args(["-c", manifest]))?;
        let list = fs::read_to_string(manifest)?;
        for line in list.lines() {
            let (_, file) = line
                .split_once("  ")
                .ok_or_else(|| io::Error::other("invalid checksum record"))?;
            patches.push(fs::canonicalize(file)?);
        }
        check(&patches.len().to_string(), &count.to_string())?;
    }
    let mut append = |file: &str, sha: &str, tree: &'static str| -> io::Result<()> {
        check(
            run(sum().arg(file))?
                .split_whitespace()
                .next()
                .unwrap_or(""),
            sha,
        )?;
        patches.push(fs::canonicalize(file)?);
        checkpoints.insert(patches.len(), tree);
        Ok(())
    };
    match (mode.as_str(), vk_series) {
        ("" | "--export" | "--export-extra" | "--export-byte", None) => (),
        ("--export-highwater", None) => append(HIGHWATER, HIGHWATER_SHA, HIGHWATER_TREE)?,
        (_, Some(series)) => {
            for (_, path, sha, tree) in series {
                append(path, sha, tree)?;
            }
        }
        ("--export-iris68" | "--export-iris68-cl", None) => {
            append(GENERIC, GENERIC_SHA, GENERIC_TREE)?;
            append(LOOPS, LOOPS_SHA, GALLIUM68_TREE)?;
            if mode == "--export-iris68-cl" {
                append(NARROW, NARROW_SHA, NARROW_TREE)?;
            }
        }
        _ => return Err(usage()),
    }
    let export = destination.map(|path| {
        let count = match mode.as_str() {
            "--export" => 44,
            "--export-extra" => 58,
            _ => patches.len(),
        };
        (count, path)
    });
    let dir = env::temp_dir()
        .canonicalize()?
        .join(format!("iris67-{}", process::id()));
    fs::DirBuilder::new().mode(0o700).create(&dir)?;
    let temp = Scratch(dir);
    let objects = temp.0.join("objects");
    fs::create_dir(&objects)?;
    let repository = || {
        let mut g = Command::new("git");
        g.arg("-C").arg(&mesa);
        for key in [
            "GIT_INDEX_FILE",
            "GIT_DIR",
            "GIT_WORK_TREE",
            "GIT_COMMON_DIR",
            "GIT_OBJECT_DIRECTORY",
            "GIT_ALTERNATE_OBJECT_DIRECTORIES",
        ] {
            g.env_remove(key);
        }
        g
    };
    let original = run(repository().args([
        "rev-parse",
        "--path-format=absolute",
        "--git-path",
        "objects",
    ]))?;
    let git = || {
        let mut g = repository();
        g.env("GIT_INDEX_FILE", temp.0.join("index"))
            .env("GIT_OBJECT_DIRECTORY", &objects)
            .env("GIT_ALTERNATE_OBJECT_DIRECTORIES", &original);
        g
    };
    let tree = |expected| {
        check(&run(git().arg("write-tree"))?, expected)?;
        println!("verified {expected}");
        Ok::<_, io::Error>(())
    };
    run(git().args(["read-tree", BASE]))?;
    for (i, p) in patches.iter().enumerate() {
        run(git()
            .args(["apply", "--cached", "--whitespace=error-all"])
            .arg(p))?;
        if let Some(&expected) = checkpoints.get(&(i + 1)) {
            tree(expected)?;
        }
        if let Some((n, path)) = &export {
            if *n == i + 1 {
                fs::create_dir(path)?;
                let mut prefix = std::ffi::OsString::from("--prefix=");
                prefix.push(path.canonicalize()?);
                prefix.push("/");
                run(git().args(["checkout-index", "--all"]).arg(prefix))?;
            }
        }
    }
    for (index, p) in patches.iter().enumerate().rev() {
        run(git().args(["apply", "--cached", "-R"]).arg(p))?;
        if let Some(&expected) = checkpoints.get(&index) {
            tree(expected)?;
        }
    }
    tree(BASE)?;
    println!(
        "IRIS67_REPLAY_PASS 44 integrated and {} experimental patches forward and reverse",
        patches.len() - 44
    );
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn host_spans_are_opt_in_only() {
        let mut plan = vk_plan("--export-iris88-spans").unwrap();
        assert_eq!(plan.pop().unwrap().1, "components/intel/mesa/iris88/spans.patch");
        assert_eq!(plan, vk_plan("--export-iris87-bindings").unwrap());
    }
    #[test]
    fn empty_bindings_extend_only_the_fill_experiment() {
        let mut plan = vk_plan("--export-iris87-bindings").unwrap();
        assert_eq!(
            plan.pop().unwrap().1,
            "components/intel/mesa/iris87/bindings.patch"
        );
        assert_eq!(plan, vk_plan("--export-iris86-fill").unwrap());
    }
    #[test]
    fn adjacent_fills_are_opt_in_after_dispatch() {
        let mut fill = vk_plan("--export-iris86-fill").unwrap();
        assert_eq!(
            fill.pop().unwrap().1,
            "components/intel/mesa/iris86/fill.patch"
        );
        assert_eq!(fill, vk_plan("--export-iris82-dispatch").unwrap());
    }

    #[test]
    fn automatic_dispatch_extends_only_runtime() {
        let runtime = vk_plan("--export-iris77-runtime").unwrap();
        let automatic = vk_plan("--export-iris82-dispatch").unwrap();
        assert!(automatic.starts_with(&runtime));
        assert_eq!(automatic.len(), runtime.len() + 5);
        assert!(!automatic.iter().any(|row| row.1 == ROBUST_GRID));
        for (i, step) in automatic.iter().enumerate() {
            assert_eq!(vk_plan(step.0).unwrap(), &automatic[..=i]);
        }
    }
    #[test]
    fn runtime_and_robust_are_siblings() {
        let grid = vk_plan("--export-iris76-grid").unwrap();
        assert_eq!(grid.len(), 14);
        assert_eq!(grid.last().unwrap().3, GRID_TREE);
        for expected in [
            (
                "--export-iris77-runtime",
                RUNTIME_GRID,
                RUNTIME_GRID_SHA,
                RUNTIME_GRID_TREE,
            ),
            (
                "--export-iris77-robust",
                ROBUST_GRID,
                ROBUST_GRID_SHA,
                ROBUST_GRID_TREE,
            ),
        ] {
            let mut plan = vk_plan(expected.0).unwrap();
            assert_eq!(plan.pop(), Some(expected));
            assert_eq!(plan, grid);
        }
        assert_ne!(RUNTIME_GRID_TREE, ROBUST_GRID_TREE);
        assert_ne!(RUNTIME_GRID, ROBUST_GRID);
    }

    #[test]
    fn earlier_exports_keep_their_exact_prefix() {
        let grid = vk_plan("--export-iris76-grid").unwrap();
        for (index, row) in grid.iter().enumerate() {
            assert_eq!(vk_plan(row.0).unwrap(), &grid[..=index]);
        }
        for flag in [
            "",
            "--export",
            "--export-byte",
            "--export-extra",
            "--export-highwater",
            "--export-iris68",
            "--export-iris68-cl",
            "--export-iris77",
            "--export-iris77-both",
        ] {
            assert!(vk_plan(flag).is_none());
        }
    }
}
