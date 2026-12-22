// SPDX-License-Identifier: MIT
// Compare final QPU disassembly, not intermediate compiler dumps.
use std::{env, fs, path::Path};

type Code = Vec<Vec<u64>>;

fn shaders(log: &str, candidate: bool) -> Option<Code> {
    let mut programs = vec![];
    let mut words = vec![];
    let mut writes = [0usize; 3];
    let mut needed = vec![
        ("1", "FRAGMENT", 0),
        ("1", "VERTEX", 1),
        ("1", "VERTEX_BIN", 0),
    ];
    if candidate {
        needed.extend([("1", "VERTEX", 0), ("1", "VERTEX_BIN", 1)]);
    }
    needed.extend([
        ("4", "FRAGMENT", 0),
        ("4", "GEOMETRY", 1),
        ("4", "GEOMETRY_BIN", 0),
        ("4", "VERTEX", 1),
        ("4", "VERTEX_BIN", 0),
    ]);
    if candidate {
        needed.extend([
            ("4", "GEOMETRY", 0),
            ("4", "GEOMETRY_BIN", 1),
            ("4", "VERTEX", 0),
            ("4", "VERTEX_BIN", 1),
        ]);
    }
    let mut lines = log.lines();
    if lines.next()? != "MESA: error: Unknown DRM_IOCTL_V3D_GET_PARAM 4096" {
        return None;
    }
    for line in lines {
        if let Some(code) = line.strip_prefix("MESA: info: 0x") {
            let (hex, ops) = code.split_once(' ')?;
            if hex.len() != 16 {
                return None;
            }
            words.push(u64::from_str_radix(hex, 16).ok()?);
            for (idx, op) in [" tmuau,", " tmua,", " tmud,"].iter().enumerate() {
                writes[idx] += ops.matches(op).count();
            }
        } else if line.starts_with("MESA: info: SHADER-DB-") {
            let (id, stage, count) = needed.get(programs.len())?;
            if words.is_empty()
                || writes != [*count; 3]
                || !line.contains(" 0:0 spills:fills,")
                || !line.starts_with(&format!(
                    "MESA: info: SHADER-DB-GLSL{id} - MESA_SHADER_{stage} shader: {} inst,",
                    words.len()
                ))
            {
                return None;
            }
            programs.push(std::mem::take(&mut words));
            writes = [0; 3];
        } else if line.starts_with("MESA: error:") || line.starts_with("MESA: warning:") {
            return None;
        }
    }
    (words.is_empty() && programs.len() == needed.len()).then_some(programs)
}

fn main() {
    let root = env::args_os().nth(1).unwrap();
    for (api,identity) in [("gl","gl46 renderer=V3D 7.1.10.2 version=4.6 (Core Profile) Mesa 27.0.0-devel (git-5040b58efe) glsl=4.60"),
        ("es","es32 renderer=V3D 7.1.10.2 version=OpenGL ES 3.2 Mesa 27.0.0-devel (git-5040b58efe) glsl=OpenGL ES GLSL ES 3.20")] {
        let read=|arm:&str,test:&str,suffix:&str|fs::read_to_string(
            Path::new(&root).join(format!("{arm}.{test}.{api}.{suffix}"))).unwrap();
        let mut out=format!("CONTEXT compile {identity}\n");
        for n in 0..121 {
            out+=&format!("SUBMITTED {} gs={} discard={}\n",n+1,u8::from(n%8>=4),u8::from(matches!(n%4,1|2)));
        }
        out+="COMPILE_ONLY_PASS\n";
        let prior=read("base","prior","stats");
        assert_eq!(prior.lines().count(),967);
        for arm in ["base","candidate","reverse"] {
            assert_eq!(read(arm,"stores","out"),out);
            assert!(read(arm,"prior","stats")==prior);
            assert!(read(arm,"prior","out")==read("base","prior","out"));
        }
        let before=read("base","stores","err");
        let after=read("candidate","stores","err");
        assert!(before==read("reverse","stores","err"));
        let control=shaders(&before,false).unwrap();
        let patched=shaders(&after,true).unwrap();
        for (old,new) in [0,1,2,5,6,7,8,9].iter().enumerate(){
            assert_eq!(control[old],patched[*new]);
        }
        assert!(shaders(&before,true).is_none());
        for op in [" tmuau,", " tmua,", " tmud,"] {
            assert!(shaders(&after.replace(op," missing,"),true).is_none());
        }
        println!("{api} 8 original programs exact, 6 discard programs, 967 unchanged control rows");
    }
}
