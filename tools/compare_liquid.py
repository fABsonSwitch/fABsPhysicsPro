"""Compile and run the bitwise solver comparison in a temporary directory."""
from argparse import ArgumentParser
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]


def shared(text):
    for line in ('#include "PhysicsJobs.h"\n', '#include "LiquidWide.h"\n', "#include <atomic>\n"):
        text = text.replace(line, "")
    return text


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path, help="Unmodified baseline LiquidSolver.h")
    parser.add_argument("--candidate", type=Path, default=ROOT / "src/LiquidSolver.h")
    parser.add_argument("--compiler", default="cl.exe", help="MSVC or clang-cl in a VS developer shell")
    args = parser.parse_args()
    before = args.baseline.read_text(encoding="utf-8")
    after = args.candidate.read_text(encoding="utf-8")
    index = before.index("class Solver {")
    if before == after or shared(before[:index]) != shared(after[:after.index("class Solver {")]):
        parser.error("Expected different solver classes with identical shared declarations")
    legacy = "namespace physics_pro::liquid {\n" + before[index:].replace("Solver", "LegacySolver")
    with TemporaryDirectory() as temp:
        folder = Path(temp)
        (folder / "LiquidSolver.h").write_text(after, encoding="utf-8")
        (folder / "LiquidPerfBaseline.h").write_text(legacy, encoding="utf-8")
        exe = folder / "liquid-perf.exe"
        run([args.compiler, "/nologo", "/std:c++20", "/MD", "/O2", "/fp:strict", "/W4",
             "/WX", "/EHsc", "/utf-8", "/DNOMINMAX", "/I" + str(folder),
             "/I" + str(ROOT / "include"), "/I" + str(ROOT / "src"),
             str(ROOT / "tests/liquid-perf.cpp"), "/Fo:" + str(folder / "test.obj"),
             "/Fe:" + str(exe)], cwd=folder, check=True)
        run([str(exe)], cwd=folder, check=True)


if __name__ == "__main__":
    main()
