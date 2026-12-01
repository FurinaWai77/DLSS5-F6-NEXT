"""Assemble pinned MiCore files for native validation before creating an F6 overlay."""

import argparse
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import re
from urllib.request import Request, urlopen
from zipfile import ZipFile


ROOT = Path(__file__).resolve().parents[2]
PACKAGES = {
    "GIMI": (
        "SilentNightSound/GIMI-Package", "v8.9.4", "GIMI-PACKAGE-v8.9.4.zip",
        "5c5328968d189726660337d1a00cbef895bd8120",
        "e78089067e4852ee672f0062e41a1c1d0351ecc421c1fc7cdb90832b0f3f6da8",
    ),
    "SRMI": (
        "SpectrumQT/SRMI-Package", "v2.4.3", "SRMI-TEST-PACKAGE-v2.4.3.zip",
        "5ed58b01dec8332db785f0654bbab03f96f5c8df",
        "71a22e633a88c6b8bb2a154d91e2b91e18d8e8124575fe84e34d816f285f3a3e",
    ),
}
UPSTREAM_LICENSE_SHA = "3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986"
APMI_REPOSITORY = "loyal37/APMI-Package"
APMI_COMMIT = "b7a19b6e5514d7dc390ea8c957f96b6a5d4b66d8"
APMI_ARCHIVE_SHA = "08638087f78fff16cb875d9482e17d0bf010b77f553b348e34fa99349c22b242"


def download(url: str, expected_sha: str) -> bytes:
    request = Request(url, headers={"User-Agent": "F6-MI-Corpus/1.0"})
    with urlopen(request, timeout=20) as response:
        data = response.read(50 * 1024 * 1024 + 1)
    observed_sha = hashlib.sha256(data).hexdigest()
    if observed_sha != expected_sha:
        raise ValueError(f"Upstream SHA256 mismatch for {url}: expected {expected_sha}, got {observed_sha}")
    return data


def read_upstream_core(importer: str) -> tuple[str, dict[str, bytes]]:
    if importer == "APMI":
        repository, commit = APMI_REPOSITORY, APMI_COMMIT
        archive_sha = APMI_ARCHIVE_SHA
        url = f"https://codeload.github.com/{repository}/zip/{commit}"
        prefix = f"APMI-Package-{commit}/"
    else:
        repository, release, asset, commit, archive_sha = PACKAGES[importer]
        url = f"https://github.com/{repository}/releases/download/{release}/{asset}"
        prefix = ""
    project = f"https://github.com/{repository}"
    archive_bytes = download(url, archive_sha)
    payload = {}
    seen = set()
    with ZipFile(io.BytesIO(archive_bytes)) as archive:
        for entry in archive.infolist():
            if not entry.filename.startswith(prefix) or entry.is_dir():
                continue
            name = entry.filename[len(prefix):]
            if (name != "d3dx.ini" and not name.startswith(f"Core/{importer}/") and
                    not (importer == "APMI" and name in {"LICENSE", "UPSTREAM.json"})):
                continue
            parts = name.split("/")
            if (any(not part or part.startswith(".") or part.endswith((".", " "))
                    or part.lower() in {"mods", "test", "tests", "examples"}
                    or re.search(r'[<>:"\\|?*\x00-\x1f]', part) for part in parts)
                    or PurePosixPath(name).suffix.lower() in {".dll", ".exe", ".asi", ".zip"}
                    or "phoenix" in name.lower() or name.casefold() in seen):
                raise ValueError(f"Unexpected {importer} archive entry: {name}")
            seen.add(name.casefold())
            payload[name] = archive.read(entry)
    if "d3dx.ini" not in payload or f"Core/{importer}/main.ini" not in payload:
        raise ValueError(f"Missing {importer} host or main INI")
    if importer == "APMI":
        if not {"UPSTREAM.json", "LICENSE"} <= payload.keys():
            raise ValueError("Missing APMI provenance or license")
    else:
        payload["LICENSE"] = download(
            f"https://raw.githubusercontent.com/{repository}/{commit}/LICENSE", UPSTREAM_LICENSE_SHA
        )
    return f"{project}/tree/{commit}", payload


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new directory for core files and the pending manifest")
    parser.add_argument("--runtime-sha256", required=True, help="full SHA256 of the Lib candidate to validate")
    args = parser.parse_args()
    if not re.fullmatch(r"[0-9a-fA-F]{64}", args.runtime_sha256):
        parser.error("--runtime-sha256 must be a full SHA256")
    if args.output.exists():
        parser.error("output directory already exists")

    sources = {importer: read_upstream_core(importer) for importer in (*PACKAGES, "APMI")}
    sources["ZZMI"] = ("F6 native DX12 host, configs/zenless-zone-zero/MiCore/ZZMI", {
        "d3dx.ini": (ROOT / "configs/zenless-zone-zero/MiCore/ZZMI/d3dx.ini").read_bytes(),
        "LICENSE": (ROOT / "LICENSE").read_bytes(),
    })
    args.output.mkdir()
    games = {}
    for importer, (source, payload) in sources.items():
        pins = {}
        for name, data in sorted(payload.items()):
            destination = args.output / importer / name
            destination.parent.mkdir(parents=True, exist_ok=True)
            with destination.open("xb") as stream:
                stream.write(data)
            pins[name] = hashlib.sha256(data).hexdigest()
        games[importer] = {"source": source, "nativePackageVerified": False, "files": pins}
    manifest = {"runtimeSha256": args.runtime_sha256.lower(), "games": games}
    with (args.output / "manifest.pending.json").open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(manifest, stream, indent=2)
        stream.write("\n")


if __name__ == "__main__":
    main()
