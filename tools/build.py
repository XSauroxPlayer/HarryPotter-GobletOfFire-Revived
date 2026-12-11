"""Builds game\\ (the playable folder) from the original game's files.

Sources:
- the European DVD's image (cd_images\\hpgof_ita.iso: Italian, French, German, Spanish and Portuguese). The game is its
  0compressed.zip (data.big, movies.big, music.big, speech.big, gof_f.exe, MSVCR71.DLL, GofControls.exe,
  GofInput.dll; the last two are not used); a folder with that zip already unpacked can be given instead (--src);
- the game's exe without its copy protection (--exe, cd_images\\crack\\gof_f.exe): the DVD's gof_f.exe is wrapped in
  SecuROM 7 (its code is encrypted and needs the disc), this one is the same program dumped from memory with its
  import table rebuilt (PE time stamp 0x00564544, MD5 6e1b58dd4a5f7473f7e459d54d73e3a7). The port knows this exe only.

    python tools\\build.py [--iso <iso>] [--src <folder>] [--exe <gof_f.exe>] [--out game] [--port]
"""
import argparse
import hashlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SEVEN_ZIP = Path(r"C:\Program Files\7-Zip\7z.exe")
# GofControls.exe (with GofInput.dll) is left out: a separate pad set-up tool, which writes to the registry; the
# game reads none of it.
GAME_FILES = ["data.big", "movies.big", "music.big", "speech.big", "MSVCR71.DLL", "gof_icon.ico"]
EXE_MD5 = "6e1b58dd4a5f7473f7e459d54d73e3a7"
PORT_FILES = [("wrapper/build/out/Release/d3d9.dll", "d3d9.dll"),
              ("launcher/build/Release/HarryPotterGobletOfFire.exe", "HarryPotterGobletOfFire.exe"),
              ("docs/README-Revived.txt", "README-Revived.txt")]


def unpack_iso(iso: Path, tmp: Path) -> Path:
    """The game's files from the DVD image: its 0compressed.zip, unpacked into tmp."""
    run = lambda *a: subprocess.run([str(SEVEN_ZIP), *a], check=True, stdout=subprocess.DEVNULL)
    run("e", "-y", f"-o{tmp}", str(iso), "0compressed.zip")
    out = tmp / "files"
    run("x", "-y", f"-o{out}", str(tmp / "0compressed.zip"))
    (tmp / "0compressed.zip").unlink()
    return out


def copy_if_changed(f: Path, out: Path) -> bool:
    if out.exists() and out.stat().st_size == f.stat().st_size and out.stat().st_mtime >= f.stat().st_mtime:
        return False
    out.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(f, out)
    return True


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", type=Path, default=ROOT / "cd_images" / "hpgof_ita.iso")
    ap.add_argument("--src", type=Path, help="0compressed.zip already unpacked (default: cd_images\\installed if "
                                             "present, else the ISO)")
    ap.add_argument("--exe", type=Path, default=ROOT / "cd_images" / "crack" / "gof_f.exe")
    ap.add_argument("--out", type=Path, default=ROOT / "game", help="the game folder to make (default game)")
    ap.add_argument("--port", action="store_true", help="also copy the port's DLL, launcher, default ini and readme")
    args = ap.parse_args()

    exe_md5 = hashlib.md5(args.exe.read_bytes()).hexdigest() if args.exe.exists() else None
    if exe_md5 != EXE_MD5:
        print(f"{args.exe}: not the exe the port knows (md5 {exe_md5}, expected {EXE_MD5})", file=sys.stderr)
        return 1
    src = args.src or (ROOT / "cd_images" / "installed")
    game = args.out
    game.mkdir(parents=True, exist_ok=True)
    total = 0
    with tempfile.TemporaryDirectory(dir=ROOT / "scratch") as tmp:
        if not (src / "data.big").exists():
            if not args.iso.exists():
                print(f"no game files: neither {src}\\data.big nor {args.iso}", file=sys.stderr)
                return 1
            print(f"unpacking {args.iso}...")
            src = unpack_iso(args.iso, Path(tmp))
        for name in GAME_FILES:
            f = next((p for p in src.iterdir() if p.name.lower() == name.lower()), None)
            if not f:
                print(f"missing {name} in {src}", file=sys.stderr)
                return 1
            total += copy_if_changed(f, game / name)
    total += copy_if_changed(args.exe, game / "gof_f.exe")
    print(f"{game}: {total} files copied")

    if args.port:
        for rel, name in PORT_FILES:
            f = ROOT / rel
            if not f.exists():
                print(f"missing {rel}: run build.bat", file=sys.stderr)
                return 1
            shutil.copy2(f, game / name)
        ini = ROOT / "wrapper" / "GoFRevived.ini"
        if not (game / "GoFRevived.ini").exists():
            shutil.copy2(ini, game / "GoFRevived.ini")
        print("port files copied")
    return 0


if __name__ == "__main__":
    sys.exit(main())
