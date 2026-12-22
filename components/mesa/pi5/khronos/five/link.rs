// SPDX-License-Identifier: MIT
// For the pinned glcts text QPA format and these selections only.
use std::{
    collections::{BTreeMap, BTreeSet},
    env, fs,
    process::ExitCode,
};

fn cases(api: &str) -> Option<Vec<String>> {
    if let Some(id) = api.strip_prefix("zink-") {
        return match id {
            "g26" | "stages" | "contract-gl" | "contract-es" | "tess-gl" | "tess-es" => cases(id),
            _ => None,
        };
    }
    if api == "software-g26" {
        return Some(
            cases("g26")?
                .into_iter()
                .map(|name| name.replacen("KHR-GL46.", "KHR-GL45.", 1))
                .collect(),
        );
    }
    let (prefix, data, count) = match api {
        "g26" => ("KHR-GL4", include_str!("g26.txt"), 5),
        "stages" => ("KHR-GL46.", include_str!("stages.txt"), 5),
        "contract-gl" => ("KHR-GL46.", include_str!("contract-gl.txt"), 23),
        "contract-es" => ("KHR-GLES32.", include_str!("contract-es.txt"), 11),
        "tess-gl" => ("KHR-GL46.", include_str!("tess/tess-gl.txt"), 31),
        "tess-es" => ("KHR-GLES32.", include_str!("tess/tess-es.txt"), 3),
        "gl46" => ("KHR-GL46.", include_str!("link-cases.txt"), 31),
        "es32" => ("KHR-GLES32.core.", include_str!("link-cases.txt"), 31),
        _ => return None,
    };
    let list: Vec<_> = data
        .lines()
        .map(|s| match api {
            "gl46" | "es32" => format!("{prefix}{s}"),
            _ => s.to_owned(),
        })
        .collect();
    (list.len() == count
        && list
            .iter()
            .all(|s| s.starts_with(prefix) && s.len() > prefix.len())
        && list.iter().collect::<BTreeSet<_>>().len() == count)
        .then_some(list)
}

const RELEASE: &str = concat!(
    "#sessionInfo releaseName 6343a79c01cdd888ac292a9288dc8daaa1dac210\n",
    "#sessionInfo releaseId 0x6343a79c\n",
    "#sessionInfo targetName \"Surfaceless\"\n",
    "#sessionInfo logFormatVersion \"0.3.4\"\n",
);
const DEVICE: &str = concat!(
    "#sessionInfo vendor \"Broadcom\"\n",
    "#sessionInfo renderer \"V3D 7.1.10.2\"\n"
);

const SOFTWARE: &str = concat!(
    "#sessionInfo vendor \"Mesa\"\n",
    "#sessionInfo renderer \"llvmpipe (LLVM 19.1.7, 128 bits)\"\n"
);

const ZINK: &str = concat!(
    "#sessionInfo vendor \"Mesa\"\n",
    "#sessionInfo renderer \"zink Vulkan 1.4(llvmpipe (LLVM 19.1.7, 128 bits) (MESA_LLVMPIPE))\"\n"
);

fn audit(api: &str, text: &str) -> Option<BTreeMap<String, usize>> {
    let list = cases(api)?;
    let profile = if api == "software-g26" {
        SOFTWARE
    } else if api.starts_with("zink-") {
        ZINK
    } else {
        DEVICE
    };
    let (params, body) = text
        .strip_prefix(RELEASE)?
        .strip_prefix(profile)?
        .split_once("\n\n#beginSession\n")?;
    if params.contains('\n')
        || !params.starts_with("#sessionInfo commandLineParameters \"")
        || !params.ends_with('"')
    {
        return None;
    }
    let body = body.strip_suffix("#endSession\n")?;
    let mut pending: BTreeSet<_> = list.iter().map(String::as_str).collect();
    let mut counts = BTreeMap::new();
    let mut lines = body.lines().filter(|x| !x.is_empty());
    while let Some(header) = lines.next() {
        if header.starts_with("Run took ") && header.ends_with(" seconds") {
            if lines.next().is_some() {
                return None;
            }
            break;
        }
        let name = header.strip_prefix("#beginTestCaseResult ")?;
        if !pending.remove(name) || lines.next()? != "<?xml version=\"1.0\" encoding=\"UTF-8\"?>" {
            return None;
        }
        if lines.next()?
            != format!(
                "<TestCaseResult CasePath=\"{name}\" Version=\"0.3.4\" CaseType=\"SelfValidate\">"
            )
        {
            return None;
        }
        let code = loop {
            let item = lines.next()?.trim_start();
            if [
                "#endTestCase",
                "#terminate",
                "#endSession",
                "#begin",
                "#sessionInfo",
            ]
            .iter()
            .any(|prefix| item.starts_with(prefix))
            {
                return None;
            }
            if item.starts_with("</TestCaseResult") || item.starts_with("<TestCaseResult") {
                return None;
            }
            if item.starts_with("<Result ") {
                let (status, message) = item
                    .strip_prefix("<Result StatusCode=\"")?
                    .split_once("\">")?;
                if (status == "Pass" && message != "Pass</Result>")
                    || !item.ends_with("</Result>")
                    || !matches!(
                        status,
                        "Pass"
                            | "Fail"
                            | "NotSupported"
                            | "InternalError"
                            | "QualityWarning"
                            | "CompatibilityWarning"
                            | "Waiver"
                            | "ResourceError"
                            | "Timeout"
                    )
                {
                    return None;
                }
                break status;
            }
        };
        if lines.next()? != "</TestCaseResult>" || lines.next()? != "#endTestCaseResult" {
            return None;
        }
        if code != "Pass" {
            eprintln!("{name} {code}");
        }
        *counts.entry(code.to_string()).or_default() += 1;
    }
    pending.is_empty().then_some(counts)
}

