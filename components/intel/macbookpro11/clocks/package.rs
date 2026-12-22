// Persistent package-only policy for the verified Intel Mac. No clock writes.
use super::*;
const DIR: &str = "/run/command-package";
const TOKEN: &str = "/run/command-package/armed";
const PL1: u32 = 15_000_000;
const BURST: u32 = 20_000_000;
type Pair = (u32, u32);

fn restore_allowed(pair: Pair) -> bool {
    pair == STOCK || (pair.0 == PL1 && matches!(pair.1, PL1 | BURST | 125_000_000))
}
fn rollback() -> R<()> {
    if !Path::new(TOKEN).try_exists()? {
        return Ok(());
    }
    verify_domain()?;
    check(
        restore_allowed(read()?),
        "foreign limits, leaving them untouched",
    )?;
    set(SHORT, STOCK.1)?;
    set(LONG, STOCK.0)?;
    verify(None)?;
    fs::remove_file(TOKEN)?;
    println!("Restored original package limits");
    Ok(())
}
fn boost_fan(was: bool, t: u32) -> bool {
    if was {
        t > 62000
    } else {
        t >= 70000
    }
}
fn manage(early_fan: bool) -> R<()> {
    verify_host()?;
    verify(None)?;
    check(
        !Path::new(ARMED).try_exists()?,
        "temporary power test owns package",
    )?;
    let temp = sensor("coretemp", "temp1_input")?;
    let label = sensor("coretemp", "temp1_label")?;
    let mut fan = None;
    let mut policy = Policy::new("adaptive");
    let mut expected = STOCK;
    let start = Instant::now();
    loop {
        verify_domain()?;
        let actual = read()?;
        check(
            actual == expected || actual == STOCK,
            "unexpected external package settings",
        )?;
        check(
            get(&label)? == "Package id 0",
            "unexpected temperature sensor",
        )?;
        let t = num(&temp)?;
        check((10000..=120000).contains(&t), "invalid temperature")?;
        policy.current = policy.decide(t, start.elapsed());
        let short = match policy.current {
            Some(15) => PL1,
            Some(20) => BURST,
            _ => return Err(io::Error::other("invalid policy state")),
        };
        if expected == STOCK {
            File::create_new(TOKEN)?;
        }
        if actual != (PL1, short) {
            set(LONG, PL1)?;
            set(SHORT, short)?;
            expected = (PL1, short);
            check(read()? == expected, "package readback failed")?;
            println!("package_mC={t} sustained_uw={PL1} short_uw={short}");
        }
        if early_fan {
            let want = boost_fan(fan.is_some(), t);
            if want && fan.is_none() {
                // The existing cooling service handles AC detection and fan restoration.
                if let Ok(f) = cooling() {
                    fan = Some(f);
                    println!("package_mC={t} cooling requested");
                }
            } else if !want && fan.take().is_some() {
                println!("package_mC={t} cooling released");
            }
        }
        sleep(Duration::from_secs(1));
    }
}
pub(crate) fn run(flag: &str) -> R<()> {
    check(
        get("/proc/self/cgroup")?
            .lines()
            .any(|s| s == "0::/system.slice/command-package.service"),
        "requires command-package.service",
    )?;
    let dir = fs::symlink_metadata(DIR)?;
    check(
        dir.is_dir() && dir.uid() == 0 && dir.mode() & 0o077 == 0,
        "private runtime directory required",
    )?;
    if flag == "--package-restore" {
        return rollback();
    }
    // Allow the kernel modules and their sensors to appear during boot.
    for _ in 0..30 {
        if Path::new(LONG).exists()
            && sensor("coretemp", "temp1_input").is_ok()
            && Path::new(MAX).exists()
        {
            break;
        }
        sleep(Duration::from_secs(1));
    }
    manage(flag == "--package-cooling")
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn ownership() {
        for p in [STOCK, (PL1, STOCK.1), (PL1, PL1), (PL1, BURST)] {
            assert!(restore_allowed(p))
        }
        for p in [(12_000_000, BURST), (PL1, 17_000_000), (STOCK.0, BURST)] {
            assert!(!restore_allowed(p))
        }
    }
    #[test]
    fn fan_deadband() {
        assert!(!boost_fan(false, 69000));
        assert!(boost_fan(false, 70000));
        assert!(boost_fan(true, 63000));
        assert!(!boost_fan(true, 62000));
    }
}
