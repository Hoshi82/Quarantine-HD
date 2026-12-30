"""Build the English Windows x64 port with LLVM-MinGW and SDL3 development files."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import argparse
import os
import shutil
import subprocess
import sys
import zipfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("game", type=Path, help="English DOS SKIPIT.EXE")
parser.add_argument("llvm", type=Path, help="LLVM-MinGW install directory")
parser.add_argument("sdl", type=Path, help="SDL3 development directory containing x86_64-w64-mingw32")
args = parser.parse_args()
game = args.game.resolve()
cc = args.llvm.resolve() / "bin/clang.exe"
sdl = args.sdl.resolve() / "x86_64-w64-mingw32"
os.chdir(Path(__file__).resolve().parents[1])
version = Path("VERSION").read_text().strip()
for path in (game, cc, sdl/"bin/SDL3.dll", sdl/"lib/libSDL3.dll.a"):
    if not path.is_file():
        parser.error(f"Missing file {path}")

build = Path("build/hd")
dist = Path("dist")
build.mkdir(exist_ok=True, parents=True)
dist.mkdir(exist_ok=True)
for command in ([game, "gen/en"], ["--stub", "gen/fr", "fr"]):
    subprocess.check_call([sys.executable, "tools/recomp.py", *command])


def compile_one(source):
    obj = build / (source.parent.name + source.stem + ".o")
    subprocess.check_call([cc, "-O2", "-std=c11", "-D_GNU_SOURCE", "-D_DEFAULT_SOURCE",
                           "-D_FILE_OFFSET_BITS=64", "-DUSE_SDL", f'-DQUAR_VERSION="{version}"',
                           "-w", "-fwrapv", "-fno-strict-aliasing", "-I"+str(sdl/"include"),
                           "-c", source, "-o", obj])
    return obj


sources = [*Path("runtime").glob("*.c"), *Path("gen/en").glob("*.c"), Path("gen/fr/table.c")]
with ThreadPoolExecutor(8) as pool:
    objects = list(pool.map(compile_one, sources))
exe = dist/"Quarantine-HD.exe"
subprocess.check_call([cc, *objects, sdl/"lib/libSDL3.dll.a", "-static", "-lpthread",
                       "-mwindows", "-s", "-o", exe])
shutil.copyfile(sdl/"bin/SDL3.dll", dist/"SDL3.dll")
archive = dist/f"Quarantine-HD-{version}-Windows-x64.zip"
with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as z:
    for source in [exe, dist/"SDL3.dll", Path("LICENSE"), Path("release/SDL-LICENSE.txt")]:
        z.write(source, source.name)
    z.write("release/README-player.txt", "README.txt")
print(archive)
