// SPDX-License-Identifier: GPL-2.0
//! Extract the exact Linux functions, without loading drivers or issuing I/O.
use std::{env, fs, path::Path};

fn cut<'a>(s: &'a str, start: &str, end: &str) -> &'a str {
    assert_eq!(s.matches(start).count(), 1, "ambiguous {start}");
    let part = &s[s.find(start).unwrap()..];
    &part[..part.find(end).unwrap()]
}

fn function<'a>(s: &'a str, header: &str) -> &'a str {
    let body = cut(s, header, "\n}\n");
    &s[s.find(header).unwrap()..][..body.len() + 2]
}

fn main() {
    let root = env::args().nth(1).expect("kernel source directory");
    let read = |name: &str| fs::read_to_string(Path::new(&root).join(name)).unwrap();
    let sd = read("drivers/mmc/host/sdhci.c");
    println!("{}", function(&sd, "u16 sdhci_calc_clk("));
    let usb = read("drivers/usb/host/xhci-ring.c");
    println!("{}", function(&usb, "static u32 xhci_td_remainder("));
    let net = read("drivers/net/ethernet/cadence/macb_main.c");
    if net.contains("static inline unsigned int macb_tx_parts(") {
        println!("{}", cut(&net, "#define GEM_MAX_TX_LEN", "\n"));
        println!(
            "{}",
            function(&net, "static inline unsigned int macb_tx_parts(")
        );
    }
    let block = cut(
        &net,
        "\t/* Count how many TX buffer descriptors",
        "\n\tspin_lock_irqsave",
    );
    println!(
        "static unsigned tx_parts(macb *bp, sk_buff *skb, bool add_fcs, bool is_lso,
        unsigned hdrlen, unsigned tx_len) {{
        unsigned desc_cnt, nr_frags, frag_size, f;
        {block}
        return desc_cnt;
    }}"
    );
    let z = read("mm/zsmalloc.c");
    let group = function(&z, "static int get_fullness_group(");
    // 'class' is a C++ keyword.
    println!(
        "{}",
        group
            .replace("*class,", "*cls,")
            .replace("class->", "cls->")
    );
    let lut = read("kernel/sched/sched-pelt.h");
    println!(
        "{}",
        cut(
            &lut,
            "static const u32 runnable_avg_yN_inv",
            "#define LOAD_AVG_PERIOD"
        )
        .replace("__maybe_unused", "")
    );
    assert!(
        lut.contains("#define LOAD_AVG_PERIOD 32\n")
            && lut.contains("#define LOAD_AVG_MAX 47742\n")
    );
    let p = read("kernel/sched/pelt.c");
    println!("{}", function(&p, "static u64 decay_load("));
    println!("{}", function(&p, "static u32 __accumulate_pelt_segments("));
    let gpu = read("drivers/gpu/drm/v3d/v3d_sched.c");
    assert!(gpu.contains("#define V3D_CSD_CFG012_WG_COUNT_SHIFT 16\n"));
    println!(
        "{}",
        function(
            &gpu,
            "static void\nv3d_rewrite_csd_job_wg_counts_from_indirect("
        )
    );
}
