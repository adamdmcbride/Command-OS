//! Bounded check of the desktop's existing PipeWire graph. Check services before use.
use std::env;
use std::io::Write;
use std::os::unix::fs::FileTypeExt;
use std::path::Path;
use std::process::{Command, ExitCode, Stdio};

type Result<T> = std::result::Result<T, String>;

fn client(program: &str, args: &[&str]) -> Command {
    let mut cmd = Command::new("/usr/bin/timeout");
    cmd.args(["--kill-after=1s", "4s", program])
        .args(args)
        .env("LC_ALL", "C")
        .env("PIPEWIRE_RUNTIME_DIR", "/run/user/1000")
        .env("PIPEWIRE_REMOTE", "pipewire-0")
        .env("PULSE_SERVER", "unix:/run/user/1000/pulse/native");
    cmd
}

fn query(program: &str, args: &[&str]) -> Result<String> {
    let output = client(program, args)
        .output()
        .map_err(|e| format!("{program}: {e}"))?;
    if !output.status.success() {
        return Err(format!("{program} {}", output.status));
    }
    String::from_utf8(output.stdout).map_err(|_| format!("invalid output from {program}"))
}

fn playback(serial: &str) -> Result<()> {
    if !serial.parse::<u64>().is_ok_and(|s| s > 0) {
        return Err("invalid PipeWire serial".into());
    }
    let mut child = client(
        "/usr/bin/pw-play",
        &[
            "--target",
            serial,
            "--raw",
            "--format",
            "s16",
            "--rate",
            "48000",
            "--channels",
            "2",
            "-",
        ],
    )
    .stdin(Stdio::piped())
    .spawn()
    .map_err(|e| e.to_string())?;
    // One second of stereo silence. EOF lets pw-play drain the stream normally.
    let written = child
        .stdin
        .take()
        .unwrap()
        .write_all(&vec![0; 48000 * 2 * 2]);
    let status = child.wait().map_err(|e| e.to_string())?;
    if !status.success() || written.is_err() {
        return Err(format!("silent PipeWire stream failed ({status})"));
    }
    Ok(())
}

fn property<'a>(node: &'a str, key: &str) -> Option<&'a str> {
    node.lines().find_map(|line| {
        let (k, v) = line
            .trim()
            .trim_start_matches('*')
            .trim()
            .split_once(" = ")?;
        (k == key).then_some(v.trim_matches('"'))
    })
}

fn physical_sink<'a>(node: &'a str, pulse: &str) -> Result<&'a str> {
    let name = property(node, "node.name").ok_or("missing node name")?;
    if property(node, "media.class") != Some("Audio/Sink") || name.is_empty() {
        return Err("default is not an audio sink".into());
    }
    if matches!(property(node, "node.virtual"), Some("true" | "1"))
        || property(node, "factory.name") == Some("support.null-audio-sink")
        || name == "auto_null"
    {
        return Err("virtual output, physical routing unverified".into());
    }
    if pulse.trim() != name {
        return Err("Pulse and PipeWire defaults disagree".into());
    }
    if !(name.starts_with("alsa_output.") || name.starts_with("bluez_output.")) {
        return Err("unrecognized audio route, inspect the graph".into());
    }
    Ok(name)
}

fn volume_ok(volume: &str) -> bool {
    volume
        .strip_prefix("Volume: ")
        .and_then(|v| v.trim().parse::<f32>().ok())
        .is_some_and(|v| v.is_finite() && v > 0.0)
}

// The Pi exposes a separate ALSA card per HDMI connector. Pulse card IDs
// and PipeWire serials are allocated again when the manager starts.
fn require_hdmi(node: &str, card: u8) -> Result<()> {
    let Some(path) = property(node, "api.alsa.path") else {
        return Err("no ALSA route for the requested HDMI output".into());
    };
    if !property(node, "node.name").is_some_and(|name| name.starts_with("alsa_output."))
        || property(node, "factory.name") != Some("api.alsa.pcm.sink")
        || !(path == format!("hdmi:{card}") || path == format!("hdmi:{card},0"))
    {
        return Err(format!("default is not on HDMI card {card}, device 0"));
    }
    Ok(())
}

// Resolve the Pi 5's VC4 port through its name, never a saved card number.
// An ELD must describe the same LPCM mode used by the silent playback test.
fn stereo_48k(eld: &str) -> bool {
    let value = |key: &str| {
        eld.lines().find_map(|line| {
            let (name, data) = line.split_once(char::is_whitespace)?;
            (name == key).then(|| data.trim())
        })
    };
    value("connection_type") == Some("HDMI")
        && (0..value("sad_count")
            .and_then(|n| n.parse::<u8>().ok())
            .unwrap_or(0))
            .any(|i| {
                value(&format!("sad{i}_coding_type")).and_then(|v| v.split_whitespace().last())
                    == Some("LPCM")
                    && value(&format!("sad{i}_channels"))
                        .and_then(|v| v.parse::<u8>().ok())
                        .is_some_and(|c| c >= 2)
                    && value(&format!("sad{i}_rates"))
                        .is_some_and(|v| v.split_whitespace().any(|rate| rate == "48000"))
            })
}

