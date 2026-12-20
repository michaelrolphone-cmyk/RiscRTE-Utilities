#!/usr/bin/env python3
"""Build the current Waterfall controller as one resident canvas foreground.

The historical build_shared_sdr.py recipe is deliberately unchanged. This
route keeps an original with all source symbols, independently repeats both
original and compact artifacts, and records their exact loaded equivalence.
It does not assemble, install or qualify a product's resident boot policy.
"""
import argparse
import hashlib
import json
import shlex
import shutil
import struct
import subprocess
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile
from normalize_xtensa_relocations import normalize
from stage_rf_identity import stage

ROOT = Path(__file__).resolve().parents[1]
PINS = {
    "system": "96742a20af660808cae6cd3a36eadd12a83a460f",
    "canvas_system": "710b200021b983ea55eb86a6fbddbbf5ce10a984",
    "runtime": "712ecc3f894dba99d9c9638941778a82f5856b97",
    "runtime_contract": "e5ee871ea647a6718651a983d76985f67d10db75",
    "watch": "6e82fdcaec0b73ed700d2104cfb4d94f011c19d4",
}
COMPILER_SHA256 = "f556eb8b42ff8c0bb748243afa391a216b3482b7d3724e5c2aa6870952b76b74"
DEFINES = [
    "PORTABLE_RF_LABELED_CAPTURE", "PORTABLE_BOUNDED_TEMPORAL",
    "PORTABLE_RF_SHARED_CANVAS", "PORTABLE_RF_NATIVE_CANVAS",
    "PORTABLE_RF_SHARED_TEXT_INPUT", "PORTABLE_TEXT_INPUT_CLIENT",
    "PORTABLE_APP_HOME_GUARD", "PORTABLE_APP_LAUNCH_GUARD",
    "PORTABLE_CHECKED_STORAGE_RUNTIME", "PORTABLE_NATIVE_CUSTODY_FENCE",
    "PORTABLE_ALARM_TERMINAL_RETENTION", "PORTABLE_FORCE_FULL_FRAMES",
    "PORTABLE_INPUT_NAVIGATION", "PORTABLE_ALARM_CLIENT",
    "PORTABLE_BLE_BROADCAST", "PORTABLE_NOVA_UI", "PORTABLE_BLE_FOREGROUND",
    "PORTABLE_RADIO_SESSION", "PORTABLE_APP_OWNS_TOUCH_CHROME",
    "PORTABLE_RADIO_CONTINUOUS_CAPTURE", "RF_STORAGE_INSTANCE=0",
    "RF_APP_DATA_INSTANCE=3", 'RF_RETURN_APP="springboard.elf"',
    "PORTABLE_CONTEXTS_CLIENT", "PORTABLE_NAVIGATION_RETENTION",
    "PORTABLE_ASYNC_RGB565", "PORTABLE_WATCH_NATIVE_HEIGHT",
    "PORTABLE_RUNTIME_APP_CATALOG", "PORTABLE_RESIDENT_SHELL_CLIENT",
    "PORTABLE_RESIDENT_POLICY", "ALARM_SERVICE_TAGGED_V2",
    'PORTABLE_HOME_APP="default.elf"',
]
EXPORTS = {"app_main", "app_module_init", "app_module_fini",
           "risc_resident_app_descriptor_v1"}
IMPORTS = {"risc_runtime_get_api", "memcpy", "memset", "memcmp", "memmove",
           "strcmp", "strncmp", "strlen", "snprintf", "malloc", "calloc",
           "free", "strcpy", "memchr", "strrchr"}


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def head(path, allow_dirty=False):
    revision = subprocess.check_output(["git", "-C", str(path), "rev-parse", "HEAD"], text=True).strip()
    dirty = bool(subprocess.check_output(["git", "-C", str(path), "status", "--porcelain"], text=True).strip())
    if dirty and not allow_dirty:
        raise ValueError("Committed clean sources required: " + str(path))
    return revision, dirty


def loaded_identity(path):
    data = Path(path).read_bytes()
    header = struct.unpack_from("<16sHHIIIIIHHHHHH", data)
    rows = [struct.unpack_from("<10I", data, header[6]+i*header[11]) for i in range(header[12])]
    names = data[rows[header[13]][4]:rows[header[13]][4]+rows[header[13]][5]]
    sections = {}
    for row in rows:
        if not row[2] & 2:
            continue
        name = names[row[0]:].split(b"\0", 1)[0].decode()
        if name in sections:
            raise ValueError("Duplicate loaded section " + name)
        payload = data[row[4]:row[4]+row[5]] if row[1] != 8 else b""
        sections[name] = {"type": row[1], "flags": row[2], "address": row[3],
                          "offset": row[4], "bytes": row[5],
                          "sha256": hashlib.sha256(payload).hexdigest()}
    programs = data[header[5]:header[5]+header[9]*header[10]]
    return {"identity": header[0].hex(), "type": header[1], "machine": header[2],
            "version": header[3], "entry": header[4], "flags": header[7],
            "program_headers_sha256": hashlib.sha256(programs).hexdigest(),
            "sections": sections}


