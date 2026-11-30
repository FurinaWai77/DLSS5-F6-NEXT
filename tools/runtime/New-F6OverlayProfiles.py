"""Prepare recipient-relative INIs from the repository's three F6 presets."""

import argparse
from configparser import ConfigParser
from pathlib import Path
import re


ROOT = Path(__file__).resolve().parents[2]
PROFILES = {
    "genshin": "hk4e_cn.ini",
    "star-rail": "hkrpg_bilibili.ini",
    "zenless-zone-zero": "nap_cn.ini",
}
PATHS = {
    ("Plugins", "Path"): ("<USER_PLUGIN_DIRECTORY>", "auto"),
    ("Libraries", "OptiDllPath"): ("<DEPENDENCY_ROOT>", r".\OptiScaler"),
}
LOCAL_PATH = re.compile(r"(?:[A-Za-z]:[\\/]|\\\\|<[A-Z_]+>)")


def prepare_profile(source: Path) -> ConfigParser:
    config = ConfigParser(interpolation=None)
    config.optionxform = str
    config.read_string(source.read_text(encoding="utf-8-sig"), source=str(source))
    for (section, key), (placeholder, destination) in PATHS.items():
        if config.get(section, key) != placeholder:
            raise ValueError(f"Unexpected preset path in {source}: {section}.{key}")
        config.set(section, key, destination)
    for section in config:
        for key, value in config[section].items():
            if LOCAL_PATH.search(value):
                raise ValueError(f"Machine-specific preset value in {source}: {section}.{key}")
    return config


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new profiles directory beneath the package staging root")
    args = parser.parse_args()
    profiles = {
        filename: prepare_profile(ROOT / "configs" / game / "OptiScaler.ini")
        for game, filename in PROFILES.items()
    }
    args.output.mkdir()
    for filename, profile in profiles.items():
        with (args.output / filename).open("x", encoding="utf-8", newline="\n") as output:
            profile.write(output, space_around_delimiters=False)


if __name__ == "__main__":
    main()
