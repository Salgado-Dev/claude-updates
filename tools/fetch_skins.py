#!/usr/bin/env python3
"""Rebuild res/paintkits.txt and the menu thumbnails from the public CS2 item data.

    python tools/fetch_skins.py             # fetch what is missing
    python tools/fetch_skins.py --force     # re-download every image
    python tools/fetch_skins.py --no-images # database only

Data source: https://github.com/ByMykel/CSGO-API (MIT), the same item dump the
community sites read from. Images are Steam's economy CDN at 256px.

Output, all relative to the repo root:

    res/paintkits.txt      id,name,weapons,rarity,colour   (one line per kit)
    res/weapons/<def>.png  base weapon render, keyed by item definition index
    res/skins/<paint>.png  skin render, keyed by paint kit index

`weapons` is a semicolon separated list of definition indices, which is what
paintkits::matches() filters on. Kits that ship for a weapon the menu does not
list are dropped rather than shipped as dead weight.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

API = "https://raw.githubusercontent.com/ByMykel/CSGO-API/main/public/api/en"
ROOT = Path(__file__).resolve().parent.parent
RES = ROOT / "res"

# Item definition indices the skin page can key an override by. Guns first,
# then every knife: the knife block is where a loadout actually starts.
WEAPONS: dict[int, str] = {
    1: "Pistols", 2: "Pistols", 3: "Pistols", 4: "Pistols",
    30: "Pistols", 32: "Pistols", 36: "Pistols", 61: "Pistols",
    63: "Pistols", 64: "Pistols",
    17: "SMGs", 19: "SMGs", 23: "SMGs", 24: "SMGs",
    26: "SMGs", 33: "SMGs", 34: "SMGs",
    7: "Rifles", 8: "Rifles", 10: "Rifles", 13: "Rifles",
    16: "Rifles", 39: "Rifles", 60: "Rifles",
    9: "Snipers", 11: "Snipers", 38: "Snipers", 40: "Snipers",
    14: "Heavy", 25: "Heavy", 27: "Heavy", 28: "Heavy",
    29: "Heavy", 35: "Heavy",
    31: "Gear",
    500: "Knives", 503: "Knives", 505: "Knives", 506: "Knives",
    507: "Knives", 508: "Knives", 509: "Knives", 512: "Knives",
    514: "Knives", 515: "Knives", 516: "Knives", 517: "Knives",
    518: "Knives", 519: "Knives", 520: "Knives", 521: "Knives",
    522: "Knives", 523: "Knives", 525: "Knives", 526: "Knives",
}

SIZE_SUFFIX = "/256fx256f"
WORKERS = 16
RETRIES = 3


def fetch(url: str, tries: int = RETRIES) -> bytes:
    last: Exception | None = None
    for attempt in range(tries):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "claude-skinfetch/1.0"})
            with urllib.request.urlopen(req, timeout=45) as r:
                return r.read()
        except (urllib.error.URLError, TimeoutError, OSError) as exc:
            last = exc
            time.sleep(0.4 * (attempt + 1))
    raise RuntimeError(f"{url}: {last}")


def tidy(text: str) -> str:
    """Display name that survives the paintkits parser and the bitmap font."""
    text = text.replace("\u2605", "").strip()          # rarity star
    text = text.replace(",", ".")
    text = re.sub(r"\s+", " ", text)
    return text.encode("ascii", "ignore").decode("ascii").strip()


def load_json(name: str) -> list:
    print(f"  fetch {name}")
    return json.loads(fetch(f"{API}/{name}").decode("utf-8"))


def build_database() -> tuple[list[dict], dict[int, str], list[tuple[int, int, str]]]:
    skins = load_json("skins.json")
    base = load_json("base_weapons.json")

    weapon_images: dict[int, str] = {}
    for entry in base:
        try:
            idx = int(entry["def_index"])
        except (KeyError, TypeError, ValueError):
            continue
        if idx in WEAPONS and entry.get("image"):
            weapon_images[idx] = entry["image"]

    merged: dict[int, dict] = {}
    renders: list[tuple[int, int, str]] = []

    for skin in skins:
        try:
            paint = int(skin["paint_index"])
            def_index = int(skin["weapon"]["weapon_id"])
        except (KeyError, TypeError, ValueError):
            continue
        if def_index not in WEAPONS:
            continue

        rarity = skin.get("rarity") or {}
        colour = (rarity.get("color") or "#ffffff").lstrip("#").lower()
        if not re.fullmatch(r"[0-9a-f]{6}", colour):
            colour = "ffffff"

        # One paint kit covers a whole weapon family, so a kit is stored once
        # and carries every definition index that ships it. The render is per
        # pair: kit 44 is an AK on the rifle and a karambit on the knife.
        row = merged.get(paint)
        if row is None:
            merged[paint] = {
                "id": paint,
                "name": tidy(skin.get("name", f"kit {paint}")),
                "defs": [def_index],
                "rarity": tidy(rarity.get("name", "")),
                "colour": colour,
            }
        elif def_index not in row["defs"]:
            row["defs"].append(def_index)

        if skin.get("image"):
            renders.append((paint, def_index, skin["image"]))

    rows = [r for r in merged.values() if r["name"]]
    rows.sort(key=lambda r: (r["name"].lower(), r["id"]))
    return rows, weapon_images, renders


def write_paintkits(rows: list[dict], path: Path) -> None:
    lines = [
        "# res/paintkits.txt - generated by tools/fetch_skins.py, do not hand edit.",
        "#",
        "#   id,name,weapons,rarity,colour",
        "#",
        "# id       paint kit index written to m_nFallbackPaintKit",
        "# name     display label, ASCII only, no commas",
        "# weapons  semicolon separated item definition indices, empty = every gun",
        "# rarity   rarity label shown under the skin card, may be empty",
        "# colour   rarity colour as rrggbb, used for the card accent",
    ]
    for row in rows:
        defs = ";".join(str(d) for d in sorted(row["defs"]))
        lines.append(f'{row["id"]},{row["name"]},{defs},{row["rarity"]},{row["colour"]}')
    path.write_text("\n".join(lines) + "\n", encoding="ascii")
    print(f"  wrote {path.relative_to(ROOT)} ({len(rows)} kits)")


def sized_url(url: str) -> str:
    """Steam's economy CDN takes a size suffix; raw GitHub paths are exact."""
    if "steamstatic.com/economy/image/" in url and not url.endswith(SIZE_SUFFIX):
        return url + SIZE_SUFFIX
    return url


