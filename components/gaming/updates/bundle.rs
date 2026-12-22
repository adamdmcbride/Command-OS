//! One externally pinned release set. No extraction, mount, privileged
//! operation or activation path, even when all transport hashes match.
use super::*;

const LIST: &str = "bundle.sha256";
const MIB: u64 = 1 << 20;
pub(super) struct Format {
    header: &'static str,
    store: &'static str,
    boot: &'static str,
}
pub(super) const PI: Format = Format {
    header: "command-os-pi5-v1",
    store: "bundles",
    boot: "command-pi5-one-shot.tar",
};
pub(super) const INTEL: Format = Format {
    header: "command-os-macbookpro11-v1",
    store: "intel-bundles",
    boot: "Command.efi",
};

impl Format {
    fn members(&self) -> [(&'static str, u64); 5] {
        [
            ("system.img.zst", 65536 * MIB),
            ("image.json", 8 * MIB),
            (self.boot, 1024 * MIB),
            ("mesa.tar.zst", 2048 * MIB),
            ("recovery.json", 8 * MIB),
        ]
    }

    fn inventory(&self, dir: &Path) -> Result<()> {
        let mut names = vec![LIST];
        names.extend(self.members().iter().map(|m| m.0));
        store::entries(dir, &names)
    }

    fn scan(
        &self,
        dir: &Path,
        release: &Release,
        dst: Option<&Path>,
        installed: bool,
    ) -> Result<()> {
        let mode = if installed {
            store::folder(dir, false)?;
            Some(0o400)
        } else {
            None
        };
        self.inventory(dir)?;
        let data = store::text(&dir.join(LIST), mode)?;
        ensure(
            sha256::hash(data.as_bytes()) == release.digest,
            "untrusted bundle manifest",
        )?;
        let mut lines = data.split('\n');
        let expected = format!("{} {}", self.header, release.version);
        ensure(lines.next() == Some(&expected), "wrong bundle release")?;
        let mut members = Vec::new();
        for (name, limit) in self.members() {
            let (hash, item) = lines
                .next()
                .and_then(|line| line.split_once("  "))
                .ok_or("missing bundle row")?;
            pin(hash)?;
            ensure(item == name, "wrong bundle member or order")?;
            members.push((hash, name, limit));
        }
        ensure(
            lines.next() == Some("") && lines.next().is_none(),
            "invalid bundle trailer",
        )?;
        if let Some(to) = dst {
            self.space(dir, to)?;
            store::record(&to.join(LIST), &data)?;
        }
        for (hash, name, limit) in members {
            let f = store::file(&dir.join(name), limit, mode)?;
            let len = f.metadata()?.len();
            if let Some(to) = dst {
                store::write(&to.join(name), f, len, 0o400, hash)?;
            } else {
                ensure(
                    sha256::transfer(f, io::sink(), len)? == hash,
                    "bundle member digest mismatch",
                )?;
            }
        }
        self.inventory(dir)
    }

    fn space(&self, dir: &Path, target: &Path) -> Result<()> {
        self.inventory(dir)?;
        let mut size = 4096u64;
        for (name, limit) in self.members() {
            size = size
                .checked_add(store::file(&dir.join(name), limit, None)?.metadata()?.len())
                .ok_or("bundle overflow")?;
        }
        space::require(target, size)
    }

    pub(super) fn handle(
        &self,
        root: &Path,
        release: &Release,
        source: Option<&Path>,
    ) -> Result<String> {
        let parent = root.join(self.store);
        let target = parent.join(&release.version);
        if let Some(src) = source {
            // On a repeat, verify the supplied release as well as the stored one.
            store::folder(&parent, true)?;
            if exists(&target)? {
                self.scan(src, release, None, false)?;
            } else {
                self.space(src, root)?;
            }
            store::publish(
                root,
                self.store,
                &release.version,
                |dest| self.scan(src, release, Some(dest), false),
                |dir| self.scan(dir, release, None, true),
            )?;
        } else {
            store::folder(&parent, false)?;
            self.scan(&target, release, None, true)?;
        }
        Ok(format!(
            "bundle {} staged-only\nos-activation disabled",
            release.spec()
        ))
    }
}
