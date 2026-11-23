import argparse
import hashlib
import json
import re
import shutil
import subprocess
from pathlib import Path

import numpy as np

from verify_zzmi_body_d import read_json, section, skin


def prepare_high_indices(package, frames, output, game_vertex_count):
    output.mkdir(exist_ok=True)
    indices = np.fromfile(package / "PhoenixBodyA.ib", "<u4")
    base_body = indices[42:42 + 12615]
    old = np.unique(base_body)
    vertex_count = (package / "PhoenixBodyPosition.buf").stat().st_size // 40
    high = np.arange(vertex_count - len(old), vertex_count, dtype="<u4")
    if len(old) != 2826 or high[0] < game_vertex_count or high[0] <= old[-1]:
        raise ValueError("Expected an independent BaseBody range past the original vertex view")
    base_body[:] = high[np.searchsorted(old, base_body)]
    indices.tofile(output / "PhoenixBodyA.ib")
    for name, stride in (("Position", 40), ("Blend", 32), ("Texcoord", 24)):
        filename = f"PhoenixBody{name}.buf"
        stream = np.fromfile(package / filename, np.uint8).reshape(vertex_count, stride)
        stream[high] = stream[old]
        stream.tofile(output / filename)
    for folder in frames:
        dest = output / folder.name
        dest.mkdir(exist_ok=True)
        shutil.copyfile(folder / "palette.bin", dest / "palette.bin")
        reference = np.fromfile(folder / "reference.bin", "<f4").reshape(vertex_count, 10)
        reference[high] = reference[old]
        reference.tofile(dest / "reference.bin")
    shutil.copyfile(package / "BaseBody.ini", output / "BaseBody.ini")
    return int(high[0]), int(high[-1])


def run(host, evidence, phoenix, output):
    output.mkdir(parents=True, exist_ok=True)
    package = output / "package"
    package.mkdir(exist_ok=True)
    source = phoenix.read_text(encoding="utf-8-sig")
    match = re.search(r";\s*BaseBody \(2826\)\s*\n\s*(drawindexed\s*=\s*12615,\s*42,\s*0)\b", source)
    if not match or match[1].lower() not in section(phoenix, "TextureOverridePhoenixBodyA"):
        raise ValueError("Missing author's BaseBody draw in Phoenix Body A")
    names = ["PhoenixBodyPosition", "PhoenixBodyBlend", "PhoenixBodyAIB", "PhoenixBodyTexcoord"]
    recipe = []
    files = {}
    for name in names:
        lines = section(phoenix, "Resource" + name)
        filename = next(line.split("=", 1)[1].strip() for line in lines if line.startswith("filename"))
        src = phoenix.parent / filename
        shutil.copyfile(src, package / src.name)
        files[name] = hashlib.sha256(src.read_bytes()).hexdigest()
        recipe.extend(["[Resource" + name + "]", *lines])
    recipe.extend(["[TextureOverrideBaseBody]", "hash = 70fe5af1", "match_first_index = 0", "match_index_count = 41253",
                   "f6_skinning = linear_blend", "handling = skip", "ib = ResourcePhoenixBodyAIB", "vb0 = ResourcePhoenixBodyPosition",
                   "vb1 = ResourcePhoenixBodyTexcoord", "vb2 = ResourcePhoenixBodyBlend", match[1]])
    ini = package / "BaseBody.ini"
    ini.write_text("\n".join(recipe) + "\n", encoding="utf-8")
    vertices = np.fromfile(package / "PhoenixBodyPosition.buf", "<f4").reshape(-1, 10)
    weights = np.fromfile(package / "PhoenixBodyBlend.buf", "<f4").reshape(-1, 8)
    indices = np.fromfile(package / "PhoenixBodyA.ib", "<u4")[42:42+12615]
    if len(np.unique(indices)) != 2826:
        raise ValueError("Unexpected BaseBody topology")
    results = []
    poses = []
    for capture in read_json(evidence / "captures.json"):
        name = Path(capture["Path"]).stem
        frame = evidence / name
        folder = output / name
        folder.mkdir(exist_ok=True)
        raw = (frame / "palette.bin").read_bytes()
        if hashlib.sha256(raw).hexdigest() != read_json(frame / "readbacks.json")["palette"]["sha256"]:
            raise ValueError("Incorrect captured bone palette")
        (folder / "palette.bin").write_bytes(raw)
        posed = skin(vertices, weights, np.frombuffer(raw, "<f4").reshape(-1, 4, 4))
        posed.tofile(folder / "reference.bin")
        poses.append(posed[indices, :3])
        results.append(name)
    if len(poses) != 2 or np.allclose(poses[0], poses[1]):
        raise ValueError("Expected distinct poses of the same new geometry")
    high_output = output / "high-index"
    game_vertex_count = (evidence / results[0] / "draw-current.bin").stat().st_size // 40
    high_range = prepare_high_indices(package, [output / name for name in results], high_output, game_vertex_count)
    draws, hook_draws, motion_draws = {}, {}, {}
    for adapter in ("warp", "hardware"):
        test = subprocess.run([host, "--phoenix-base-body", *(output / name for name in results), ini, adapter],
                              stdout=subprocess.PIPE, text=True, check=True)
        print(adapter, test.stdout, end="")
        draws[adapter] = test.stdout.splitlines()
        test = subprocess.run([host, "--phoenix-hook-body-a", evidence / results[0], *(output / name for name in results),
                               ini, adapter], stdout=subprocess.PIPE, text=True, check=True)
        print(adapter, test.stdout, end="")
        hook_draws[adapter] = test.stdout.splitlines()
        test = subprocess.run([host, "--phoenix-motion-body-a", evidence / results[0],
                               *(high_output / name for name in results), high_output / "BaseBody.ini", adapter],
                              stdout=subprocess.PIPE, text=True, check=True)
        print(adapter, f"replacement indices {high_range} vs original vertex count {game_vertex_count}")
        print(test.stdout, end="")
        motion_draws[adapter] = test.stdout.splitlines()
    receipt = dict(frames=results, draws=draws, hookDraws=hook_draws, packageFiles=files, hostSHA256=hashlib.sha256(host.read_bytes()).hexdigest(),
                   highIndexMotion=dict(originalVertexCount=game_vertex_count, replacementRange=high_range, draws=motion_draws),
                   changedCorners=int(np.any(np.abs(poses[0]-poses[1]) > 1e-5, axis=1).sum()), gameTested=False)
    (output / "result.json").write_text(json.dumps(receipt, indent=2), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Draw the authored BaseBody slice with the two recorded game palettes.")
    for arg in ("host", "evidence", "phoenix", "output"):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    run(*(value.resolve() for value in vars(args).values()))
