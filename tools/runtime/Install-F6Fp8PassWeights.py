"""Install only wilsjo2 v0.10.1 FP8 sets 5/6; no upstream ZIP is saved.

Build the production manifest checker with Run-CommonCoreTests.ps1
-SuiteName Fp8ManifestParse,Fp8ManifestNoFallback -SkipSharedRegression.
With no installation root, install only the reusable project lib source.
An explicit installation root and reviewed DLL hash enable hard links beside
the current F6-ASI DLL and its three sanctioned cache links. Run without a
concurrent launcher/deployer. Use --verify-only for offline readback.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile


VERSION = "v0.10.1"
ARCHIVE_URL = ("https://github.com/wilsjo2/OptiScaler-DLSSNR-PreSR-Multipass/"
               "releases/download/v0.10.1/OptiScaler-NR-v0.10.1.zip")
ARCHIVE_SHA = "14c7ed4890fc9a139bea5126ef82c2ce56a97da09c870643d30626f55993045d"
ARCHIVE_SIZE = 1119087320
BLOCK = 1024 * 1024
MANIFEST_SHA = "4aa05a1df932be06782208adfeaab5b64141b8a0af2b6601bf5b4066bc599190"
ASSETS = {
    "fp8_set5.bin": (147719168, "349a9665f25322f51e140659100dc00f8774e6e526aa22d265ff2d3592606bd5"),
    "fp8_set5.txt": (15907, MANIFEST_SHA),
    "fp8_set6.bin": (147719168, "2a1afd7cd96788cac400bca554d03eb8749ba3b8b3656e439fdc2660ab7153b8"),
    "fp8_set6.txt": (15907, MANIFEST_SHA),
}
RUNTIME_ASSETS = Path("OptiScaler/nvfp4/fp8")
PROJECT_LIB = Path(__file__).resolve().parents[2] / "lib"
SOURCE = PROJECT_LIB / f"FP8-PassInOne-{VERSION}" / RUNTIME_ASSETS
GAMES = {"nap_cn", "hk4e_cn", "hkrpg_bilibili"}


def check_path(path, *, directory=True):
    for entry in (*reversed(path.parents), path):
        meta = entry.lstat()
        if meta.st_file_attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT:
            raise ValueError(f"Reparse point is not allowed: {entry}")
        is_directory = directory or entry != path
        if not (stat.S_ISDIR(meta.st_mode) if is_directory else stat.S_ISREG(meta.st_mode)):
            raise ValueError(f"Unexpected file type: {entry}")


def sha256(path):
    with path.open("rb") as contents:
        return hashlib.file_digest(contents, "sha256").hexdigest()


def make_source_parent():
    parent = PROJECT_LIB
    for component in SOURCE.parent.relative_to(PROJECT_LIB).parts:
        parent /= component
        parent.mkdir(exist_ok=True)
        check_path(parent)


def check_assets(folder, checker):
    check_path(folder)
    if {entry.name for entry in folder.iterdir()} != ASSETS.keys():
        raise ValueError(f"Expected exactly the four v0.10.1 FP8 assets in {folder}")
    for name, (size, digest) in ASSETS.items():
        asset = folder / name
        check_path(asset, directory=False)
        if asset.stat().st_size != size or sha256(asset) != digest:
            raise ValueError(f"Pinned size or SHA256 mismatch: {asset}")
    return subprocess.check_output(
        [checker, "--check-existing", folder.parent], text=True, timeout=30
    ).splitlines()


def copy_assets(payload, folder):
    with payload:
        for name, (size, _) in ASSETS.items():
            with (folder / name).open("xb") as asset:
                remaining = size
                while remaining:
                    chunk = payload.read(min(BLOCK, remaining))
                    if not chunk:
                        raise ValueError(f"Truncated ZIP member: {name}")
                    asset.write(chunk)
                    remaining -= len(chunk)
        if payload.read(1):
            raise ValueError("Unexpected extra bytes in streamed ZIP members")


def fetch_assets(folder):
    system = Path(os.environ["SystemRoot"]) / "System32"
    download = [system / "curl.exe", "--fail", "--silent", "--show-error", "--location",
                "--connect-timeout", "15", "--max-time", "360", "--max-filesize",
                str(ARCHIVE_SIZE), ARCHIVE_URL]
    unpack = [system / "tar.exe", "-xOf", "-", "--"] + [
        f"{RUNTIME_ASSETS.as_posix()}/{name}" for name in ASSETS
    ]
    digest = hashlib.sha256()
    size = 0
    with ThreadPoolExecutor(max_workers=1) as pool:
        with subprocess.Popen(unpack, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as decoder:
            with subprocess.Popen(download, stdout=subprocess.PIPE) as remote:
                try:
                    extracted = pool.submit(copy_assets, decoder.stdout, folder)
                    while chunk := remote.stdout.read(BLOCK):
                        size += len(chunk)
                        if size > ARCHIVE_SIZE:
                            raise ValueError("Release ZIP exceeds its pinned size")
                        digest.update(chunk)
                        if extracted.done() and extracted.exception():
                            extracted.result()
                        decoder.stdin.write(chunk)
                    decoder.stdin.close()
                    if remote.wait(timeout=10) or size != ARCHIVE_SIZE or digest.hexdigest() != ARCHIVE_SHA:
                        raise ValueError("Release ZIP download failed or does not match the pinned size/SHA256")
                    extracted.result(timeout=30)
                    if decoder.wait(timeout=10):
                        raise ValueError("Could not extract all four FP8 ZIP members")
                finally:
                    for process in (remote, decoder):
                        if process.poll() is None:
                            process.kill()


def runtime_folders(installation, expected):
    system = Path(os.environ["SystemRoot"]) / "System32"
    dll = installation / "OptiScaler/local/F6-ASI/OptiScaler.dll"
    check_path(dll, directory=False)
    if sha256(dll) != expected:
        raise ValueError(f"Installed DLL does not match the supplied SHA256: {dll}")
    raw_links = subprocess.check_output([system / "fsutil.exe", "hardlink", "list", dll],
                                        text=True, timeout=10).splitlines()
    if len(raw_links) != 4 or any(not re.fullmatch(r"\\[^\\].*", path) for path in raw_links):
        raise ValueError("Expected exactly the F6-ASI DLL and its three cache links")
    links = {Path(dll.drive + path) for path in raw_links}
    if dll not in links:
        raise ValueError(f"Missing F6-ASI DLL hard-link owner: {dll}")
    cache = installation / "cache/games"
    found = set()
    slots = set()
    for link in links - {dll}:
        parts = link.relative_to(cache).parts
        if (len(parts) != 4 or parts[0] not in GAMES or parts[1] != "OptiRuntime" or
                not re.fullmatch(r"[0-9a-fA-F]{16}", parts[2]) or parts[3] != dll.name):
            raise ValueError(f"Unexpected F6-ASI cache link: {link}")
        check_path(link, directory=False)
        if not link.samefile(dll):
            raise ValueError(f"Cache DLL is not an F6-ASI hard link: {link}")
        found.add(parts[0])
        slots.add(parts[2].upper())
    if found != GAMES or len(slots) != 1:
        raise ValueError("Missing sanctioned games or diverging cache slot IDs")
    return sorted(link.parent / RUNTIME_ASSETS for link in links)


def plan_links(folders, *, verify_only):
    missing = []
    for folder in folders:
        check_path(folder.parent)
        if folder.parent.stat().st_dev != PROJECT_LIB.stat().st_dev:
            raise ValueError(f"Runtime and project lib must be on the same volume: {folder}")
        if os.path.lexists(folder):
            check_path(folder)
        for name in ASSETS:
            target = folder / name
            source = SOURCE / name
            if os.path.lexists(target):
                check_path(target, directory=False)
                if not source.exists() or not target.samefile(source):
                    raise ValueError(f"Will not replace an existing runtime asset: {target}")
            elif verify_only:
                raise ValueError(f"Missing runtime asset: {target}")
            else:
                missing.append(target)
    return missing


def publish_links(folders, checker, *, verify_only):
    created = []
    try:
        for target in plan_links(folders, verify_only=verify_only):
            target.parent.mkdir(exist_ok=True)
            check_path(target.parent)
            os.link(SOURCE / target.name, target)
            created.append(target)
        plan_links(folders, verify_only=True)
        for folder in folders:
            subprocess.run([checker, "--check-existing", folder.parent], stdout=subprocess.DEVNULL,
                           check=True, timeout=30)
    except (OSError, ValueError, subprocess.SubprocessError):
        for target in reversed(created):
            if target.samefile(SOURCE / target.name):
                target.unlink()
        raise
    return len(created)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest-checker", type=Path, required=True)
    parser.add_argument("--installation-root", type=Path)
    parser.add_argument("--dll-sha256")
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args()
    if sys.platform != "win32":
        parser.error("This installer requires Windows and an NTFS project lib")
    if bool(args.installation_root) != bool(args.dll_sha256) or (
            args.dll_sha256 and not re.fullmatch(r"[0-9a-fA-F]{64}", args.dll_sha256)):
        parser.error("Provide --installation-root and an exact --dll-sha256 together")

    checker = args.manifest_checker.absolute()
    check_path(checker, directory=False)
    if not args.verify_only:
        PROJECT_LIB.mkdir(exist_ok=True)
    check_path(PROJECT_LIB)
    folders = []
    if args.installation_root:
        folders = runtime_folders(args.installation_root.absolute(), args.dll_sha256.lower())
        plan_links(folders, verify_only=args.verify_only)

    fetched = not args.verify_only and not os.path.lexists(SOURCE)
    if fetched:
        with tempfile.TemporaryDirectory(prefix=".fp8-pass-download-", dir=PROJECT_LIB) as temporary:
            stage = Path(temporary) / RUNTIME_ASSETS
            stage.mkdir(parents=True)
            fetch_assets(stage)
            models = check_assets(stage, checker)
            make_source_parent()
            stage.rename(SOURCE)
    else:
        models = check_assets(SOURCE, checker)

    if args.installation_root and folders != runtime_folders(args.installation_root.absolute(), args.dll_sha256.lower()):
        raise ValueError("Sanctioned runtime paths changed during asset preparation")
    created = publish_links(folders, checker, verify_only=args.verify_only)
    print(json.dumps({"release": VERSION, "archiveSha256": ARCHIVE_SHA, "archiveStreamVerified": fetched,
                      "source": str(SOURCE),
                      "files": {name: {"bytes": size, "sha256": digest} for name, (size, digest) in ASSETS.items()},
                      "models": models, "runtimeDllSha256": args.dll_sha256,
                      "verifiedRuntimePaths": [str(folder) for folder in folders], "createdHardLinks": created}, indent=2))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(f"FP8 weight installation failed: {error}")