def download(url: str, dest: Path, force: bool) -> str | None:
    if not force and dest.is_file() and dest.stat().st_size > 512:
        return None
    try:
        blob = fetch(sized_url(url))
    except RuntimeError as exc:
        return str(exc)
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(blob)
    return None


def run_pool(jobs: list[tuple[str, Path]], label: str, force: bool) -> None:
    failed: list[str] = []

    def work(job: tuple[str, Path]) -> str | None:
        return download(job[0], job[1], force)

    with ThreadPoolExecutor(max_workers=WORKERS) as pool:
        for result in pool.map(work, jobs):
            if result is not None:
                failed.append(result)

    print(f"  {label}: {len(jobs) - len(failed)} ok, {len(failed)} failed")
    for line in failed[:8]:
        print(f"    {line}")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--force", action="store_true", help="re-download every image")
    ap.add_argument("--no-images", action="store_true", help="database only")
    args = ap.parse_args()

    RES.mkdir(parents=True, exist_ok=True)
    rows, weapon_images, renders = build_database()
    write_paintkits(rows, RES / "paintkits.txt")

    if args.no_images:
        return 0

    print(f"  {len(weapon_images)} weapon renders, {len(renders)} skin renders")
    run_pool([(url, RES / "weapons" / f"{idx}.png") for idx, url in sorted(weapon_images.items())],
             "weapons", args.force)
    run_pool([(url, RES / "skins" / f"{paint}_{def_index}.png")
              for paint, def_index, url in renders],
             "skins", args.force)
    return 0


if __name__ == "__main__":
    sys.exit(main())