def resident_evidence(path):
    with path.open("rb") as stream:
        elf = ELFFile(stream)
        table = elf.get_section_by_name(".symtab")
        if table is None:
            raise ValueError("Original symbol custody is required")
        symbols = list(table.iter_symbols())
        files = {symbol.name for symbol in symbols if symbol["st_info"]["type"] == "STT_FILE"}
        if not {"waterfall.c", "adapter.c", "catalog.c"} <= files:
            raise ValueError("Incomplete original source evidence")
        forbidden = sorted(symbol.name for symbol in symbols if symbol.name.startswith(
            ("quick_", "portable_quick", "pqa_render", "pqa_session_", "pqa_radios_",
             "pqa_init", "pqa_tick", "pqa_input", "pqa_cancel_input", "pqa_open_q8")))
        if forbidden or any(name.startswith(("quick_", "portable_sleep")) for name in files):
            raise ValueError("Embedded OS UI or local sleep: " + repr(forbidden))
        dynamic = elf.get_section_by_name(".dynsym")
        matches = dynamic.get_symbol_by_name("risc_resident_app_descriptor_v1") or []
        if len(matches) != 1:
            raise ValueError("Resident descriptor missing or ambiguous")
        symbol = matches[0]
        if symbol["st_size"] != 16 or symbol["st_info"]["type"] != "STT_OBJECT" or symbol["st_info"]["bind"] != "STB_GLOBAL" or symbol["st_other"]["visibility"] != "STV_DEFAULT" or not isinstance(symbol["st_shndx"], int):
            raise ValueError("Invalid resident descriptor")
        section = elf.get_section(symbol["st_shndx"])
        offset = symbol["st_value"]-section["sh_addr"]
        if not section["sh_flags"] & 2 or section["sh_type"] == "SHT_NOBITS" or offset < 0 or offset+16 > section["sh_size"]:
            raise ValueError("Unbacked resident descriptor")
        literal = struct.unpack("<4I", section.data()[offset:offset+16])
        if literal != (1, 16, 2, 0):
            raise ValueError("Waterfall must be a resident foreground")
        return {"descriptor": list(literal), "full_symbol_count": len(symbols),
                "compiled_sources": sorted(files-{''}), "embedded_quick_symbols": forbidden,
                "preference_serializers_are_data_contracts": True}