fn vc4_card(cards: &str, port: u8) -> Result<u8> {
    let expected = format!("vc4-hdmi-{port}");
    let mut matched = cards
        .split("Card #")
        .filter(|card| property(card, "alsa.card_name") == Some(&expected));
    let card = matched.next().ok_or("missing VC4 card in Pulse")?;
    if matched.next().is_some() {
        return Err("ambiguous VC4 card".into());
    }
    property(card, "api.alsa.card")
        .and_then(|v| v.parse().ok())
        .ok_or("missing ALSA card number".into())
}

fn connected() -> Result<u8> {
    let read = |p: &Path| std::fs::read_to_string(p).map_err(|e| format!("{}: {e}", p.display()));
    let mut active = None;
    for path in std::fs::read_dir("/sys/class/drm").map_err(|e| e.to_string())? {
        let entry = path.map_err(|e| e.to_string())?;
        let name = entry.file_name();
        let Some((_, port)) = name.to_str().and_then(|n| n.split_once("-HDMI-A-")) else {
            continue;
        };
        if read(&entry.path().join("status"))?.trim() != "connected"
            || read(&entry.path().join("enabled"))?.trim() != "enabled"
        {
            continue;
        }
        let port = match port {
            "1" => 0,
            "2" => 1,
            _ => return Err("unknown VC4 output".into()),
        };
        if active.replace(port).is_some() {
            return Err("multiple HDMI outputs, specify --hdmi CARD".into());
        }
    }
    let port = active.ok_or("no enabled HDMI connector")?;
    let cards = query("/usr/bin/pactl", &["list", "cards"])?;
    let card = vc4_card(&cards, port)?;
    if !stereo_48k(&read(Path::new(&format!("/proc/asound/card{card}/eld#0")))?) {
        return Err(format!("card {card} lacks stereo 48 kHz LPCM"));
    }
    eprintln!(
        "HDMI-A-{} vc4-hdmi-{port} ALSA card {card} LPCM stereo 48000",
        port + 1
    );
    Ok(card)
}

fn check(stream: bool, hdmi: Option<u8>, auto: bool) -> Result<()> {
    for (key, default) in [
        ("PIPEWIRE_RUNTIME_DIR", "/run/user/1000"),
        ("PIPEWIRE_REMOTE", "pipewire-0"),
        ("PULSE_SERVER", "unix:/run/user/1000/pulse/native"),
    ] {
        if let Ok(value) = env::var(key) {
            if value != default && !(key == "PULSE_SERVER" && value == &default[5..]) {
                return Err(format!("unexpected {key} for Command session"));
            }
        }
    }
    for socket in ["/run/user/1000/pipewire-0", "/run/user/1000/pulse/native"] {
        if !Path::new(socket)
            .symlink_metadata()
            .is_ok_and(|s| s.file_type().is_socket())
        {
            return Err(format!("missing {socket}"));
        }
    }
    let hdmi = if auto { Some(connected()?) } else { hdmi };
    let inspect = || -> Result<String> {
        let node = query("/usr/bin/wpctl", &["inspect", "@DEFAULT_AUDIO_SINK@"])?;
        if !volume_ok(&query(
            "/usr/bin/wpctl",
            &["get-volume", "@DEFAULT_AUDIO_SINK@"],
        )?) {
            return Err("default sink muted, silent or unknown".into());
        }
        Ok(node)
    };
    let pulse = || query("/usr/bin/pactl", &["get-default-sink"]);
    let node = inspect()?;
    let sink = physical_sink(&node, &pulse()?)?;
    let serial = property(&node, "object.serial").ok_or("missing node serial")?;
    if let Some(card) = hdmi {
        require_hdmi(&node, card)?;
    }
    if stream {
        if auto && Some(connected()?) != hdmi {
            return Err("HDMI card changed before playback".into());
        }
        playback(serial)?;
        if auto && Some(connected()?) != hdmi {
            return Err("HDMI card changed during playback".into());
        }
        let after = inspect()?;
        if physical_sink(&after, &pulse()?)? != sink
            || property(&after, "object.serial") != Some(serial)
        {
            return Err("default route changed during playback".into());
        }
        if let Some(card) = hdmi {
            require_hdmi(&after, card)?;
        }
    }
    let transport = if sink.starts_with("alsa_output.") {
        "alsa"
    } else {
        "bluetooth"
    };
    let output = hdmi.map_or_else(String::new, |card| format!(" hdmi_card={card}"));
    println!("PASS default={transport} paired=true silent_playback={stream}{output}");
    Ok(())
}

