// Package limits for the known HSW14 boot. Never touch time windows or enable flags.
use super::*;
#[path = "package.rs"]
pub(super) mod package;
pub(super) const ARMED: &str = "/run/command-clocks/armed-power";
const BASE: &str = "/sys/class/powercap/intel-rapl:0";
const LONG: &str = "/sys/class/powercap/intel-rapl:0/constraint_0_power_limit_uw";
const SHORT: &str = "/sys/class/powercap/intel-rapl:0/constraint_1_power_limit_uw";
const STOCK: (u32, u32) = (100_000_000, 125_000_000);
pub(super) fn watts(key: &str) -> Option<u32> {
    match key {
        "15w" => Some(15),
        "20w" | "adaptive" => Some(20),
        "25w" => Some(25),
        "28w" => Some(28),
        _ => None,
    }
}
// Like Studio's Pi pressure signal, act early, with separate hot/cool
// thresholds. On this Mac additionally require five seconds of cool samples.
pub(super) struct Policy {
    adaptive: bool,
    current: Option<u32>,
    cool_since: Option<Duration>,
}
impl Policy {
    pub(super) fn new(name: &str) -> Self {
        Self {
            adaptive: name == "adaptive",
            current: watts(name),
            cool_since: None,
        }
    }
    fn decide(&mut self, temp: u32, elapsed: Duration) -> Option<u32> {
        if !self.adaptive {
            return self.current;
        }
        if temp >= 65000 || temp < 10000 {
            self.cool_since = None;
            return Some(15);
        }
        if temp <= 59000 && self.current == Some(15) {
            let since = *self.cool_since.get_or_insert(elapsed);
            if elapsed.saturating_sub(since) >= Duration::from_secs(5) {
                self.cool_since = None;
                return Some(20);
            }
        } else {
            self.cool_since = None;
        }
        self.current
    }
    pub(super) fn update(&mut self, temp: u32, elapsed: Duration) -> R<()> {
        verify(self.current)?;
        let next = self.decide(temp, elapsed);
        if next == self.current {
            return Ok(());
        }
        let (l, s) = limits(next);
        match (self.current, next) {
            (Some(20), Some(15)) => {
                set(LONG, l)?;
                set(SHORT, s)?;
            }
            (Some(15), Some(20)) => {
                set(SHORT, s)?;
                set(LONG, l)?;
            }
            _ => return Err(io::Error::other("unexpected power transition")),
        }
        verify(next)?;
        self.current = next;
        println!(
            "STEP ms={} temp_mC={temp} package_uw={l}",
            elapsed.as_millis()
        );
        Ok(())
    }
}
fn read() -> R<(u32, u32)> {
    Ok((num(LONG)?, num(SHORT)?))
}
fn limits(watts: Option<u32>) -> (u32, u32) {
    watts
        .map(|n| (n * 1_000_000, n * 1_000_000))
        .unwrap_or(STOCK)
}
pub(super) fn status() -> R<()> {
    let (long, short) = read()?;
    println!("package_long_uw={long} package_short_uw={short}");
    Ok(())
}
pub(super) fn verify(watts: Option<u32>) -> R<()> {
    verify_domain()?;
    check(read()? == limits(watts), "package limit mismatch")
}
fn verify_domain() -> R<()> {
    for (key, value) in [
        ("name", "package-0"),
        ("enabled", "1"),
        ("constraint_0_name", "long_term"),
        ("constraint_1_name", "short_term"),
        ("constraint_0_time_window_us", "27983872"),
        ("constraint_1_time_window_us", "2440"),
    ] {
        check(get(&format!("{BASE}/{key}"))? == value, key)?;
    }
    Ok(())
}
pub(super) fn apply(n: u32) -> R<()> {
    check(matches!(n, 15 | 20 | 25 | 28), "unknown watts")?;
    verify(None)?;
    let (l, s) = limits(Some(n));
    set(LONG, l)?;
    set(SHORT, s)?;
    verify(Some(n))?;
    status()
}
pub(super) fn restore() -> R<()> {
    if !Path::new(ARMED).try_exists()? {
        return Ok(());
    }
    // Raise short before long. Attempt both even after a partial write.
    let a = set(SHORT, STOCK.1);
    let b = set(LONG, STOCK.0);
    a?;
    b?;
    verify(None)?;
    fs::remove_file(ARMED)?;
    println!(
        "RESTORED package_long_uw={} package_short_uw={}",
        STOCK.0, STOCK.1
    );
    Ok(())
}
#[cfg(any(power_test, test))]
fn delta(start: u64, end: u64, range: u64) -> u64 {
    if end >= start {
        end - start
    } else {
        (range - start) + end
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn thermal_steps() {
        let mut p = Policy::new("adaptive");
        let at = Duration::from_secs;
        assert_eq!(p.decide(64999, at(0)), Some(20));
        p.current = p.decide(65000, at(1));
        assert_eq!(p.current, Some(15));
        for (s, t) in [(2, 59000), (6, 58000), (7, 60000), (8, 58000), (12, 59000)] {
            assert_eq!(p.decide(t, at(s)), Some(15));
        }
        assert_eq!(p.decide(59000, at(13)), Some(20));
        assert_eq!(Policy::new("25w").decide(69000, at(2)), Some(25));
        assert_eq!(Policy::new("adaptive").decide(0, at(0)), Some(15));
    }
    #[test]
    fn allowed_pairs() {
        for n in [15, 20, 25, 28] {
            let k = format!("{n}w");
            assert_eq!(watts(&k), Some(n));
            assert_eq!(limits(watts(&k)), (n * 1000000, n * 1000000));
            assert_eq!(profile(&k).unwrap(), profile("maximum").unwrap());
        }
        for k in ["0w", "29w", "100w", "reference", "28", "15w 0"] {
            assert!(profile(k).is_err())
        }
        assert_eq!(limits(None), STOCK)
    }
    #[test]
    fn energy_wrap() {
        assert_eq!(delta(200, 340, 1000), 140);
        assert_eq!(delta(940, 80, 1000), 140);
    }
}
#[cfg(power_test)]
#[path = "energy.rs"]
mod energy;
#[cfg(power_test)]
pub(super) use energy::experiment;
