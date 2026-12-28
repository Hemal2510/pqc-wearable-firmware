"""Archive build provenance, effective wolfCrypt macros and linked symbols."""
import argparse
import ctypes
import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess


def split_command(command):
    if os.name != "nt":
        return shlex.split(command)
    count = ctypes.c_int()
    parser = ctypes.windll.shell32.CommandLineToArgvW
    parser.restype = ctypes.POINTER(ctypes.c_wchar_p)
    parser.argtypes = (ctypes.c_wchar_p, ctypes.POINTER(ctypes.c_int))
    args = parser(command, ctypes.byref(count))
    if not args:
        raise OSError("cannot split compiler command line")
    try:
        return list(args[:count.value])
    finally:
        free = ctypes.windll.kernel32.LocalFree
        free.argtypes = (ctypes.c_void_p,)
        free.restype = ctypes.c_void_p
        free(args)


def file_digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def capture(args):
    root = Path(__file__).resolve().parent.parent
    build = args.build.resolve()
    app_dir = build / "app" if (build / "app" / "zephyr").is_dir() else build
    wolfssl = args.wolfssl.resolve()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    revisions = {}
    for name, checkout in {"firmware": root, "wolfssl": wolfssl,
                           **({"ncs": args.ncs.resolve()} if args.ncs else {})}.items():
        # Use an explicit git dir for the dependency to prevent parent discovery.
        command = ["git", "--git-dir", str(checkout / ".git"), "rev-parse", "HEAD"]
        result = subprocess.run(command, check=False, capture_output=True, text=True)
        revisions[name] = result.stdout.strip() if result.returncode == 0 else None
    files = {p.relative_to(wolfssl).as_posix(): file_digest(p)
             for part in ("wolfssl", "wolfcrypt/src")
             for p in sorted((wolfssl / part).rglob("*")) if p.is_file()}
    if not files:
        raise ValueError("wolfSSL headers and source directory are missing")
    tree_digest = hashlib.sha256(json.dumps(files, sort_keys=True).encode()).hexdigest()
    (output / "wolfssl-files.json").write_text(json.dumps(files, indent=2), encoding="utf-8")
    artifacts = {}
    for name, domain in (("app", app_dir), ("hci_ipc", build / "hci_ipc")):
        if not (domain / "zephyr").is_dir():
            continue
        for relative in ("zephyr/.config", "zephyr/zephyr.dts", "zephyr/zephyr.map",
                         "zephyr/zephyr.elf", "compile_commands.json"):
            source = domain / relative
            if source.is_file():
                dest = output / (name + "-" + source.name.lstrip("."))
                shutil.copy2(source, dest)
                artifacts[dest.name] = file_digest(dest)
    db = json.loads((app_dir / "compile_commands.json").read_text(encoding="utf-8"))
    for unit in ("wc_mlkem.c", "wc_mlkem_poly.c", "wc_mldsa.c", "random.c", "sha3.c"):
        entry = next(row for row in db if Path(row["file"]).name == unit)
        command = entry.get("arguments") or split_command(entry["command"])
        output_option = command.index("-o")
        del command[output_option:output_option + 2]
        command.remove("-c")
        macros = subprocess.check_output([*command, "-dM", "-E"], cwd=entry["directory"])
        (output / (unit + ".macros")).write_bytes(macros)
    if args.nm:
        data = subprocess.check_output([str(args.nm.resolve()), "-S", "--size-sort",
                                        str(app_dir / "zephyr/zephyr.elf")])
        (output / "app-symbols.txt").write_bytes(data)
    profile_file = build / "profile.json"
    profile = json.loads(profile_file.read_text(encoding="utf-8")) if profile_file.is_file() else None
    if profile:
        revisions["firmware"] = profile["firmware_commit"]
    record = dict(revisions=revisions, wolfssl_source_sha256=tree_digest,
                  build=str(build), artifacts=artifacts, profile=profile)
    (output / "build.json").write_text(json.dumps(record, indent=2), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--wolfssl", type=Path, default=Path("wolfssl"))
    parser.add_argument("--ncs", type=Path)
    parser.add_argument("--nm", type=Path)
    capture(parser.parse_args())
