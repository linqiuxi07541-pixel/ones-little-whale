"""Exercise the generated board on a desktop using temporary synthetic saves only."""
from pathlib import Path
import argparse
import os
import subprocess
import tempfile

here = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--project", type=Path, default=here.parent / "work")
parser.add_argument("--zig", help="optional path to Zig 0.14.1, instead of cc and c++")
args = parser.parse_args()
project = args.project.resolve()
board = project / "main/boards/alphapi-one-s-desktop"
cjson = project / "managed_components/espressif__cjson/cJSON"
if not (cjson / "cJSON.c").is_file() or not (board / "desktop_pet.cc").is_file():
    parser.error("Prepare and configure the ESP-IDF project first")
cc = [args.zig, "cc"] if args.zig else [os.environ.get("CC", "cc")]
cxx = [args.zig, "c++"] if args.zig else [os.environ.get("CXX", "c++")]
with tempfile.TemporaryDirectory(prefix="ones-test-") as tmp:
    wd = Path(tmp)
    env = os.environ.copy()
    if args.zig:
        lib = Path(args.zig).resolve().parent / "lib"
        if (lib / "std").is_dir():
            env["ZIG_LIB_DIR"] = str(lib)
        env.update(ZIG_LOCAL_CACHE_DIR=str(wd / "cache"), ZIG_GLOBAL_CACHE_DIR=str(wd / "zig-cache"))
    def run(*cmd, cwd=wd):
        subprocess.run(list(map(str, cmd)), check=True, cwd=cwd, env=env)
    obj = wd / "cJSON.o"
    run(*cc, "-O2", "-c", cjson / "cJSON.c", "-o", obj)
    for program in ("boarding", "study"):
        exe = wd / (program + (".exe" if os.name == "nt" else ""))
        run(*cxx, "-std=c++17", "-O2", "-I", here, "-I", board, "-I", cjson,
            here / (program + ".cpp"), board / "pocket_ui.cc", board / "house_ui.cc",
            obj, "-o", exe)
        if program == "boarding":
            (wd / "test-data").mkdir()
            run(exe)
        else:
            for scenario in ("legacy", "groups", "roundtrip", "complete", "capacity"):
                folder = wd / scenario
                folder.mkdir()
                (folder / "isolated-replay").touch()
                run(exe, scenario, cwd=folder)
print("All synthetic checks passed.")
