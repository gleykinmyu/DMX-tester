#!/usr/bin/env python3
"""Generate the temporary RPC contract using the pinned upstream erpcgen."""
import argparse
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
IDL = ROOT / "components/service_contracts/idl/rpc_probe.erpc"
VERSION = "1.14.0"

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--erpcgen", required=True, type=Path)
    parser.add_argument("--output", type=Path, default=ROOT / "build-rpc/generated")
    args = parser.parse_args()
    tool = args.erpcgen.resolve()
    out = args.output.resolve()
    version = subprocess.check_output([str(tool), "--version"], text=True)
    if not re.search(r"(?<![\d.])" + re.escape(VERSION) + r"(?![\d.])", version):
        raise SystemExit(f"Expected erpcgen {VERSION}, got {version.strip()}")
    out.mkdir(parents=True, exist_ok=True)
    subprocess.run([str(tool), "-g", "c", "-o", str(out), str(IDL)],
                   check=True)
    for suffix in ("interface", "client", "server"):
        path = out / f"rpc_probe_{suffix}.cpp"
        if not path.is_file():
            raise SystemExit(f"Missing generated file: {path}")
    print(f"Generated {IDL.name} in {out}")

if __name__ == "__main__":
    main()
