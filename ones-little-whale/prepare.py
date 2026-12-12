"""Rebuild a clean ESP-IDF project from pinned upstream sources and this overlay."""
import argparse
from hashlib import sha256
from pathlib import Path
import json
import shutil
import tempfile
import urllib.request
import zipfile

HERE = Path(__file__).resolve().parent
BASE = "https://raw.githubusercontent.com/zhaohui384/AlphaPi-OneS-Desktop/03153dde21ccc87602ee42fa4e9982d3a5a3323e/AlphaPi-OneS-source.zip"
DIGEST = "b860ab3b264264fe3b60da95e56391efa072329ec1004c87427248cfee9d391b"
BOARD = Path("main/boards/alphapi-one-s-desktop")


def check(ok, message):
    if not ok:
        raise SystemExit(message)


def assemble(raw, dest):
    check(sha256(raw.read_bytes()).hexdigest() == DIGEST,
          "Unrecognized base ZIP. Please use the exact archive linked in README.md.")
    with zipfile.ZipFile(raw) as archive:
        archive.extractall(dest)  # Only after checking the pinned SHA-256.
    board = dest / BOARD
    changes = json.loads((HERE / "changes.json").read_text(encoding="utf-8"))
    for name, pieces in changes.items():
        check(Path(name).name == name and name.endswith((".cc", ".h")), "Invalid filename")
        target = board / name
        original = target.read_bytes().splitlines(keepends=True)
        # Each pair selects original lines [start, end). Strings supply new lines.
        data = b"".join(b"".join(original[x[0]:x[1]]) if isinstance(x, list)
                        else x.encode("utf-8") for x in pieces)
        target.write_bytes(data)
    for file in sorted((HERE / "src").iterdir()):
        if file.suffix not in (".cc", ".h"):
            continue
        check(not file.is_symlink() and not file.name.endswith(".private.h"),
              "Remove private files from src before building")
        check(not (board / file.name).exists(), "Unexpected overlay collision: " + file.name)
        shutil.copyfile(file, board / file.name)
    check(not list(board.glob("*.private.h")), "Unexpected private configuration")
    shutil.copyfile(HERE / "ones.config", dest / "sdkconfig")
    # Do not let the original desktop manual be mistaken for instructions for this fork.
    (dest / "README.md").rename(dest / "README.desktop.md")
    (dest / "README.md").write_text("OneS Little Whale 5.4.1\n\nGenerated build tree. "
                                  "See the parent distribution for setup, notices and controls.\n",
                                  encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", type=Path, help="local AlphaPi-OneS-source.zip (skip download)")
    parser.add_argument("--output", type=Path, default=HERE / "work", help="new, empty build path")
    opts = parser.parse_args()
    out = opts.output.resolve()
    check(not out.exists(), "Output already exists. Use --output with a new directory.")
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="ones-", dir=out.parent) as temp:
        scratch = Path(temp)
        raw = opts.base
        if not raw:
            raw = scratch / "source.zip"
            print("Downloading the pinned AlphaPi One S Desktop base …")
            with urllib.request.urlopen(BASE, timeout=90) as response, raw.open("wb") as handle:
                shutil.copyfileobj(response, handle)
        assemble(raw, scratch / "project")
        (scratch / "project").rename(out)
    print("Ready:", out)
    print("In an ESP-IDF 6.0.1 shell, change to that directory and run:")
    print("idf.py -D IDF_TARGET=esp32s2 build")


if __name__ == "__main__":
    main()
