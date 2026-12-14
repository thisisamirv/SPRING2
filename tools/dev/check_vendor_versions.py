#!/usr/bin/env python3
"""Compare vendored library / host-tool / test-support VERSION.txt files to upstream.

Reads each tracked VERSION.txt file, queries GitHub for the latest release tag
(or tip commit), and reports whether an update appears available.

Examples:
  python tools/dev/check_vendor_versions.py
  python tools/dev/check_vendor_versions.py --markdown out/vendor-report.md

Exit codes:
  0  checks completed (updates reported via output / markdown; no lookup errors)
  1  one or more VERSION lookups failed
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
import urllib.error
import urllib.request
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parents[2]
GITHUB_API = "https://api.github.com"


@dataclass(frozen=True)
class Check:
    path: str
    github: str
    kind: str  # release_tag | tag | commit | tip_info
    name: str = ""
    note: str = ""


# Kind meanings:
#   release_tag  – GitHub "latest" release tag_name
#   tag          – newest non-prerelease-looking tag (for repos without Releases)
#   commit       – compare VERSION.txt (short SHA) to tip of ref (default master)
#   tip_info     – report tip commit only; VERSION.txt is an API string that
#                  rarely moves (e.g. cloudflare/zlib stays on zlib 1.2.8)
CHECKS: tuple[Check, ...] = (
    # Use VERSION.txt (not VERSION): on Windows case-insensitive FS, a bare
    # VERSION next to -I vendor/zstd shadows the C++20 <version> header.
    Check("vendor/zstd/VERSION.txt", "facebook/zstd", "release_tag", "zstd"),
    Check(
        "vendor/libdeflate/VERSION.txt",
        "ebiggers/libdeflate",
        "release_tag",
        "libdeflate",
    ),
    Check(
        "vendor/libarchive/VERSION.txt",
        "libarchive/libarchive",
        "release_tag",
        "libarchive",
    ),
    Check("vendor/libbsc/VERSION.txt", "IlyaGrebnov/libbsc", "release_tag", "libbsc"),
    Check(
        "vendor/cloudflare_zlib/VERSION.txt",
        "cloudflare/zlib",
        "tip_info",
        "cloudflare_zlib",
        note="VERSION.txt is the zlib API string; Cloudflare rarely bumps it.",
    ),
    Check(
        "vendor/indexed_bzip2/VERSION.txt",
        "mxmlnkn/rapidgzip",
        "release_tag",
        "indexed_bzip2 (rapidgzip)",
    ),
    Check(
        "vendor/indexed_bzip2/isa-l/VERSION.txt",
        "intel/isa-l",
        "release_tag",
        "isa-l",
    ),
    Check(
        "vendor/pthash/VERSION.txt",
        "jermp/pthash",
        "commit",
        "pthash",
        note="Post-v2.0.0 lambda/PHOBIC line; compare short SHA to master tip.",
    ),
    Check("tools/host/ninja/VERSION.txt", "ninja-build/ninja", "release_tag", "ninja"),
    Check(
        "tools/host/nasm/VERSION.txt",
        "netwide-assembler/nasm",
        "tag",
        "nasm",
        note="Uses git tags (nasm-X.Y); Releases API is empty.",
    ),
    Check(
        "tests/support/VERSION.txt",
        "doctest/doctest",
        "release_tag",
        "doctest",
        note="Single-header copy at tests/support/doctest.h.",
    ),
)


@dataclass
class Result:
    name: str
    path: str
    local: str
    upstream: str
    status: str  # current | update | info | error
    detail: str = ""
    url: str = ""


def read_version(path: Path) -> str:
    text = path.read_text(encoding="utf-8").strip()
    if not text:
        raise ValueError(f"empty VERSION.txt file: {path}")
    return text.splitlines()[0].strip()


def github_headers() -> dict[str, str]:
    headers = {
        "Accept": "application/vnd.github+json",
        "User-Agent": "spring2-vendor-version-check",
        "X-GitHub-Api-Version": "2022-11-28",
    }
    token = os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN")
    if token:
        headers["Authorization"] = f"Bearer {token}"
    return headers


def github_get(path: str) -> Any:
    url = f"{GITHUB_API}{path}"
    req = urllib.request.Request(url, headers=github_headers())
    try:
        with urllib.request.urlopen(req, timeout=45) as resp:
            return json.load(resp)
    except urllib.error.HTTPError as exc:
        body = exc.read().decode("utf-8", "replace")
        raise RuntimeError(f"GET {path} failed: HTTP {exc.code}: {body}") from exc


def normalize_tag(tag: str) -> str:
    tag = tag.strip()
    tag = re.sub(r"^refs/tags/", "", tag)
    # rapidgzip-v0.16.2, nasm-3.01, v1.6.0
    tag = re.sub(
        r"^(rapidgzip-v|rapidgzip-|nasm-|v)",
        "",
        tag,
        flags=re.IGNORECASE,
    )
    return tag.strip()


def is_prerelease_tag(tag: str) -> bool:
    lower = tag.lower()
    if lower in {"verified", "latest", "stable"}:
        return True
    return bool(
        re.search(r"(rc|alpha|beta|pre|preview|snapshot)(\d|\b|_|-)", lower)
        or lower.endswith(("rc", "alpha", "beta"))
    )


def parse_version_tuple(version: str) -> tuple[int, ...]:
    nums = [int(x) for x in re.findall(r"\d+", version)]
    if not nums:
        raise ValueError(f"no numeric version in {version!r}")
    return tuple(nums)


def version_sort_key(version: str) -> tuple[tuple[int, ...], int, tuple[int, ...]]:
    """Semver-ish ordering: 1.4.0 > 1.4.0-rc.1 (release after prerelease)."""
    normalized = normalize_tag(version)
    match = re.match(r"^(\d+(?:\.\d+)*)(?:[-_.]+(.+))?$", normalized)
    if not match:
        return (parse_version_tuple(normalized), 1, ())
    base = tuple(int(part) for part in match.group(1).split("."))
    prerelease = match.group(2)
    if prerelease is None:
        return (base, 1, ())
    pre_nums = tuple(int(x) for x in re.findall(r"\d+", prerelease))
    return (base, 0, pre_nums)


def version_is_newer(upstream: str, local: str) -> bool:
    try:
        return version_sort_key(upstream) > version_sort_key(local)
    except ValueError:
        return normalize_tag(upstream) != normalize_tag(local)


def commit_is_current(local: str, tip_sha: str) -> bool:
    local = local.lower().strip()
    tip = tip_sha.lower().strip()
    # Require a real short SHA prefix so "abc" cannot false-match tip "abcdef...".
    if len(local) < 7 or not tip:
        return False
    n = min(len(local), len(tip))
    return tip[:n] == local[:n]


def latest_release_tag(repo: str) -> tuple[str, str]:
    data = github_get(f"/repos/{repo}/releases/latest")
    tag = data.get("tag_name") or ""
    html = data.get("html_url") or f"https://github.com/{repo}/releases"
    if not tag:
        raise RuntimeError(f"no latest release tag for {repo}")
    return tag, html


def latest_stable_tag(repo: str) -> tuple[str, str]:
    candidates: list[str] = []
    page = 1
    while page <= 10:
        tags = github_get(f"/repos/{repo}/tags?per_page=100&page={page}")
        if not isinstance(tags, list) or not tags:
            break
        for entry in tags:
            name = entry.get("name") or ""
            if not name or is_prerelease_tag(name):
                continue
            if not re.search(r"\d", name):
                continue
            candidates.append(name)
        if len(tags) < 100:
            break
        page += 1
    if not candidates:
        raise RuntimeError(f"no stable version-like tags for {repo}")
    best = max(candidates, key=lambda t: version_sort_key(t))
    return best, f"https://github.com/{repo}/releases/tag/{best}"


def default_branch(repo: str) -> str:
    data = github_get(f"/repos/{repo}")
    branch = data.get("default_branch") or "master"
    return str(branch)


def tip_commit(repo: str, ref: str | None = None) -> tuple[str, str, str]:
    branch = ref or default_branch(repo)
    data = github_get(f"/repos/{repo}/commits/{branch}")
    sha = data.get("sha") or ""
    date = (
        ((data.get("commit") or {}).get("committer") or {}).get("date")
        or ((data.get("commit") or {}).get("author") or {}).get("date")
        or ""
    )
    html = data.get("html_url") or f"https://github.com/{repo}/commit/{sha}"
    if not sha:
        raise RuntimeError(f"no tip commit for {repo}@{branch}")
    return sha, date, html


def run_check(check: Check) -> Result:
    name = check.name or check.path
    version_path = REPO_ROOT / check.path
    url = f"https://github.com/{check.github}"
    try:
        local = read_version(version_path)
    except Exception as exc:  # noqa: BLE001 - report path errors in Result
        return Result(name, check.path, "", "", "error", str(exc), url)

    try:
        if check.kind in ("release_tag", "tag"):
            if check.kind == "release_tag":
                raw, url = latest_release_tag(check.github)
                source = "release"
            else:
                raw, url = latest_stable_tag(check.github)
                source = "tag"
            upstream = normalize_tag(raw)
            local_n = normalize_tag(local)
            try:
                up_key = version_sort_key(upstream)
                loc_key = version_sort_key(local_n)
            except ValueError:
                status = "update" if upstream != local_n else "current"
                detail = f"latest {source} {raw}"
            else:
                if up_key > loc_key:
                    status, detail = "update", f"latest {source} {raw}"
                elif up_key == loc_key:
                    status, detail = "current", f"latest {source} {raw}"
                else:
                    status, detail = (
                        "info",
                        f"local {local} is ahead of latest {source} {raw}",
                    )
            return Result(name, check.path, local, upstream, status, detail, url)

        if check.kind == "commit":
            sha, date, url = tip_commit(check.github)
            upstream = sha[:12]
            tip_label = f"default-branch tip {upstream} ({date})"
            if commit_is_current(local, sha):
                status, detail = "current", tip_label
            else:
                status, detail = "update", tip_label
            if check.note:
                detail = f"{detail}. {check.note}"
            return Result(name, check.path, local, upstream, status, detail, url)

        if check.kind == "tip_info":
            sha, date, url = tip_commit(check.github)
            upstream = sha[:12]
            detail = f"upstream tip {upstream} ({date})"
            if check.note:
                detail = f"{detail}. {check.note}"
            return Result(name, check.path, local, upstream, "info", detail, url)

        return Result(
            name, check.path, local, "", "error", f"unknown kind {check.kind}", url
        )
    except Exception as exc:  # noqa: BLE001
        return Result(name, check.path, local, "", "error", str(exc), url)


def render_markdown(results: list[Result]) -> str:
    lines = [
        "# Vendor / host tool version check",
        "",
        "| Component | Local | Upstream | Status | Detail |",
        "| :--- | :--- | :--- | :--- | :--- |",
    ]
    for r in results:
        detail = r.detail.replace("|", "\\|")
        link = f"[upstream]({r.url})" if r.url else ""
        extra = f"{detail} {link}".strip()
        lines.append(
            f"| `{r.name}` | `{r.local}` | `{r.upstream}` | **{r.status}** | {extra} |"
        )
    updates = [r for r in results if r.status == "update"]
    errors = [r for r in results if r.status == "error"]
    lines.extend(["", "## Summary", ""])
    if updates:
        lines.append(f"- Updates available: **{len(updates)}**")
        for r in updates:
            lines.append(f"  - `{r.path}`: `{r.local}` → `{r.upstream}`")
    else:
        lines.append("- No actionable version updates detected.")
    if errors:
        lines.append(f"- Lookup errors: **{len(errors)}**")
        for r in errors:
            lines.append(f"  - `{r.path}`: {r.detail}")
    lines.append("")
    lines.append(
        "This report is produced by `tools/dev/check_vendor_versions.py`. "
        "Dependabot still covers GitHub Actions and `docs/` Python deps."
    )
    lines.append("")
    return "\n".join(lines)


def write_github_output(updates: bool, errors: bool) -> None:
    out = os.environ.get("GITHUB_OUTPUT")
    if not out:
        return
    with open(out, "a", encoding="utf-8") as handle:
        handle.write(f"updates={'true' if updates else 'false'}\n")
        handle.write(f"errors={'true' if errors else 'false'}\n")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--markdown",
        type=Path,
        help="Write a Markdown report to this path",
    )
    parser.add_argument(
        "--json",
        type=Path,
        help="Write JSON results to this path",
    )
    args = parser.parse_args(argv)

    results = [run_check(check) for check in CHECKS]
    updates = any(r.status == "update" for r in results)
    errors = any(r.status == "error" for r in results)
    report = render_markdown(results)
    print(report)
    write_github_output(updates, errors)

    if args.markdown:
        args.markdown.parent.mkdir(parents=True, exist_ok=True)
        args.markdown.write_text(report, encoding="utf-8")
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        payload = [asdict(r) for r in results]
        args.json.write_text(json.dumps(payload, indent=2) + "\n", encoding="utf-8")

    # CI reads GITHUB_OUTPUT even when this process exits non-zero.
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
