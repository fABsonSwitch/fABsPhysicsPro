"""Extract the three local v190b mob fracture patterns without modifying the JAR."""
import argparse
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
from zipfile import ZipFile

PREFIX = "assets/physicsmod/models/fractures/realistic/"
DIGESTS = (
    "6e9745de039c0a7fab1b649b083cd36b2b15997518f65e9f7c6d36603b5f132c",
    "c6d52d967c12ca8702ff1ea3e642e8511d78eed29eb903dbea8999e6ddf9a864",
    "53629edc5d978b97028097559c5bde3e59ac0d2538134147daa30aa56fd3eeff",
)


def export(jar, destination):
    destination = Path(destination)
    if destination.exists():
        raise FileExistsError(destination)
    destination.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(jar) as archive, TemporaryDirectory(dir=destination.parent) as tmp:
        output = Path(tmp) / "patterns"
        output.mkdir()
        names = archive.namelist()
        for i, digest in enumerate(DIGESTS, start=1):
            filename = f"physics_shattered_little_{i}.obj"
            key = PREFIX + filename
            if names.count(key) != 1 or archive.getinfo(key).file_size > 65536:
                raise ValueError(f"Missing or unsupported fracture pattern {i}")
            data = archive.read(key)
            if sha256(data).hexdigest() != digest:
                raise ValueError(f"Unsupported v190b fracture pattern {i}")
            (output / filename).write_bytes(data)
        output.rename(destination)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("jar", type=Path)
    parser.add_argument("destination", type=Path, help="New local mob-fractures directory")
    args = parser.parse_args()
    export(args.jar, args.destination)
