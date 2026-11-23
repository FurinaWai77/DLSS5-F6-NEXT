import argparse
import collections
import io
import json
import pathlib
import shutil
import struct
import zipfile


def entries(archive):
    result = {}
    for item in archive.infolist():
        if item.is_dir():
            continue
        parts = item.filename.split("/")
        name = parts[-1]
        if (len(parts) != 2 or parts[0].casefold() not in ("base_4x", "core_4x")
                or not name or name[-1] in " ." or any(char in name for char in '\\:*?"<>|')
                or pathlib.PureWindowsPath(name).is_reserved()
                or not name.casefold().endswith((".ini", ".dds"))):
            raise ValueError(f"Unexpected Core 4K path: {item.filename}")
        key = item.filename.casefold()
        if key in result or item.file_size > 96 * 1024**2:
            raise ValueError(f"Duplicate or oversized Core 4K entry: {item.filename}")
        result[key] = item
    return result


def mapping(content, ini):
    sections = {}
    current = None
    for row in content.decode("utf-8-sig").splitlines():
        line = row.split(";", 1)[0].strip()
        if line.startswith("[") and line.endswith("]"):
            current = line[1:-1].strip().casefold()
            if current in sections:
                raise ValueError(f"Repeated section in {ini}: {current}")
            sections[current] = {}
        elif current and "=" in line:
            key, value = (part.strip() for part in line.split("=", 1))
            if key.casefold() in sections[current] and current.startswith(("textureoverride", "resource")):
                raise ValueError(f"Repeated field in {ini}: {key}")
            sections[current][key.casefold()] = value
    for name, fields in sections.items():
        if not name.startswith("textureoverride"):
            continue
        resource = sections.get(fields.get("this", "").casefold(), {})
        hashed = fields.get("hash", "").casefold()
        if (not resource.get("filename") or len(hashed) != 8 or any(digit not in "0123456789abcdef" for digit in hashed)
                or set(fields) - {"this", "hash", "match_priority"}):
            raise ValueError(f"Invalid static texture rule in {ini}: {name}")
        yield hashed, resource["filename"], int(fields.get("match_priority", "0"))


def dds_format(archive, texture):
    with archive.open(texture) as stream:
        header = stream.read(148)
    if len(header) != 148 or header[:4] != b"DDS " or header[84:88] != b"DX10":
        raise ValueError(f"Unexpected Core 4K DDS header: {texture.filename}")
    height, width = struct.unpack_from("<II", header, 12)
    mips = max(1, struct.unpack_from("<I", header, 28)[0])
    fmt, dimension, misc, slices, alpha = struct.unpack_from("<IIIII", header, 128)
    if (dimension != 3 or misc or slices != 1 or alpha > 4 or not 1 <= width <= 8192 or not 1 <= height <= 8192
            or mips > max(width, height).bit_length() or fmt not in (72, 78)):
        raise ValueError(f"Unsupported Core 4K DDS layout: {texture.filename}")
    block = 8 if fmt == 72 else 16
    length = 148 + sum(((max(1, width >> mip) + 3) // 4) * ((max(1, height >> mip) + 3) // 4) * block
                       for mip in range(mips))
    if texture.file_size != length:
        raise ValueError(f"Wrong DDS payload length: {texture.filename}")
    return f"{width}x{height}/{mips}/DXGI{fmt}"


def embedded(path):
    with zipfile.ZipFile(path) as archive:
        nested = [item for item in archive.infolist() if not item.is_dir() and item.filename.casefold().endswith(".zip")]
        if len(nested) != 1 or nested[0].file_size > 384 * 1024**2:
            raise ValueError("Expected one bounded inner ZIP in each Core 4K update")
        return io.BytesIO(archive.read(nested[0]))


def import_core(older_zip, newer_zip, output):
    with zipfile.ZipFile(embedded(older_zip)) as older, zipfile.ZipFile(embedded(newer_zip)) as newer:
        available = {key: (older, item) for key, item in entries(older).items()}
        available.update({key: (newer, item) for key, item in entries(newer).items()})
        textures = []
        formats = collections.Counter()
        missing = []
        hashes = set()
        for directory in ("base_4x", "core_4x"):
            ini = f"{directory}/{directory}.ini"
            archive, item = available[ini]
            if archive is not newer or item.file_size > 2 * 1024**2:
                raise ValueError(f"Latest update must contain {ini}")
            for hashed, filename, priority in mapping(archive.read(item), ini):
                if hashed in hashes:
                    raise ValueError(f"Ambiguous hash across Core 4K INIs: {hashed}")
                hashes.add(hashed)
                result = available.get(f"{directory}/{filename.casefold()}")
                if result is None:
                    missing.append(f"{directory}/{filename}")
                    continue
                source, texture = result
                formats[dds_format(source, texture)] += 1
                textures.append((hashed, priority, source, texture))
        if not textures:
            raise ValueError("No backed mappings in supplied Core 4K updates")
        output = output.resolve()
        output.mkdir(parents=True, exist_ok=False)
        rules = []
        for hashed, priority, source, texture in textures:
            target = output.joinpath(*texture.filename.split("/"))
            target.parent.mkdir(exist_ok=True)
            if not target.exists():
                with source.open(texture) as stream, target.open("xb") as destination:
                    shutil.copyfileobj(stream, destination, 1024**2)
            relative = target.relative_to(output).as_posix()
            rules.extend((f"[TextureOverride_{hashed}]", f"hash = {hashed}", f"match_priority = {priority}",
                          f"this = Resource_{hashed}", "", f"[Resource_{hashed}]", f"filename = {relative}", ""))
        (output / "Core4K.ini").write_text("\n".join(rules), encoding="utf-8")
        report = {"archives": [str(older_zip), str(newer_zip)], "mapped": len(textures), "missing": len(missing),
                  "formats": dict(sorted(formats.items())), "latest_mappings": len(hashes), "standalone_world_pack": False}
        (output / "import.json").write_text(json.dumps(dict(report, missing_files=missing), indent=2), encoding="utf-8")
        print(json.dumps(report))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Import available DDS from two Texture++ Core 4K incremental updates")
    parser.add_argument("older", type=pathlib.Path)
    parser.add_argument("newer", type=pathlib.Path)
    parser.add_argument("output", type=pathlib.Path, help="New directory; source archives are never changed")
    args = parser.parse_args()
    import_core(args.older, args.newer, args.output)