fn options(args: &[&str]) -> Option<(bool, Option<u8>)> {
    let (stream, args) = match args.strip_suffix(&["--stream"]) {
        Some(prefix) => (true, prefix),
        None => (false, args),
    };
    match args {
        [] => Some((stream, None)),
        ["--hdmi", card] if card.bytes().all(|b| b.is_ascii_digit()) => {
            Some((stream, Some(card.parse().ok()?)))
        }
        _ => None,
    }
}

fn main() -> ExitCode {
    let args = env::args().skip(1).collect::<Vec<_>>();
    let auto = args.first().is_some_and(|v| v == "--connected-hdmi");
    let words = args
        .iter()
        .skip(usize::from(auto))
        .map(String::as_str)
        .collect::<Vec<_>>();
    let Some((stream, hdmi)) = options(&words).filter(|(_, card)| !auto || card.is_none()) else {
        eprintln!("usage: audio-check [--hdmi CARD | --connected-hdmi] [--stream]");
        return ExitCode::from(64);
    };
    match check(stream, hdmi, auto) {
        Ok(()) => ExitCode::SUCCESS,
        Err(why) => {
            eprintln!("HOLD {why}");
            ExitCode::FAILURE
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn vc4_renumbered_and_missing_formats() {
        let cards="Card #46\n api.alsa.card = \"3\"\n alsa.card_name = \"vc4-hdmi-1\"\n Active Profile: off\n";
        assert_eq!(vc4_card(cards, 1), Ok(3));
        assert!(vc4_card(cards, 0).is_err());
        assert!(vc4_card(&cards.repeat(2), 1).is_err());
        let eld="connection_type\tHDMI\nsad_count 1\nsad0_coding_type [0x1] LPCM\nsad0_channels 2\nsad0_rates [0xe0] 32000 44100 48000\n";
        assert!(stereo_48k(eld));
        for (from, to) in [
            ("48000", "148000"),
            ("channels 2", "channels 1"),
            ("LPCM", "AC3"),
            ("sad_count 1", "sad_count 0"),
            ("sad0_rates", "sad1_rates"),
        ] {
            assert!(!stereo_48k(&eld.replace(from, to)));
        }
    }
    #[test]
    fn no_automatic_or_invalid_target() {
        for serial in ["", "0", "default", "-1"] {
            assert!(playback(serial).is_err());
        }
    }
    const HDMI: &str =
        "id 43\n  * media.class = \"Audio/Sink\"\n  * node.name = \"alsa_output.hdmi\"\n";
    #[test]
    fn same_default() {
        assert_eq!(
            physical_sink(HDMI, "alsa_output.hdmi\n").unwrap(),
            "alsa_output.hdmi"
        );
        assert!(physical_sink(HDMI, "auto_null").is_err());
        assert!(physical_sink(&HDMI.replace("Sink", "Source"), "alsa_output.hdmi").is_err());
    }
    #[test]
    fn hdmi_matches_only_the_requested_alsa_route() {
        let sink =
            format!("{HDMI}factory.name = \"api.alsa.pcm.sink\"\napi.alsa.path = \"hdmi:1\"");
        assert!(require_hdmi(&sink, 1).is_ok());
        assert!(require_hdmi(&sink.replace("hdmi:1", "hdmi:1,0"), 1).is_ok());
        assert!(require_hdmi(&sink, 0).is_err());
        assert!(require_hdmi(&sink.replace("alsa_output.", "bluez_output."), 1).is_err());
        for path in ["hdmi:10", "hdmi:1,1", "hw:1", "front:1", ""] {
            assert!(require_hdmi(&sink.replace("hdmi:1", path), 1).is_err());
        }
        assert!(require_hdmi(HDMI, 1).is_err());
        assert!(require_hdmi(&sink.replace("api.alsa.pcm.sink", "other"), 1).is_err());
    }
    #[test]
    fn streaming_is_always_explicit() {
        assert_eq!(options(&[]), Some((false, None)));
        assert_eq!(options(&["--stream"]), Some((true, None)));
        assert_eq!(options(&["--hdmi", "1"]), Some((false, Some(1))));
        assert_eq!(options(&["--hdmi", "1", "--stream"]), Some((true, Some(1))));
        for card in ["", "-1", "256", "1,0", "--stream"] {
            assert_eq!(options(&["--hdmi", card]), None);
        }
        assert_eq!(options(&["--stream", "--stream"]), None);
    }
    #[test]
    fn never_count_virtual_audio() {
        for line in [
            "node.virtual = \"true\"",
            "factory.name = \"support.null-audio-sink\"",
        ] {
            assert!(physical_sink(&format!("{HDMI}{line}"), "alsa_output.hdmi").is_err());
        }
        assert!(
            physical_sink(&HDMI.replace("alsa_output.hdmi", "auto_null"), "auto_null").is_err()
        );
    }
    #[test]
    fn audible_setting() {
        assert!(volume_ok("Volume: 0.68\n"));
        for v in ["Volume: 1.00 [MUTED]", "Volume: 0.00", "Volume: inf", ""] {
            assert!(!volume_ok(v));
        }
    }
}
