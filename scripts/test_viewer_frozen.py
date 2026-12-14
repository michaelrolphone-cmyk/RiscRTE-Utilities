#!/usr/bin/env python3
"""Compare the complete ordinary Viewer ELF before/after the shared-only hook.

The reference is the existing owning consolidation before this increment. Both
ELFs use the same admitted SDK and compiler, without VIEWER_RESIDENT_CLIENT.
This is source non-interference evidence, not a product or hardware claim.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

from build_canvas_apps import ROOT, stage

REFERENCE = "e7dd9dd96f51ebb769e68242368a18548dced736"
COMPILER_SHA256 = "732bebd44b70a21687ffa3ac5da55edc9b555080ad21cfd74503b2288a143d3f"
SOURCES = ("Apps/model_viewer.c", "lib/CanvasApp/canvas.c", "lib/CanvasApp/entry.c")


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("runtime", "system", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    runtime, system, output = (p.resolve() for p in (args.runtime, args.system, args.output))
    output.mkdir(parents=True, exist_ok=False)
    sys.path.insert(0, str(system / "scripts"))
    import scene_build
    cc = scene_build.compiler_path()
    if sha(Path(cc)) != COMPILER_SHA256:
        raise ValueError("Unsupported compiler")
    scene_build.IMPORTS |= {"malloc", "calloc", "free", "strstr", "strrchr"}
    manifest = json.loads((ROOT / "Apps/model_viewer.json").read_text())
    defines = ["-DCANVAS_KIND=1", "-Wno-misleading-indentation", "-Wno-unused-function"]
    with tempfile.TemporaryDirectory(prefix="viewer-frozen-") as tmp:
        temporary = Path(tmp)
        include = stage(runtime, system, temporary / "sdk")
        reference = temporary / "reference"
        paths = [*SOURCES, *(p.relative_to(ROOT).as_posix()
                            for p in sorted((ROOT / "Apps").glob("model_viewer_*.h")))]
        for name in paths:
            dest = reference / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(subprocess.check_output(["git", "show", REFERENCE + ":" + name], cwd=ROOT))
        receipts = []
        for label, root in (("reference", reference), ("current", ROOT)):
            receipts.append(scene_build.build(cc, include, output / label, manifest,
                [root / name for name in SOURCES], defines=defines))
        before = output / "reference/model_viewer.elf"
        after = output / "current/model_viewer.elf"
        if before.read_bytes() != after.read_bytes():
            raise ValueError("Ordinary non-resident Viewer ELF changed")
    result = {"schema": 1, "reference": REFERENCE,
              "ordinary_complete_elf_identical": True,
              "shared_resident_define": False,
              "bytes": after.stat().st_size, "sha256": sha(after),
              "compiler_sha256": sha(Path(cc)), "builds": receipts,
              "hardware_tested": False}
    (output / "results.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps({k: result[k] for k in ("ordinary_complete_elf_identical", "bytes", "sha256")}))


if __name__ == "__main__":
    main()
