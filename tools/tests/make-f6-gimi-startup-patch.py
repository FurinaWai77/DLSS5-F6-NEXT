import argparse
import difflib
import hashlib
import subprocess
import tempfile
from pathlib import Path


EXPECTED_BASE = "06A3AFF793B5800E61E2CEAB576C63A17008CA5BB6B67D1708273E8052ACA6D4"


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest().upper()


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate and verify a tracked F6 GIMI startup patch.")
    parser.add_argument("--base", type=Path, required=True)
    parser.add_argument("--file", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--postimage-sha256", required=True)
    args = parser.parse_args()

    base = args.base.resolve(strict=True)
    postimage = args.file.resolve(strict=True)
    output = args.output.resolve()
    before = base.read_bytes()
    after = postimage.read_bytes()
    if digest(before) != EXPECTED_BASE:
        raise SystemExit(f"base SHA256 mismatch: {digest(before)}")
    expected = args.postimage_sha256.upper()
    if digest(after) != expected:
        raise SystemExit(f"postimage SHA256 mismatch: {digest(after)}")
    if before == after:
        raise SystemExit("base and postimage are identical")
    if output.exists():
        raise SystemExit(f"refusing to overwrite existing patch: {output}")
    output.parent.mkdir(parents=True, exist_ok=True)

    patch = b"".join(difflib.diff_bytes(
        difflib.unified_diff,
        before.splitlines(keepends=True),
        after.splitlines(keepends=True),
        b"a/OptiScaler/mods/gimi/GimiRuntime.cpp",
        b"b/OptiScaler/mods/gimi/GimiRuntime.cpp",
    ))
    if not patch:
        raise SystemExit("empty patch")
    output.write_bytes(patch)

    with tempfile.TemporaryDirectory(prefix="f6-gimi-patch-") as directory:
        root = Path(directory)
        target = root / "OptiScaler" / "mods" / "gimi" / "GimiRuntime.cpp"
        target.parent.mkdir(parents=True)
        target.write_bytes(before)
        subprocess.run(["git", "apply", "--check", str(output)], cwd=root, check=True)
        subprocess.run(["git", "apply", str(output)], cwd=root, check=True)
        if digest(target.read_bytes()) != expected:
            raise SystemExit("forward application did not produce the requested postimage")
        subprocess.run(["git", "apply", "--reverse", str(output)], cwd=root, check=True)
        if digest(target.read_bytes()) != EXPECTED_BASE:
            raise SystemExit("reverse application did not restore the frozen base")

    print(f"base_sha256={EXPECTED_BASE}")
    print(f"postimage_sha256={expected}")
    print(f"patch={output}")
    print(f"patch_sha256={digest(patch)}")
    print("forward_sha256_verified=true")
    print("reverse_sha256_verified=true")


if __name__ == "__main__":
    main()
