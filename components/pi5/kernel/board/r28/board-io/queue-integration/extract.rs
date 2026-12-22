// SPDX-License-Identifier: GPL-2.0
//! Extract the real kernel helpers and check that the tested call sites use them.
use std::{env, fs, path::Path};

fn between<'a>(s: &'a str, start: &str, end: &str) -> &'a str {
    let region = &s[s.find(start).expect(start)..];
    &region[..region.find(end).expect(end)]
}
fn function<'a>(s: &'a str, start: &str) -> &'a str {
    let body = between(s, start, "\n}\n");
    let i = s.find(start).unwrap();
    &s[i..i + body.len() + 2]
}
fn main() {
    let root = env::args().nth(1).unwrap();
    let read = |file: &str| fs::read_to_string(Path::new(&root).join(file)).unwrap();
    let mac = read("drivers/net/ethernet/cadence/macb_main.c");
    let usb = read("drivers/usb/host/xhci-ring.c");
    let mm = read("mm/zsmalloc.c");
    let tx = between(&mac, "static netdev_tx_t macb_start_xmit(", "\nunlock:");
    let locked = between(
        tx,
        "spin_lock_irqsave(&queue->tx_ptr_lock",
        "netif_stop_subqueue(",
    );
    assert!(locked.contains("space = CIRC_SPACE(txq->head, txq->tail, bp->ctx->tx_ring_size);"));
    assert!(locked.contains("if (!macb_tx_fits(bp, skb, add_fcs, is_lso, hdrlen, tx_len, space))"));
    assert_eq!(tx.matches("macb_tx_fits(").count(), 1);
    let bulk = between(&usb, "int xhci_queue_bulk_tx(", "\n}\n");
    let init = bulk
        .find("struct xhci_bulk_packets packets = { 0, 0 };")
        .unwrap();
    let loop_start = bulk.find("for (enqd_len = 0;").unwrap();
    let align = bulk.find("xhci_align_td(").unwrap();
    let call = bulk
        .find("remainder = xhci_td_remainder_cached(xhci, enqd_len, trb_buff_len,")
        .unwrap();
    let encode = bulk.find("TRB_TD_SIZE(remainder)").unwrap();
    assert!(init < loop_start && loop_start < align && align < call && call < encode);
    assert_eq!(bulk.matches("struct xhci_bulk_packets packets").count(), 1);
    assert_eq!(bulk.matches("xhci_td_remainder_cached(").count(), 1);
    assert!(!bulk.contains("xhci_td_remainder("));
    println!("{}", function(&mac, "static bool macb_tx_fits("));
    assert_eq!(bulk.matches("&packets);").count(), 1);
    println!(
        "{}",
        between(
            &usb,
            "struct xhci_bulk_packets {",
            "static int xhci_align_td("
        )
    );
    // C++ reserves class. The harness uses the same field access as Linux.
    println!(
        "{}",
        function(&mm, "static int get_fullness_group(")
            .replace("*class,", "*cls,")
            .replace("class->", "cls->")
    );
}
