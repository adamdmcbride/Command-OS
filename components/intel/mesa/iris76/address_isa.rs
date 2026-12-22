// SPDX-License-Identifier: MIT
//! Check the two address blocks in Mesa's pinned SIMD8 dump. Each register bit
//! is a set of contributing index bits. The only allowed merges are ORs. This
//! proves the address expressions, not residency, dispatch or traversal.
use super::require;
use std::collections::HashMap;
type Bits = [u32; 32];
fn known<'a>(s: &'a str, suffix: &str) -> Result<&'a str, String> {
    s.strip_suffix(suffix)
        .ok_or_else(|| format!("unexpected operand {s}"))
}
fn imm(s: &str) -> Result<u32, String> {
    u32::from_str_radix(known(s, "UD")?.strip_prefix("0x").ok_or("hex")?, 16)
        .map_err(|_| "bad immediate".to_owned())
}
fn transfer(x: Bits, op: &str, y: &str, regs: &HashMap<&str, Bits>) -> Result<Bits, String> {
    let mut out = [0; 32];
    if op == "or(8)" {
        let rhs = regs
            .get(known(y, "<8,8,1>UD")?)
            .ok_or("missing high or low bits")?;
        return Ok(std::array::from_fn(|i| x[i] | rhs[i]));
    }
    let v = imm(y)?;
    match op {
        "shl(8)" if v < 32 => out[v as usize..].copy_from_slice(&x[..32 - v as usize]),
        "shr(8)" if v < 32 => out[..32 - v as usize].copy_from_slice(&x[v as usize..]),
        "and(8)" => out = std::array::from_fn(|i| if (v >> i) & 1 != 0 { x[i] } else { 0 }),
        "sel.l(8)" => {
            let max = x
                .iter()
                .enumerate()
                .fold(0u32, |n, (i, &sources)| n | (u32::from(sources != 0) << i));
            require(max <= v, "surface clamp would change a valid ray")?;
            out = x;
        }
        _ => return Err(format!("unhandled address instruction {op}")),
    }
    Ok(out)
}

fn block<'a>(code: &'a str, scale: usize, base: &str) -> Result<&'a str, String> {
    let (body, tail) = code.split_once("   END ").ok_or("short block")?;
    let mut regs = HashMap::new();
    let mut input = None;
    let mut offset = None;
    let mut slot = None;
    // Treat the ray index as a symbolic value in [0, 2^30). Level 15 uses
    // exactly this domain. The lower levels use strict subsets.
    let index: Bits = std::array::from_fn(|i| if i < 30 { 1 << i } else { 0 });
    for line in body.lines().skip(1) {
        let mut fields = line.split_ascii_whitespace();
        let op = fields.next().ok_or("missing instruction")?;
        if input.is_none() && op == "cmp.z.f0.0(8)" && line.contains("null<1>") {
            continue;
        }
        if op == "(-f0.0)" && fields.next() == Some("sel(8)") {
            // Independent result selection interleaved with address calculation.
            let dst = known(fields.next().ok_or("predicate target")?, "<1>UD")?;
            require(!regs.contains_key(dst), "predicated write in address path")?;
            continue;
        }
        let suffix = if matches!(op, "shl(8)" | "add(8)") {
            "D"
        } else {
            "UD"
        };
        let dst = known(fields.next().ok_or("dst")?, &format!("<1>{suffix}"))?;
        let src = known(fields.next().ok_or("src")?, &format!("<8,8,1>{suffix}"))?;
        let arg = fields.next().ok_or("arg")?;
        require(
            fields.next() == Some("{") && !regs.contains_key(dst) && dst != src,
            "unexpected register reuse",
        )?;
        if input.is_none() {
            require(op == "shl(8)", "first scale")?;
            input = Some(src);
            regs.insert(src, index);
        }
        let x = *regs.get(src).ok_or("unknown register")?;
        if op == "add(8)" {
            require(arg == base && slot.is_none(), "descriptor base")?;
            slot = Some((dst, x));
        } else {
            let z = transfer(x, op, arg, &regs)?;
            if op == "and(8)" {
                require(offset.is_none(), "extra offset")?;
                offset = Some((dst, z));
            }
            regs.insert(dst, z);
        }
    }
    let (local, lo) = offset.ok_or("missing offset")?;
    let (surface, hi) = slot.ok_or("missing surface")?;
    let expected = |i: usize| {
        i.checked_sub(scale)
            .filter(|&b| b < 30)
            .map_or(0, |b| 1u32 << b)
    };
    require(
        (0..32).all(|i| lo[i] == if i < 30 { expected(i) } else { 0 } && hi[i] == expected(i + 30)),
        "lost, duplicated or wrapped index bit",
    )?;
    let (selection, request) = tail.split_once("send(8)").ok_or("missing memory request")?;
    require(
        selection.lines().any(|l| {
            l.starts_with("cmp.z.f0.0(8)")
                && l.split_ascii_whitespace().nth(3) == Some(format!("{surface}<8,8,1>D").as_str())
        }) && request.split_ascii_whitespace().nth(1) == Some(format!("{local}<8,8,1>UD").as_str()),
        "surface or byte offset disconnected",
    )?;
    input.ok_or_else(|| "missing ray index".into())
}

pub fn check(code: &str) -> Result<(), String> {
    let mut blocks = code
        .match_indices("   START ")
        .map(|(offset, marker)| &code[offset + marker.len()..])
        .filter(|s| {
            s.split("   END ")
                .next()
                .unwrap_or("")
                .contains("0x3fffffffUD")
        });
    let src = block(blocks.next().ok_or("missing origin")?, 4, "4D")?;
    let dst = block(blocks.next().ok_or("missing mode")?, 2, "21D")?;
    require(
        src == dst && blocks.next().is_none(),
        "unexpected index or block count",
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn valid_index_rejected_by_short_clamp() {
        let mut bits = [0; 32];
        bits[4] = 1 << 29;
        assert!(transfer(bits, "sel.l(8)", "0x0000000fUD", &HashMap::new()).is_err());
    }
}
