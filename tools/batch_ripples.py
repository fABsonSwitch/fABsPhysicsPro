"""Update completed layered shader packs without regenerating other passes."""
import argparse
from pathlib import Path
from zipfile import ZipFile
from collections import Counter

import export_layered as layered


def kernels():
    template = (layered.bridge.SHADERS / 'ripple_evolve.csh').read_text(encoding='utf-8')
    for step in range(5):
        source = template.replace('@GRID@', '512').replace('@GROUPS@', '32').replace('@STAGE@', str(step))
        yield layered.evolve(source, 512, batch=False), layered.evolve(source, 512)


def update(source, target):
    steps = dict(kernels())
    with ZipFile(source) as src:
        names = src.namelist()
        if layered.PREFIX not in src.comment or len(set(names)) != len(names):
            raise ValueError('Expected a layered shader pack with unique entries')
        changes = {}
        counts = Counter()
        for name in names:
            if not name.endswith('.csh'):
                continue
            raw = src.read(name)
            if b'fppRippleMeta' not in raw or b'const int stageIndex =' not in raw:
                continue
            key = raw.decode().replace('\r\n', '\n')
            if key not in steps:
                raise ValueError('Unexpected or already updated ripple program ' + name)
            counts[key] += 1
            changes[name] = steps[key].encode()
        if len(counts) != 5 or len(set(counts.values())) != 1:
            raise ValueError('Expected complete sets of five ripple steps')
        with ZipFile(target, 'x') as dst:
            dst.comment = src.comment
            for item in src.infolist():
                dst.writestr(item, changes[item.filename] if item.filename in changes else src.read(item))
    return len(changes)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('target', type=Path)
    args = parser.parse_args()
    print(update(args.source, args.target))
