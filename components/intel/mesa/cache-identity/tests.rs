// SPDX-License-Identifier: MIT
use super::*;

#[test]
fn archived_profile_keys_remain_distinct() {
    let mut profiles = std::collections::BTreeSet::new();
    let mut keys = std::collections::BTreeSet::new();
    let gl_build = sha256::hash(include_bytes!("../iris67/BUILD58.sha256"));
    for line in include_str!("profiles.tsv").lines().skip(1) {
        let fields: Vec<_> = line.split('\t').collect();
        let [abi, backend, profile, entry, gl, expected] = fields[..] else {
            panic!("profile shape")
        };
        assert!(matches!(abi, "x86_64" | "i686"));
        assert!(profiles.insert((abi, backend, profile)));
        let (build, settings) = match (backend, profile) {
            ("crocus", "a") => (gl_build.as_str(), BTreeMap::new()),
            ("crocus", "b") => (gl_build.as_str(), BTreeMap::from([("MESA_DEBUG", "flush")])),
            ("hasvk", "a") => (
                "5edae0616c3b46a5a16dfe4f5f1e8b3e44f48d95",
                BTreeMap::from([("HASVK_HSW_GRID_LANES", "1024")]),
            ),
            ("hasvk", "b") => (
                "6a728cab7bfef6b9e5beddd43270693bbdf42cda",
                BTreeMap::from([("HASVK_HSW_ROBUST_GRID", "1")]),
            ),
            _ => panic!("profile name"),
        };
        let backend_hash = if backend == "hasvk" {
            assert_eq!(gl, "-");
            ""
        } else {
            gl
        };
        let digest = key(
            &[
                abi,
                backend,
                "project4",
                build,
                "native",
                entry,
                backend_hash,
            ],
            &settings,
        );
        assert_eq!(expected, format!("intel-v1/{abi}/{backend}/{digest}"));
        assert!(keys.insert(digest));
    }
    assert_eq!(keys.len(), 8);
}

fn header(abi: &str) -> [u8; 20] {
    let mut h = [0; 20];
    h[..7].copy_from_slice(if abi == "i686" {
        b"\x7fELF\x01\x01\x01"
    } else {
        b"\x7fELF\x02\x01\x01"
    });
    h[16] = 3;
    h[18] = if abi == "i686" { 3 } else { 62 };
    h
}

#[test]
fn distinguish_class_machine_and_object_type() {
    for (abi, other) in [("i686", "x86_64"), ("x86_64", "i686")] {
        let h = header(abi);
        assert!(verify_elf(&h, abi).is_ok());
        assert!(verify_elf(&h, other).is_err());
        for pos in [0, 4, 5, 6, 16, 17, 18, 19] {
            let mut bad = h;
            bad[pos] ^= 1;
            assert!(verify_elf(&bad, abi).is_err());
        }
    }
    assert!(verify_elf(&header("x86_64"), "aarch64").is_err());
}

#[test]
fn every_identity_field_affects_the_key() {
    let a = [
        "x86_64", "crocus", "game", "build", "runtime", "dri", "gallium",
    ];
    let empty = BTreeMap::new();
    let first = key(&a, &empty);
    for j in 0..a.len() {
        let mut b = a;
        b[j] = "changed";
        assert_ne!(key(&b, &empty), first);
    }
    assert_eq!(key(&a, &empty), first);
    assert_ne!(key(&["ab", "c"], &empty), key(&["a", "bc"], &empty));
}

#[test]
fn settings_are_sorted_but_not_discarded() {
    let a = ["HASVK_HSW_REGION_BITS=26".into(), "HASVK_HSW_VA64=1".into()];
    let mut b = a.clone();
    b.reverse();
    let a = flags(&a).unwrap();
    assert_eq!(key(&[], &a), key(&[], &flags(&b).unwrap()));
    assert_ne!(key(&[], &a), key(&[], &BTreeMap::new()));
    b[0] = "HASVK_HSW_VA64=0".into();
    assert_ne!(key(&[], &a), key(&[], &flags(&b).unwrap()));
    for bad in [
        vec!["A=1".into(), "A=0".into()],
        vec!["=abc".into()],
        vec!["A".into()],
    ] {
        assert!(flags(&bad).is_err());
    }
}

#[test]
fn no_driver_is_selected_implicitly() {
    for bad in [
        "x86_64 app build runtime",
        "x86_64 app build runtime --",
        "i686 app build runtime -- crocus libdri.so digest",
        "x86_64 app build runtime -- unknown a b",
        "x86_64 app build runtime -- hasvk a b c",
    ] {
        assert!(record(
            &bad.split_whitespace()
                .map(str::to_owned)
                .collect::<Vec<_>>()
        )
        .is_err());
    }
}

#[test]
fn probe_binds_dri_and_gallium_and_rejects_stale_digests() {
    let root = env::temp_dir().join(format!("iris-identity-test-{}", std::process::id()));
    std::fs::create_dir(&root).unwrap();
    let write = |name: &str, body: u8| {
        let mut bytes = header("x86_64").to_vec();
        bytes.extend_from_slice(&[body; 128]);
        let p = root.join(name);
        std::fs::write(&p, &bytes).unwrap();
        [p.to_string_lossy().into_owned(), sha256::hash(&bytes)]
    };
    let dri = write("frontend", 1);
    let make = |gallium: [String; 2]| {
        let mut argv = [
            "x86_64",
            "../../app",
            "test-build",
            "native",
            "--",
            "crocus",
        ]
        .map(str::to_owned)
        .to_vec();
        argv.extend(dri.clone());
        argv.extend(gallium);
        record(&argv)
    };
    let a = write("backend", 2);
    let first = make(a.clone()).unwrap();
    assert!(!first.contains(".."));
    assert!(make(dri.clone()).is_err());
    let b = write("backend", 3);
    assert!(make(a).is_err());
    assert_ne!(make(b).unwrap(), first);
    assert_eq!(make(write("elsewhere", 2)).unwrap(), first);
    std::fs::remove_dir_all(root).unwrap();
}
