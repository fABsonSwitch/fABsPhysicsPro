"""Validate both lip placements against the local archives without contacting GitHub."""
from hashlib import sha256
import json
import re
from pathlib import Path
import sys
import tomllib
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
MOD = "fABsPhysicsPro"
REPO = "github.com/fABsonSwitch/" + MOD
DEST = f"mods/{MOD}/"


def require(ok, message):
    if not ok:
        raise ValueError(message)


def check_binary(data, version=None):
    require(data[:2] == b"MZ", "native entry")
    require(not re.search(rb"\bQA[0-9]{3,}\s", data), "test instrumentation in archived DLL")
    require(not re.search(rb"Q\x00A\x00(?:[0-9]\x00){3,}\s\x00", data),
            "wide test instrumentation in archived DLL")
    if version:
        require(re.search(rb"(?<![0-9A-Za-z.-])" + re.escape(version.encode("ascii")) + rb"\x00", data),
                "archived DLL was built for another version")
        require(not re.search(rb"(?i)[a-z]:[\\/]+users[\\/]", data), "build path with a user name in archived DLL")


# Textures the effects may borrow from the game.
STOCK = {"textures/particle/particles"}


def check_effects(archive, files, pack):
    for dest, source in files.items():
        if dest.startswith(pack) and dest.endswith(".json"):
            data = json.loads(archive.read(source))
            if dest.startswith(pack + "particles/"):
                texture = data["particle_effect"]["description"]["basic_render_parameters"]["texture"]
                require(texture in STOCK or pack + texture + ".png" in files, "effect texture missing")


def contents(path):
    """Effects pack version and everything else in it, for one client archive."""
    pack = MOD + "/resource_packs/PhysicsPro/"
    with ZipFile(path) as archive:
        body = {n: archive.read(n) for n in archive.namelist() if n.startswith(pack)}
    return json.loads(body.pop(pack + "manifest.json"))["header"]["version"], body


def check_update(old, new):
    """Bedrock can keep an old copy when a pack changes without a new version."""
    (before, was), (after, now) = contents(old), contents(new)
    require(after >= before, "effects pack version went backwards")
    require(was == now or after > before, "effects pack changed without a new version")


def check(version, root=ROOT):
    spec = tomllib.loads((root / "lip.toml").read_text("utf-8"))
    require(spec["format"] == 4 and spec["id"] == REPO and spec["version"] == version, "package identity")
    require(spec["info"]["logo"].replace("{{version}}", version) ==
            f"https://raw.githubusercontent.com/fABsonSwitch/{MOD}/v{version}/icon.png", "icon URL")
    entries = spec["variants"][""]
    require(sorted(entry["side"] for entry in entries) == ["client", "server"], "missing or duplicate side")
    dist = root / "dist"
    sums = (dist / f"SHA256SUMS-{version}.txt").read_text("ascii").splitlines()
    for entry in entries:
        side = entry["side"]
        client = side == "client"
        require(entry["platform"] == "win-x64", "platform")
        require(entry["deps"] == {"github.com/LiteLDev/LeviLamina": "26.60.14"}, "loader dependency")
        protected = [DEST + "config/"]
        if client:
            protected += [DEST + "water-library/", DEST + "water-selection.json"]
        require(set(entry["preserve"]) == set(protected), "update would discard settings")
        asset, = entry["assets"]
        place, = asset["place"]
        require(asset["type"] == "zip" and place == {"src": MOD + "/", "dest": DEST}, "installation root")
        url, = asset["urls"]
        name = f"{MOD}-{version}-{side}-windows-x64.zip"
        require(url.replace("{{id}}", REPO).replace("{{version}}", version) ==
                f"https://{REPO}/releases/download/v{version}/{name}", "release URL")
        path = dist / name
        require(f"{sha256(path.read_bytes()).hexdigest().upper()}  {name}" in sums, "checksum")
        with ZipFile(path) as archive:
            files = {}
            for source in archive.namelist():
                require(source.startswith(place["src"]), "entry outside package")
                dest = place["dest"] + source[len(place["src"]):]
                require(all(item not in ("", ".", "..") for item in dest.split("/")) and
                        not set("\\:").intersection(dest), "invalid path")
                require(not any(dest.startswith(p) for p in protected), "overwrites private data")
                files[dest] = source
            require(len({d.casefold() for d in files}) == len(archive.namelist()), "duplicate target")
            manifest = json.loads(archive.read(files[DEST + "manifest.json"]))
            require((manifest["name"], manifest["platform"], manifest["version"], manifest["entry"]) ==
                    (MOD, side, version, MOD + ".dll"), "manifest mismatch")
            require(archive.read(files[DEST + "icon.png"]) == (root / "icon.png").read_bytes(), "icon")
            check_binary(archive.read(files[DEST + manifest["entry"]]), version)
            pack = DEST + "resource_packs/PhysicsPro/"
            require((pack + "manifest.json" in files) == client, "pack location")
            allowed = {DEST + file for file in ("manifest.json", "icon.png", MOD + ".dll")}
            if client:
                check_effects(archive, files, pack)
                notice = DEST + "licenses/playback-sdk.txt"
                require(archive.read(files[notice]) == (root / "src/third_party/playback/LICENSE").read_bytes(),
                        "SDK notice")
                allowed.add(notice)
                allowed.update(file for file in files if file.startswith(pack))
            require(set(files) == allowed, "unexpected installed file")
            print(f"{side} {version} placed {len(files)} entries under {DEST}")


if __name__ == "__main__":
    check(sys.argv[1])
    if len(sys.argv) > 2:
        name = f"{MOD}-{{}}-client-windows-x64.zip"
        check_update(ROOT / "dist" / name.format(sys.argv[2]), ROOT / "dist" / name.format(sys.argv[1]))
