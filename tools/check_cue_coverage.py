#!/usr/bin/env python3
"""Check that every cue row can actually be heard.

For each row in `kCueTable` (src/accessibility/emerald_cues.cpp) the asset it
names must be either:

  * packaged — `assets/a11y/sfx/<asset>.ogg` or `.wav` is in the APK (or in the
    assets directory when --apk is not given), or
  * a documented tone fallback — `A11yCues.java` has an explicit `case "<asset>":`
    in its tone selection AND `docs/a11y-sfx.md` names the asset in its
    "No asset? Synthesized fallback" section.

A cue that satisfies neither is a cue that can go silent: a packaging mistake
removes the file, the generic default tone does not identify the event, and
nothing in CI notices. Run it against the built APK in CI:

    python3 tools/check_cue_coverage.py --apk app-debug.apk

or against the source tree while developing:

    python3 tools/check_cue_coverage.py

Exits 0 when every row is covered, 1 when any row is not, 2 on a usage error.
Standard library only, so a build runner can run it without installing anything.
"""

from __future__ import annotations

import argparse
import re
import sys
import zipfile
from pathlib import Path

DEFAULT_SOURCE = "src/accessibility/emerald_cues.cpp"
DEFAULT_JAVA = (
    "android/app/src/main/java/com/mstan/emeraldrecomp/accessibility/A11yCues.java"
)
DEFAULT_DOCS = "docs/a11y-sfx.md"
DEFAULT_ASSETS = "android/app/src/main/assets/a11y/sfx"
APK_ASSET_DIR = "assets/a11y/sfx/"

ROW_RE = re.compile(r'\{\s*"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*\d+\s*,\s*\d+\s*,')
ASSET_SWITCH_RE = re.compile(r"switch\s*\(\s*asset\s*\)\s*\{(.*?)default\s*:", re.S)
CASE_RE = re.compile(r'case\s+"([^"]+)"\s*:')
DOC_SECTION_RE = re.compile(
    r"##\s+No asset\?\s+Synthesized fallback(.*?)(?=\n##\s|\Z)", re.S
)


def cue_rows(source_path: Path) -> list[tuple[str, str]]:
    """(cue name, asset name) for every row of kCueTable, in order."""
    text = source_path.read_text(encoding="utf-8")
    start = text.find("kCueTable[]")
    if start < 0:
        raise SystemExit(f"error: kCueTable not found in {source_path}")
    end = text.find("};", start)
    if end < 0:
        raise SystemExit(f"error: kCueTable is not terminated in {source_path}")
    rows = ROW_RE.findall(text[start:end])
    if not rows:
        raise SystemExit(f"error: no cue rows parsed from {source_path}")
    return rows


def tone_cases(java_path: Path) -> set[str]:
    """Asset names with an explicit tone case (the generic default excluded)."""
    text = java_path.read_text(encoding="utf-8")
    match = ASSET_SWITCH_RE.search(text)
    if not match:
        raise SystemExit(f"error: switch (asset) with a default not found in {java_path}")
    return set(CASE_RE.findall(match.group(1)))


def documented_fallbacks(docs_path: Path) -> set[str]:
    """Asset names mentioned in the fallback section of the cue docs."""
    text = docs_path.read_text(encoding="utf-8")
    match = DOC_SECTION_RE.search(text)
    if not match:
        raise SystemExit(f"error: fallback section not found in {docs_path}")
    return set(re.findall(r"`([a-z_]+)`", match.group(1)))


def apk_assets(apk_path: Path) -> set[str]:
    """Asset names packaged in the APK, from its zip entry list."""
    try:
        with zipfile.ZipFile(apk_path) as archive:
            names = archive.namelist()
    except (OSError, zipfile.BadZipFile) as exc:
        raise SystemExit(f"error: cannot read APK {apk_path}: {exc}") from exc
    found: set[str] = set()
    for name in names:
        if not name.startswith(APK_ASSET_DIR):
            continue
        base = name[len(APK_ASSET_DIR) :]
        stem, dot, extension = base.rpartition(".")
        if dot and extension in ("ogg", "wav"):
            found.add(stem)
    return found


def directory_assets(asset_dir: Path) -> set[str]:
    if not asset_dir.is_dir():
        raise SystemExit(f"error: assets directory not found: {asset_dir}")
    return {
        p.stem
        for p in asset_dir.iterdir()
        if p.is_file() and p.suffix in (".ogg", ".wav")
    }


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--apk", type=Path, help="built APK to inspect")
    parser.add_argument("--assets", type=Path, default=Path(DEFAULT_ASSETS),
                        help=f"asset directory when --apk is absent (default: {DEFAULT_ASSETS})")
    parser.add_argument("--source", type=Path, default=Path(DEFAULT_SOURCE))
    parser.add_argument("--java", type=Path, default=Path(DEFAULT_JAVA))
    parser.add_argument("--docs", type=Path, default=Path(DEFAULT_DOCS))
    args = parser.parse_args(argv)

    rows = cue_rows(args.source)
    packaged = apk_assets(args.apk) if args.apk else directory_assets(args.assets)
    cases = tone_cases(args.java)
    documented = documented_fallbacks(args.docs)

    missing: list[str] = []
    fallback_undocumented: list[str] = []
    reads = 0
    for cue, asset in rows:
        if asset in packaged:
            reads += 1
            status = f"packaged ({asset}.ogg|.wav)"
        elif asset in cases and asset in documented:
            status = f"tone fallback documented ({asset})"
        elif asset in cases:
            fallback_undocumented.append(asset)
            status = "FAIL: tone case exists but the fallback is not documented"
        else:
            missing.append(asset)
            status = "FAIL: no packaged sound and no explicit tone case"
        print(f"{cue:<16} {asset:<14} {status}")

    print()
    print(f"{len(rows)} cue rows: {reads} packaged, "
          f"{len(rows) - reads - len(missing) - len(fallback_undocumented)} documented fallbacks, "
          f"{len(missing)} without a sound, {len(fallback_undocumented)} without docs")

    if missing or fallback_undocumented:
        for asset in missing:
            print(f"::error::cue asset '{asset}' is neither packaged nor given a tone fallback")
        for asset in fallback_undocumented:
            print(f"::error::cue asset '{asset}' has a tone case but no documented fallback")
        return 1
    print("every cue row can be heard: a packaged sound or a documented fallback")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
