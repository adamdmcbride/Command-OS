use super::*;

const A: Link = Link {
    gateway: Ipv4Addr::new(192, 168, 12, 1),
    index: 7,
};

fn table(dev: &str, gateway: &str, flags: &str) -> String {
    format!("{dev}\t00000000\t{gateway}\t{flags}\t0\t0\t30\t00000000\t0\t0\t0    \n")
}

#[test]
fn linux_routes() {
    let head =
        "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT   \n";
    let hex = format!("{:08X}", u32::from_ne_bytes(A.gateway.octets()));
    let wifi = table(DEV, &hex, "0003");
    let local = "wlan0 C0A80000 00000000 0001 0 0 0 00FFFFFF 0 0 0\n";
    let routes = format!("{head}{}{local}{wifi}", table("eth0", "0100000A", "0003"));
    assert_eq!(gateway(&routes), Some(A.gateway));
    assert_eq!(gateway(routes.trim_end()), None);
    assert_eq!(gateway(&format!("{routes}{wifi}")), None);
    for (gw, flags) in [
        ("00000000", "0001"),
        ("7F00007F", "0003"),
        ("FFFFFFFF", "0003"),
        ("0100000A", "0203"),
        ("BAD", "0003"),
        ("0100000A", "0002"),
    ] {
        assert_eq!(gateway(&format!("{head}{}", table(DEV, gw, flags))), None);
    }
    let ip_line = "default via 192.168.12.1 dev wlan0 proto dhcp metric 30";
    assert!(route_matches(ip_line, A.gateway));
    for line in [
        format!("{ip_line} linkdown"),
        format!("{ip_line}\n{ip_line}"),
        ip_line.replace(DEV, "eth0"),
        ip_line.replace("12.1", "12.2"),
        "default dev wlan0 scope link".into(),
        format!("{ip_line} nexthop"),
    ] {
        assert!(!route_matches(&line, A.gateway));
    }
}

#[test]
fn consecutive_misses() {
    // Reference is a rolling window of the last six samples, independent of
    // the production counter. Include local errors, no route and link changes.
    let choices = [
        (Some(A), Some(1)),
        (Some(Link { index: 8, ..A }), Some(1)),
        (
            Some(Link {
                gateway: Ipv4Addr::new(10, 0, 0, 1),
                ..A
            }),
            Some(1),
        ),
        (Some(A), Some(0)),
        (Some(A), Some(2)),
        (Some(A), None),
        (None, None),
    ];
    for mut key in 0..choices.len().pow(6) {
        let mut watch = Watch::default();
        let mut history = [None; 6];
        for t in 0..6 {
            let (link, rc) = choices[key % choices.len()];
            key /= choices.len();
            history[t] = link.filter(|_| rc == Some(1));
            let action = watch.poll(
                Duration::from_secs((t + 1) as u64 * 10),
                link,
                |_| {
                    assert!(link.is_some());
                    rc
                },
                |_| Some(Duration::ZERO),
            );
            let expected = history[0].filter(|value| history.iter().all(|x| *x == Some(*value)));
            assert_eq!(action, expected);
        }
    }
}

#[test]
fn recheck_and_cooldown() {
    let mut watch = Watch::default();
    for t in 1..=72 {
        let action = watch.poll(
            Duration::from_secs(t * 10),
            Some(A),
            |_| Some(1),
            |link| {
                assert_eq!(link, A);
                (t != 6).then_some(Duration::from_secs(t * 10))
            },
        );
        assert_eq!(action.is_some(), matches!(t, 12 | 42 | 72));
    }
}

#[test]
fn healthy_day() {
    let mut watch = Watch::default();
    let mut probes = 0;
    for i in 1..=8640 {
        assert!(watch
            .poll(
                Duration::from_secs(i * 10),
                Some(A),
                |_| {
                    probes += 1;
                    Some(0)
                },
                |_| panic!()
            )
            .is_none());
    }
    assert_eq!(probes, 8640);
}

#[test]
fn slow_confirmation_does_not_shorten_cooldown() {
    let mut w = Watch::default();
    for tick in 1..=37 {
        let now = Duration::from_secs(tick * 10);
        let call = w.poll(
            now,
            Some(A),
            |_| Some(1),
            |_| Some(now + Duration::from_secs(2)),
        );
        assert_eq!(call.is_some(), matches!(tick, 6 | 37));
    }
}