def build(args, output, revision, dirty):
    output.mkdir(parents=True, exist_ok=False)
    sdk = output / "include"
    sdk.mkdir()
    stage(sdk)
    source = output / "adapter"
    commands = []

    def run(command):
        command = list(map(str, command))
        commands.append(command)
        subprocess.run(command, check=True)

    for base in (args.system/"lib/NativeApps/include", args.system/"lib/PortableApps/include",
                 args.watch/"sdk/driver", args.watch/"sdk/app", ROOT/"lib/Alarm/include",
                 ROOT/"lib/Contexts/include", args.runtime/"sdk/app"):
        for path in base.glob("*.h"):
            shutil.copyfile(path, sdk/path.name)
    shutil.copytree(args.system/"lib/PortableApps/time", output/"time")
    sys.path.insert(0, str(args.canvas_system/"scripts"))
    from shared_home_sdk import stage_home_headers
    closure = stage_home_headers(args.canvas_system, sdk,
        roots=("PortableHomeCanvas.h", "PortableHomeCanvasTouch.h", "RiscCanvasInputV1.h"))
    contract = args.runtime_contract/"sdk/app/RiscRuntimeV1.h"
    if sha(contract) != "f06d928369523aa72a4f60fc5b527f5f3c3f3d5c138bc9c8b7576ba8f53835c0":
        raise ValueError("Frozen Runtime contract SDK mismatch")
    shutil.copyfile(contract, sdk/contract.name)
    run([sys.executable, ROOT/"Apps/shared_sdr/materialize_adapter.py", "--system", args.system, "--output", source])
    run([sys.executable, ROOT/"Apps/shared_sdr/materialize_resident.py", "--system", args.system, "--output", source])
    (source/"catalog.c").write_text('#include "PortableApps.h"\nconst t5_app_manifest_t portable_catalog[1]={{.compatible=false}};\nconst unsigned portable_catalog_count=0;\n')
    mapping = output/"exports.map"
    mapping.write_text("{ global: " + "; ".join(sorted(EXPORTS)) + "; local: *; };\n")
    sources = [ROOT/"Apps/waterfall.c", source/"adapter.c", source/"catalog.c",
               args.system/"lib/NativeApps/src/SingleFloatDivisionCompat.c"]
    includes = [source, ROOT/"Apps/shared_sdr", ROOT/"Apps", sdk,
                args.system/"lib/PortableApps/src", args.system/"lib/NativeApps/include",
                args.system/"Apps", args.watch/"include", args.watch/"apps/clock"]
    flags = ["-std=c11", "-Os", "-fPIC", "-mtext-section-literals", "-mlongcalls",
             "-fvisibility=hidden", "-ffreestanding", "-fno-builtin", "-Wall", "-Wextra",
             "-Werror", "-Wno-misleading-indentation", *["-D"+d for d in DEFINES],
             *["-I"+str(p) for p in includes], "-include", str(args.watch/"apps/clock/faces/ContextsFaces.h")]
    dependencies = {}
    objects = []
    for index, path in enumerate(sources):
        obj, dep = output/f"{index}.o", output/f"{index}.d"
        run([args.compiler, *flags, "-MMD", "-MF", dep, "-c", path, "-o", obj])
        objects.append(obj)
        for name in shlex.split(dep.read_text().replace("\\\n", " ").split(":", 1)[1]):
            dependencies[name] = sha(name)
    original, compact = output/"waterfall.full.elf", output/"waterfall.elf"
    run([args.compiler, "-nostdlib", "-nostartfiles", "-shared", "-Wl,--no-relax",
         "-Wl,--hash-style=sysv", "-Wl,--no-keep-memory", "-Wl,--version-script="+str(mapping),
         *objects, "-lgcc", "-o", original])
    removed = normalize(original)
    ownership = resident_evidence(original)
    shutil.copyfile(original, compact)
    compactor = Path(str(args.compiler).removesuffix("gcc")+"objcopy")
    # Match the resident cohort's existing original-custody contract: only
    # Xtensa link-time properties and local symbols are packaging overhead.
    # Global/weak symbol semantics and compiler metadata remain verifiable.
    compaction_options = ["--remove-section=.xt.lit", "--remove-section=.xt.prop", "--discard-all"]
    run([compactor, *compaction_options, compact])
    identity = loaded_identity(original)
    if loaded_identity(compact) != identity:
        raise ValueError("Compaction changed loaded bytes or program mapping")
    symbols = subprocess.check_output([str(args.compiler).removesuffix("gcc")+"nm", "-D", str(compact)], text=True)
    actual = {r.split()[-1] for r in symbols.splitlines() if len(r.split()) >= 3 and r.split()[-2] in ("T", "D", "B", "R")}
    imports = {r.split()[-1] for r in symbols.splitlines() if " U " in " "+r}
    if actual != EXPORTS or not imports <= IMPORTS:
        raise ValueError((actual, imports-IMPORTS))
    manifest = ROOT/"Apps/shared_sdr/waterfall.resident.json"
    shutil.copyfile(manifest, output/"waterfall.json")
    record = {"schema": 2, "profile": "resident-only", "source": revision,
              "source_dirty": dirty, "source_pins": PINS, "commands": commands,
              "dependencies": dependencies, "header_closure": closure,
              "sha256": sha(compact), "bytes": compact.stat().st_size,
              "original": {"path": str(original), "sha256": sha(original), "bytes": original.stat().st_size},
              "manifest_sha256": sha(manifest), "exports": sorted(actual), "imports": sorted(imports),
              "compiler_sha256": sha(args.compiler), "compiler": subprocess.check_output([str(args.compiler), "--version"], text=True),
              "resident_ui": ownership, "packaging": {"compactor_sha256": sha(compactor),
              "compactor": str(compactor), "options": compaction_options, "loaded_identity": identity,
              "loaded_identity_preserved": True, "zero_relocation_padding_removed": removed},
              "physical_testing": False, "product_selection_qualified": False}
    (output/"build.json").write_text(json.dumps(record, indent=2)+"\n")
    return record


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in (*PINS, "compiler", "output"):
        parser.add_argument("--"+name.replace("_", "-"), type=Path, required=True)
    parser.add_argument("--allow-dirty", action="store_true", help="Development only; dirty source is recorded and cannot be a clean-source qualification")
    args = parser.parse_args()
    for name in (*PINS, "compiler", "output"):
        setattr(args, name, getattr(args, name).resolve())
    for name, expected in PINS.items():
        if head(getattr(args, name))[0] != expected:
            raise ValueError("Wrong exact source: " + name)
    if sha(args.compiler) != COMPILER_SHA256:
        raise ValueError("Pinned official Xtensa 15.2 compiler required")
    revision, dirty = head(ROOT, args.allow_dirty)
    records = [build(args, args.output/name, revision, dirty) for name in ("first", "repeat")]
    for name in ("waterfall.full.elf", "waterfall.elf", "waterfall.json"):
        if (args.output/"first"/name).read_bytes() != (args.output/"repeat"/name).read_bytes():
            raise ValueError("Independent repeat differs: " + name)
    receipt = {"schema": 1, "source": revision, "source_dirty": dirty,
               "complete_original_and_compact_identical": True, "builds": records,
               "hardware_tested": False, "product_selection_qualified": False}
    (args.output/"receipt.json").write_text(json.dumps(receipt, indent=2)+"\n")
    print(json.dumps({"sha256": records[0]["sha256"], "bytes": records[0]["bytes"],
                      "original": records[0]["original"], "complete_repeat_identical": True}), flush=True)


if __name__ == "__main__":
    main()
