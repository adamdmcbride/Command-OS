// SPDX-License-Identifier: MIT
// Inventory only. An extension string does not establish functional support.
use std::{
    collections::{BTreeMap as Map, BTreeSet as Set},
    env, fs,
};

type Table = Map<(String, String), String>;
fn parse(api: &str, input: &str, bits: &Set<String>) -> Result<Table, String> {
    let mut names = Table::new();
    let mut seen = Set::new();
    let mut done = false;
    let mut ext_count = 0;
    let mut platform_count = None;
    let mut platforms = 0;
    let mut egl_sets = Set::new();
    for (i, line) in input.lines().enumerate() {
        let f = line.split('\t').collect::<Vec<_>>();
        let bad = || format!("invalid {api} inventory at line {}", i + 1);
        if done
            || f.len() != 4
            || f[2].is_empty()
            || !f[2]
                .bytes()
                .all(|b| b.is_ascii_alphanumeric() || b"._-".contains(&b))
        {
            return Err(bad());
        }
        let (scope, kind, key, value) = (f[0], f[1], f[2], f[3]);
        if kind == "end" {
            if key != api || scope != api || value != i.to_string() {
                return Err(bad());
            }
            done = true;
            continue;
        }
        let num = value.parse::<u64>().map_err(|_| bad())?;
        if !seen.insert((scope, kind, key, value)) {
            return Err(bad());
        }
        if scope == "egl" && matches!(api, "gl" | "gles2") {
            if !matches!(kind, "client" | "display") || !key.starts_with("EGL_") || num != 1 {
                return Err(bad());
            }
            egl_sets.insert(kind);
            names.insert(("egl".into(), key.into()), "listed".into());
            continue;
        }
        if scope != api {
            return Err(bad());
        }
        match kind {
            "platform" if api == "opencl" && num == 1 && key.starts_with("cl_") => {
                platforms += 1;
                names.insert((api.into(), key.into()), "listed".into());
            }
            "property" if api == "opencl" && key == "CL_PLATFORM_EXTENSION_COUNT" => {
                if platform_count.replace(num).is_some() {
                    return Err(bad());
                }
            }
            "extension" => {
                let prefix = match api {
                    "gl" | "gles2" => "GL_",
                    "vulkan" => "VK_",
                    "opencl" => "cl_",
                    _ => return Err(bad()),
                };
                if !key.starts_with(prefix) || num != 1 {
                    return Err(bad());
                }
                names.insert((api.into(), key.into()), "listed".into());
                ext_count += 1;
            }
            "bit" if api == "vulkan" && bits.contains(key) && num <= 1 => {
                if names
                    .insert(
                        (api.into(), key.into()),
                        if num == 1 { "supported" } else { "unsupported" }.into(),
                    )
                    .is_some()
                {
                    return Err(bad());
                }
            }
            "language" | "il" | "property" if api == "opencl" => (),
            _ => return Err(bad()),
        }
    }
    if !done
        || !input.ends_with('\n')
        || ext_count == 0
        || (api == "opencl" && platform_count != Some(platforms))
        || (api == "vulkan"
            && !bits
                .iter()
                .all(|k| names.contains_key(&(api.into(), k.clone()))))
        || (matches!(api, "gl" | "gles2") && egl_sets.len() != 2)
    {
        return Err(format!("incomplete {api} inventory"));
    }
    Ok(names)
}
fn main() -> Result<(), String> {
    let a = env::args().collect::<Vec<_>>();
    if a.len() != 4 || !matches!(a[2].as_str(), "gl" | "gles2" | "opencl" | "vulkan") {
        return Err("usage: compare catalog.tsv gl|gles2|opencl|vulkan capture.tsv".into());
    }
    let read = |p: &str| fs::read_to_string(p).map_err(|e| e.to_string());
    let catalog = read(&a[1])?;
    let api = &a[2];
    let mut keys = Map::new();
    let mut bits = Set::new();
    for r in catalog.lines().skip(1) {
        let f = r.split('\t').collect::<Vec<_>>();
        if f.len() != 6 {
            return Err("catalog schema".into());
        }
        if f[0] != api && !(matches!(api.as_str(), "gl" | "gles2") && f[0] == "egl") {
            continue;
        }
        if f[1] == "bit" {
            bits.insert(f[3].to_string());
        }
        if matches!(f[1], "extension" | "bit") {
            keys.insert((f[0].to_owned(), f[3].to_owned()), (f[1], f[5]));
        }
    }
    if keys.is_empty() || (api == "vulkan" && bits.len() != 150) {
        return Err("registry incomplete".into());
    }
    let mut data = parse(api, &read(&a[3])?, &bits)?;
    println!("api\tkind\tname\tdiscovery\tmetadata");
    for ((scope, name), (kind, meta)) in keys {
        let status = data
            .remove(&(scope.clone(), name.clone()))
            .unwrap_or_else(|| "unlisted".into());
        println!("{scope}\t{kind}\t{name}\t{status}\t{meta}");
    }
    for ((scope, name), _) in data {
        println!("{scope}\textension\t{name}\toutside_catalog\t");
    }
    Ok(())
}
#[test]
fn malformed() {
    let bits = Set::from(["v10.geometryShader".to_string()]);
    let ok="vulkan\textension\tVK_KHR_surface\t1\nvulkan\tbit\tv10.geometryShader\t0\nvulkan\tend\tvulkan\t2\n";
    assert_eq!(parse("vulkan", ok, &bits).unwrap().len(), 2);
    for broken in [
        ok.replace("Shader\t0", "Shader\t2"),
        ok.replace("Shader", "Fake"),
        ok.replace("end", "error"),
        ok.replace("vulkan\t2", "vulkan\t1"),
        ok.repeat(2),
        ok.trim().to_string(),
        "vulkan\textension\tVK_KHR_surface\t1\nvulkan\tend\tvulkan\t1\n".into(),
    ] {
        assert!(parse("vulkan", &broken, &bits).is_err());
    }
}
