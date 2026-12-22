//! Pi 5 automatic watch loop. Keep the existing explicit reset tool as actuator.
use std::{
    fs,
    net::Ipv4Addr,
    path::Path,
    process::{Command, Stdio},
    thread,
    time::{Duration, Instant},
};

const DEV: &str = "wlan0";
const HOST: &str = "/sys/bus/platform/drivers/sdhci-brcmstb/1001100000.mmc";
const RESET: &str = "/usr/local/lib/command-os/command-wifi-watchdog";

// Linux net/ipv4/fib_trie.c, fib_route_seq_show. Gateway is printed as
// an integer in native byte order. Ignore other links and non-default routes.
// Decline ambiguity, on-link defaults and incomplete snapshots.
fn gateway(table: &str) -> Option<Ipv4Addr> {
    if !table.ends_with('\n') {
        return None;
    }
    let mut lines = table.lines();
    if !lines.next()?.split_ascii_whitespace().eq(
        "Iface Destination Gateway Flags RefCnt Use Metric Mask MTU Window IRTT".split_whitespace(),
    ) {
        return None;
    }
    let mut found = None;
    for line in lines {
        let mut cols = line.split_ascii_whitespace();
        if cols.next()? != DEV {
            continue;
        }
        let dest = cols.next()?;
        let gw = cols.next()?;
        let flags = cols.next()?;
        let mask = cols.nth(3)?;
        if dest != "00000000" || mask != "00000000" {
            continue;
        }
        if found.is_some()
            || flags != "0003"
            || gw.len() != 8
            || !gw.bytes().all(|b| b.is_ascii_hexdigit())
            || cols.count() != 3
        {
            return None;
        }
        let ip = Ipv4Addr::from(u32::from_str_radix(gw, 16).ok()?.to_ne_bytes());
        if matches!(ip.octets()[0], 0 | 127 | 224..=255) {
            return None;
        }
        found = Some(ip);
    }
    found
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
struct Link {
    gateway: Ipv4Addr,
    index: u32,
}

fn link() -> Option<Link> {
    let index = || {
        fs::read_to_string("/sys/class/net/wlan0/ifindex")
            .ok()?
            .trim()
            .parse::<u32>()
            .ok()
    };
    let first = index()?;
    let ip = gateway(&fs::read_to_string("/proc/net/route").ok()?)?;
    (first > 0 && first == index()?).then_some(Link {
        gateway: ip,
        index: first,
    })
}

// Recheck the SDIO parent and the route using a second source before
// requesting a reset. A multipath route cannot be identified via procfs.
fn confirmed(target: Link) -> Option<()> {
    let device = Path::new("/sys/class/net/wlan0/device");
    if !device
        .canonicalize()
        .ok()?
        .starts_with(Path::new(HOST).canonicalize().ok()?)
        || device.join("driver").canonicalize().ok()?
            != Path::new("/sys/bus/sdio/drivers/brcmfmac")
                .canonicalize()
                .ok()?
    {
        return None;
    }
    let route = Command::new("/usr/bin/ip")
        .args(["-4", "-o", "route", "show", "default", "dev", DEV])
        .output()
        .ok()?;
    if !route.status.success()
        || !route_matches(std::str::from_utf8(&route.stdout).ok()?, target.gateway)
    {
        return None;
    }
    (link()? == target).then_some(())
}

fn route_matches(text: &str, ip: Ipv4Addr) -> bool {
    let mut words = text.split_ascii_whitespace();
    text.lines().count() == 1
        && words.next() == Some("default")
        && words.next() == Some("via")
        && words.next().and_then(|s| s.parse().ok()) == Some(ip)
        && words.next() == Some("dev")
        && words.next() == Some(DEV)
        && !words.any(|w| matches!(w, "linkdown" | "dead" | "nexthop" | "via" | "dev"))
}

#[derive(Default)]
struct Watch {
    last: Option<Link>,
    missed: u8,
    next_reset: Duration,
}

impl Watch {
    // Only iputils status 1 means no reply. Invocation failures, signals,
    // local errors and a changed route interrupt a streak.
    fn poll(
        &mut self,
        now: Duration,
        snapshot: Option<Link>,
        probe: impl FnOnce(Link) -> Option<i32>,
        confirm: impl FnOnce(Link) -> Option<Duration>,
    ) -> Option<Link> {
        let missed = snapshot.filter(|&l| probe(l) == Some(1));
        if self.last != missed {
            self.last = missed;
            self.missed = 0;
        }
        let target = missed?;
        self.missed = self.missed.saturating_add(1);
        if self.missed < 6 || now < self.next_reset {
            return None;
        }
        self.missed = 0;
        let confirmed_at = confirm(target)?;
        self.next_reset = confirmed_at + Duration::from_secs(300);
        Some(target)
    }
}

fn main() {
    if std::env::args_os().len() != 1 {
        std::process::exit(64);
    }
    let start = Instant::now();
    let mut watch = Watch::default();
    loop {
        thread::sleep(Duration::from_secs(10));
        let reset = watch.poll(
            start.elapsed(),
            link(),
            |target| {
                Command::new("/usr/bin/ping")
                    .args(["-n", "-q", "-c1", "-W2", "-I", DEV])
                    .arg(target.gateway.to_string())
                    .stdout(Stdio::null())
                    .status()
                    .ok()?
                    .code()
            },
            |target| confirmed(target).map(|()| start.elapsed()),
        );
        if let Some(target) = reset {
            eprintln!(
                "confirmed 6 unanswered probes on {DEV} via {}",
                target.gateway
            );
            let result = Command::new(RESET)
                .arg("--reset")
                .env_clear()
                .env("COMMAND_WIFI_DEV", DEV)
                .status();
            eprintln!("WiFi recovery returned {result:?}");
        }
    }
}

#[cfg(test)]
mod tests;
