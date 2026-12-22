"""Record official ARM releases and compare live package databases against release checksums."""

import concurrent.futures
import datetime
import hashlib
import io
import json
from pathlib import Path
import re
import subprocess
import tarfile
import urllib.request

ROOT = Path(__file__).resolve().parent
API = "https://api.github.com/repos/omacom/omarchy"
WANTED = {"omarchy", "hyprland", "quickshell", "aquamarine", "bubblewrap", "uwsm", "mesa",
          "vulkan-broadcom", "linux-omarchy", "omarchy-session-launch", "sddm", "archlinuxarm-keyring"}


def get(url):
    request = urllib.request.Request(url, headers={"User-Agent": "Command-OS-pi-release-audit"})
    with urllib.request.urlopen(request, timeout=45) as response:
        return response.read()


def fetch_json(url):
    return json.loads(get(url))


def resolve_tag(ref):
    item = fetch_json(f"{API}/git/ref/tags/{ref}")["object"]
    if item["type"] == "tag":
        return fetch_json(item["url"])["object"]["sha"]
    return item["sha"]


def release(tag):
    item = fetch_json(f"{API}/releases/tags/{tag}")
    pattern = r"(?is)aarch64:\*\*.*?Download:.*?(https://[^ )\]]+\.iso).*?SHA256:\s*`([\da-f]{64})"
    match = re.search(pattern, item["body"])
    if not match or item["tag_name"] != tag:
        raise ValueError(f"Missing AArch64 publication for {tag}")
    return {"tag": tag, "released": item["published_at"], "prerelease": item["prerelease"],
            "commit": resolve_tag(tag), "url": match[1], "sha256": match[2], "release": item["html_url"]}


def audit(pair):
    url, expected = pair
    data = get(url)
    digest = hashlib.sha256(data).hexdigest()
    if data[:4] == bytes.fromhex("28b52ffd"):
        data = subprocess.run(["zstd", "-qd", "-c"], input=data, stdout=subprocess.PIPE, check=True).stdout
    packages = {}
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:*") as database:
        for member in database:
            if not member.name.endswith("/desc"):
                continue
            fields = {}
            for paragraph in database.extractfile(member).read().decode().split("\n\n"):
                lines = paragraph.splitlines()
                if len(lines) >= 2:
                    fields[lines[0].strip("%")] = "\n".join(lines[1:])
            if fields.get("NAME") in WANTED:
                selected = ("VERSION", "ARCH", "LICENSE", "SHA256SUM", "FILENAME", "DEPENDS", "PROVIDES", "CONFLICTS")
                packages[fields["NAME"]] = {key: fields.get(key) for key in selected}
    return {"url": url, "iso_expected_sha256": expected, "live_sha256": digest,
            "matches_iso": digest == expected, "selected_packages": packages}


def main():
    stable = release("v4.6.1")
    rc = release("v4.6.0-rc2")
    published = sorted(fetch_json(f"{API}/releases?per_page=100"), key=lambda r: r["published_at"], reverse=True)
    latest = {name: next(r["tag_name"] for r in published if not r["draft"] and r["prerelease"] == flag)
              for name, flag in (("stable", False), ("prerelease", True))}
    nightly = fetch_json("https://nightly.omarchy.org/edge-aarch64/latest.json")
    nightly["omarchy_commit"] = fetch_json(f"{API}/commits/{nightly['omarchy_commit']}")["sha"]
    build = get(stable["url"] + ".buildinfo").decode()
    if "sha256=" + stable["sha256"] not in build:
        raise ValueError("Build information disagrees with the published ISO digest")
    feeds = [line.split()[1:] for line in build.splitlines() if line.startswith("db ")]
    with concurrent.futures.ThreadPoolExecutor(5) as executor:
        dbs = list(executor.map(audit, feeds))
    (ROOT / "stable-aarch64.buildinfo").write_text(build)
    manifest = {"checked_utc": datetime.datetime.now(datetime.timezone.utc).isoformat(),
                "latest_github_tags": latest, "stable": stable, "rc": rc, "nightly": nightly, "feed_observations": dbs}
    (ROOT / "upstream.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(latest)
    for record in dbs:
        print(record["url"], "matches ISO" if record["matches_iso"] else "changed")


if __name__ == "__main__":
    main()
