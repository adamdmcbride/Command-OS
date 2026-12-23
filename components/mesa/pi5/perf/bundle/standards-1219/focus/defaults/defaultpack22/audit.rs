// SPDX-License-Identifier: MIT
// Compare application discovery with the pinned offline inventory.
use std::{collections::BTreeSet, env, fs, path::Path};
fn table(text: &str, api: &str) -> BTreeSet<String> {
    let mut result = BTreeSet::new();
    let mut ended = false;
    for line in text.lines() {
        let row: Vec<_> = line.split('\t').collect();
        assert!(!ended && row.len() == 4);
        let n = row[3].parse::<u64>().unwrap();
        if row[1] == "end" {
            assert_eq!((row[0], row[2], n), (api, api, result.len() as u64));
            ended = true;
            continue;
        }
        assert!(row[0] == api || (row[0] == "egl" && matches!(api, "gl" | "gles2")));
        assert!(result.insert(line.into()));
    }
    assert!(ended && !result.is_empty());
    result
}
fn main() {
    let dir = env::args().nth(1).unwrap();
    let dir = Path::new(&dir);
    let read = |n: &str| fs::read_to_string(dir.join(n)).unwrap();
    for (name, api) in [
        ("gl", "gl"),
        ("gles2", "gles2"),
        ("cl", "opencl"),
        ("vk", "vulkan"),
        ("extra", "vulkan"),
    ] {
        let get = |label: &str| table(&read(&format!("{label}-{name}.out")), api);
        let before = get("before");
        let after = get("after");
        assert_eq!(get("rollback"), before);
        assert_eq!(get("repeat"), after);
        let mut expected = before.clone();
        match name {
            "extra" => {
                for key in [
                    "VK_EXT_extended_dynamic_state2.VkPhysicalDeviceExtendedDynamicState2FeaturesEXT.extendedDynamicState2PatchControlPoints",
                    "VK_EXT_extended_dynamic_state3.VkPhysicalDeviceExtendedDynamicState3FeaturesEXT.extendedDynamicState3TessellationDomainOrigin",
                ] {
                    assert!(expected.remove(&format!("vulkan\tfield\t{key}\t0")));
                    assert!(expected.insert(format!("vulkan\tfield\t{key}\t1")));
                }
            }
            "cl" => {
                assert!(expected.remove("opencl\tproperty\tCL_PLATFORM_EXTENSION_COUNT\t61"));
                assert!(expected.insert("opencl\tproperty\tCL_PLATFORM_EXTENSION_COUNT\t63".into()));
                for key in ["cl_ext_migrate_memobject", "cl_ext_image_requirements_info"] {
                    for scope in ["extension", "platform"] {
                        assert!(expected.insert(format!("opencl\t{scope}\t{key}\t1")));
                    }
                }
            }
            "gles2" => {
                for key in ["GL_EXT_draw_transform_feedback", "GL_EXT_shader_texture_samples"] {
                    assert!(expected.insert(format!("gles2\textension\t{key}\t1")));
                }
            }
            "gl" | "vk" => {}
            _ => unreachable!(),
        }
        assert_eq!(expected, after, "{name}: unreviewed feature change");
        println!("{name} before={} after={}", before.len(), after.len());
        for added in after.difference(&before) {
            println!("+ {added}");
        }
        if name == "extra" {
            for (k, n) in [("bit", 150), ("field", 157)] {
                let fields: Vec<_> = after
                    .iter()
                    .filter(|s| s.split('\t').nth(1) == Some(k))
                    .collect();
                assert_eq!(fields.len(), n);
                println!(
                    "{k} on={} off={}",
                    fields.iter().filter(|s| s.ends_with("\t1")).count(),
                    fields.iter().filter(|s| s.ends_with("\t0")).count()
                );
            }
        }
    }
    for (name, control) in [("after", "repeat"), ("before", "rollback")] {
        assert_eq!(
            read(&format!("{name}.lookup")),
            read(&format!("{control}.lookup"))
        );
    }
    println!("INVENTORY_REPLAY_OK");
    let expected = concat!(
        "LOOKUP egl resolved=44 required=44\n",
        "LOOKUP gl resolved=657 required=657\n",
        "LOOKUP gles2 resolved=358 required=358\n",
        "LOOKUP opencl resolved=115 required=115\n",
        "LOOKUP vulkan resolved=234 required=234\n"
    );
    let previous = format!(
        "ABSENT opencl clGetKernelSuggestedLocalWorkSize\n{}",
        expected.replace("resolved=115", "resolved=114")
    );
    for label in ["before", "after", "repeat", "rollback"] {
        assert_eq!(read(&format!("{label}.lookup")), previous);
    }
    assert_eq!(read("khr-lookup.out"), expected);
    assert_eq!(read("integrated.lookup"), expected);
    assert!(read("khr-local.out")
        .ends_with("LOCAL_SIZE_PASS core=3 alias=3 rejections=2 submissions=0\n"));
    for label in ["after", "repeat", "integrated"] {
        assert!(read(&format!("{label}-siblings.out")).ends_with(
            "SIBLINGS_PASS mode=updated bindings=6 images=2 rejects=16 reads=0 bytes=0\n"
        ));
        for api in ["gl", "es", "cl", "vk"] {
            let data = read(&format!("{label}-discovery-{api}.out"));
            assert!(
                data.starts_with("OFFLINE_ONLY\n")
                    && data.ends_with(&format!("DISCOVERY_OK api={api}\n"))
            );
            assert_eq!(data, read(&format!("after-discovery-{api}.out")));
        }
        for api in ["gl", "gles2", "vk", "extra", "cl"] {
            assert_eq!(
                read(&format!("{label}-{api}.out")),
                read(&format!("after-{api}.out"))
            );
        }
    }
    println!("LOOKUP_PASS 1408 normal guest gap reproduced then resolved");
}