fn run() -> Option<bool> {
    let args: Vec<_> = env::args().skip(1).collect();
    let list = cases(args.first()?)?;
    if args.len() == 1 {
        println!("{}", list.join("\n"));
        return Some(true);
    }
    if args.len() != 2 {
        return None;
    }
    let counts = audit(&args[0], &fs::read_to_string(&args[1]).ok()?)?;
    let label = match args[0].as_str() {
        "stages" => "GL46_REPLAY",
        "g26" => "HISTORICAL_REPLAY",
        "software-g26" => "SOFTWARE_ONLY",
        name if name.starts_with("zink-") => "ZINK_SOFTWARE_ONLY",
        "contract-gl" | "contract-es" => "OFFLINE_CONTRACT",
        "tess-gl" | "tess-es" => "OFFLINE_TESSELLATION",
        _ => "OFFLINE_LINK",
    };
    println!("{label} {} {counts:?}", args[0]);
    Some(counts.get("Pass") == Some(&list.len()))
}
fn main() -> ExitCode {
    match run() {
        Some(true) => ExitCode::SUCCESS,
        Some(false) => ExitCode::FAILURE,
        None => {
            eprintln!("LINK_RECEIPT_INVALID");
            ExitCode::from(2)
        }
    }
}
#[test]
fn faults() {
    let historical = cases("g26").unwrap();
    for (index, name) in cases("stages").unwrap().iter().enumerate() {
        let original = if index == 0 {
            name.clone()
        } else {
            name.replacen("KHR-GL46.", "KHR-GL40.", 1)
        };
        assert_eq!(original, historical[index]);
    }
    for profile in [
        "gl46",
        "es32",
        "g26",
        "stages",
        "contract-gl",
        "contract-es",
        "tess-gl",
        "tess-es",
    ] {
        let list = cases(profile).unwrap();
        let mut text = format!(
            "{RELEASE}{DEVICE}#sessionInfo commandLineParameters \"test\"\n\n#beginSession\n"
        );
        for name in &list {
            text+=&format!("#beginTestCaseResult {name}\n<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<TestCaseResult CasePath=\"{name}\" Version=\"0.3.4\" CaseType=\"SelfValidate\">\n <Result StatusCode=\"Pass\">Pass</Result>\n</TestCaseResult>\n#endTestCaseResult\n");
        }
        text += "#endSession\n";
        assert_eq!(audit(profile, &text).unwrap()["Pass"], list.len());
        let zink = text.replace(DEVICE, ZINK);
        let alternate = format!("zink-{profile}");
        assert!(audit(profile, &zink).is_none());
        assert!(audit(&alternate, &text).is_none());
        assert!(audit("software-g26", &zink).is_none());
        assert_eq!(
            audit(&alternate, &zink).is_some(),
            matches!(
                profile,
                "g26" | "stages" | "contract-gl" | "contract-es" | "tess-gl" | "tess-es"
            )
        );
        let sw = text.replace(DEVICE, SOFTWARE).replace(
            "KHR-GL46.cull_distance.coverage",
            "KHR-GL45.cull_distance.coverage",
        );
        assert!(audit(profile, &sw).is_none());
        assert!(audit("software-g26", &sw.replace(SOFTWARE, DEVICE)).is_none());
        assert!(audit("software-g26", &text).is_none());
        assert_eq!(audit("software-g26", &sw).is_some(), profile == "g26");
        for code in ["Fail", "NotSupported", "InternalError"] {
            let changed = text.replacen("Pass", code, 1);
            assert_eq!(audit(profile, &changed).unwrap()[code], 1);
        }
        for bad in [
            text.replace(&list[0], &list[1]),
            text.replacen(&list[0], &list[1], 1),
            text.replace("Broadcom", "other"),
            text.replace(">Pass</Result>", ">Fail</Result>"),
            text.replacen("#endTestCaseResult", "#terminateTestCaseResult", 1),
            text.replace("#endSession", ""),
            text.replacen("Pass", "Unknown", 1),
        ] {
            assert!(audit(profile, &bad).is_none());
        }
    }
}
