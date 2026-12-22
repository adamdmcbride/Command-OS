// SPDX-License-Identifier: GPL-2.0
//! Build only the added module index tree for an independently pinned pair of
//! uncompressed Linux newc archives. Output to stdout only after validation.
use std::{
    collections::BTreeMap,
    env, fs,
    io::{self, Write},
    path::Path,
};
const OLD: &str = "usr/lib/modules/7.4.0-rc6-command-pi5-r28";
const NEW: &str = "usr/lib/modules/7.4.0-rc6-command-pi5-r28-boardup1";
#[derive(Debug)]
struct Item<'a> {
    raw: &'a [u8],
    data: &'a [u8],
    fields: [usize; 13],
}
type Index<'a> = BTreeMap<&'a str, Item<'a>>;

fn parse(bytes: &[u8]) -> Result<(Index<'_>, &[u8]), &'static str> {
    let mut items = Index::new();
    let mut start = 0;
    loop {
        let h = bytes.get(start..start + 110).ok_or("short header")?;
        if &h[..6] != b"070701" {
            return Err("magic");
        }
        let mut fields = [0; 13];
        for (dst, raw) in fields.iter_mut().zip(h[6..].chunks_exact(8)) {
            *dst = usize::from_str_radix(std::str::from_utf8(raw).map_err(|_| "encoding")?, 16)
                .map_err(|_| "field")?;
        }
        let end = start + 110 + fields[11];
        let name = bytes
            .get(start + 110..end)
            .and_then(|s| s.strip_suffix(&[0]))
            .and_then(|s| std::str::from_utf8(s).ok())
            .ok_or("name")?;
        let body = end.next_multiple_of(4);
        let after = body + fields[6];
        let next = after.next_multiple_of(4);
        let raw = bytes.get(start..next).ok_or("short data")?;
        if fields[12] != 0
            || bytes[end..body]
                .iter()
                .chain(&bytes[after..next])
                .any(|&b| b != 0)
        {
            return Err("padding");
        }
        if name == "TRAILER!!!" {
            if fields[6] != 0 || bytes[next..].iter().any(|&b| b != 0) {
                return Err("trailer");
            }
            return Ok((items, raw));
        }
        if name.contains('\0')
            || (name != "." && name.split('/').any(|n| matches!(n, "" | "." | "..")))
        {
            return Err("path");
        }
        let item = Item {
            raw,
            fields,
            data: &bytes[body..after],
        };
        if items.insert(name, item).is_some() {
            return Err("duplicate");
        }
        start = next;
    }
}
fn same(a: &Item, b: &Item) -> bool {
    // Ignore archive inode numbers, creation time and containing device.
    // Compare hardlink groups independently across the two complete inputs.
    a.data == b.data
        && [1, 2, 3, 4, 6, 9, 10]
            .iter()
            .all(|&i| a.fields[i] == b.fields[i])
}
fn hardlinks<'a>(items: &Index<'a>) -> Result<Vec<Vec<&'a str>>, &'static str> {
    let mut groups = BTreeMap::<_, Vec<_>>::new();
    for (&name, entry) in items {
        let f = &entry.fields;
        if f[1] & 0o170000 == 0o100000 && f[4] > 1 {
            groups.entry((f[7], f[8], f[0])).or_default().push(name);
        }
    }
    let mut paths = Vec::new();
    for group in groups.into_values() {
        if group.iter().any(|p| items[p].fields[4] != group.len())
            || group.iter().filter(|p| !items[**p].data.is_empty()).count() != 1
        {
            return Err("incomplete hardlink group");
        }
        paths.push(group);
    }
    paths.sort();
    Ok(paths)
}
fn build(stock: &[u8], ready: &[u8]) -> Result<Vec<u8>, &'static str> {
    let (old, _) = parse(stock)?;
    let (new, trailer) = parse(ready)?;
    if old.len() != 442 || new.len() != 442 {
        return Err("entry count");
    }
    if hardlinks(&old)? != hardlinks(&new)? {
        return Err("hardlinks");
    }
    let mut out = vec![];
    let mut added = 0;
    for (&path, entry) in &new {
        if let Some(prior) = old.get(path) {
            if !same(prior, entry) {
                eprintln!("mismatch {path}");
                return Err("common entry mismatch");
            }
            continue;
        }
        let suffix = path.strip_prefix(NEW).ok_or("unexpected addition")?;
        if suffix.is_empty() {
            if entry.fields[1] != 0o040755 {
                return Err("directory mode");
            }
        } else if !suffix.starts_with("/modules.")
            || suffix[1..].contains('/')
            || entry.fields[1] != 0o100644
            || entry.fields[4] != 1
        {
            return Err("unexpected module entry");
        }
        let previous = old
            .get(format!("{OLD}{suffix}").as_str())
            .ok_or("missing counterpart")?;
        let valid = if suffix == "/modules.builtin.modinfo" {
            let name = b"\0batman_adv.version=7.4.0-rc6-command-pi5-r28\0";
            let at = previous
                .data
                .windows(name.len())
                .position(|s| s == name)
                .ok_or("missing release")?
                + name.len()
                - 1;
            let expected = [&previous.data[..at], b"-boardup1", &previous.data[at..]].concat();
            let mut fields = previous.fields;
            fields[6] = expected.len();
            same(
                &Item {
                    raw: &[],
                    data: &expected,
                    fields,
                },
                entry,
            )
        } else {
            same(previous, entry)
        };
        if !valid {
            eprintln!("changed index {path}");
            return Err("index metadata or contents");
        }
        out.extend_from_slice(entry.raw);
        added += 1;
    }
    if added != 15 {
        return Err("index count");
    }
    out.extend_from_slice(trailer);
    out.resize(out.len().next_multiple_of(512), 0);
    let (delta, _) = parse(&out)?;
    for (&path, item) in &new {
        if old.contains_key(path) && delta.contains_key(path) {
            return Err("overlap");
        }
        let actual = delta
            .get(path)
            .or_else(|| old.get(path))
            .ok_or("omission")?;
        if !same(actual, item) {
            return Err("assembled mismatch");
        }
    }
    Ok(out)
}
fn main() {
    let args: Vec<_> = env::args_os().skip(1).collect();
    assert_eq!(args.len(), 2);
    let load = |path: &Path| {
        assert!(fs::metadata(path).unwrap().len() <= 48 << 20);
        fs::read(path).unwrap()
    };
    let stock = load(Path::new(&args[0]));
    let ready = load(Path::new(&args[1]));
    let out = build(&stock, &ready).expect("incompatible archive pair");
    io::stdout().lock().write_all(&out).unwrap();
    eprintln!("PAIR_PASS common=427 added=15 preserved=15 matched=442");
}
#[cfg(test)]
mod test {
    use super::*;
    #[test]
    fn pinned_pair() {
        let base = fs::read("stock").unwrap();
        let mut ready = fs::read("ready").unwrap();
        let built = build(&base, &ready).unwrap();
        assert_eq!(built, fs::read("indexes").unwrap());
        let (original, _) = parse(&base).unwrap();
        let (entries, _) = parse(&ready).unwrap();
        let mut changes = Vec::new();
        let mut same_data = 0;
        for (&name, e) in &entries {
            let off = e.raw.as_ptr() as usize - ready.as_ptr() as usize;
            changes.push(off + 14 + 7); // mode
            changes.push(off + 22 + 7); // owner
            if let Some(suffix) = name.strip_prefix(NEW) {
                if original[format!("{OLD}{suffix}").as_str()].data == e.data {
                    same_data += 1
                }
                changes.push(off + 110 + NEW.len() - 1);
            }
            if !e.data.is_empty() {
                changes.push(e.data.as_ptr() as usize - ready.as_ptr() as usize);
            }
            if e.fields[4] > 1 && e.fields[1] & 0o170000 == 0o100000 {
                changes.push(off + 6 + 7);
            }
        }
        assert!(build(&base, &base).is_err());
        assert!(build(&ready, &base).is_err());
        assert!(build(&base, &ready[..1024]).is_err());
        for &p in &changes {
            ready[p] ^= 1;
            assert!(build(&base, &ready).is_err(), "accepted mutation at {p}");
            ready[p] ^= 1;
        }
        assert_eq!(build(&base, &ready).unwrap(), built);
        println!(
            "NEGATIVE_PASS rejected={} identical_index_payloads_including_directory={same_data}",
            changes.len() + 3
        );
    }
}
