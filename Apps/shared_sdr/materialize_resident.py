#!/usr/bin/env python3
"""Select the resident-only Waterfall lifecycle over the frozen canvas recipe.

The historical materializers remain reproducible. This explicit current route
keeps their checked capability transport and custody fixes, but has no local
Quick Controls or native sleep implementation. Every source edit has one exact
anchor; the original System blobs are validated by the frozen materializer.
"""
import argparse
import json
from pathlib import Path

from materialize_lifecycle import materialize


def once(text, old, new):
    if text.count(old) != 1:
        raise ValueError("Ambiguous resident lifecycle anchor: " + old[:100])
    return text.replace(old, new, 1)


def resident(system, output):
    here = Path(__file__).resolve().parent
    recipe = here / "lifecycle_recipe.json"
    config = json.loads(recipe.read_text())
    materialize(system, output, recipe)
    adapter = (output / "adapter.c").read_text()
    adapter = once(adapter,
        "/* Shared foreground links both paths. Only the negotiated lifecycle owns controls. */\n"
        "static bool sdr_resident_active, sdr_lifecycle_started;",
        "#if !defined(PORTABLE_RESIDENT_SHELL_CLIENT) || !defined(PORTABLE_RF_SHARED_CANVAS)\n"
        '#error "Waterfall current route requires a resident canvas foreground"\n'
        "#endif\n"
        "#if defined(PORTABLE_QUICK_ACTIONS) || defined(PORTABLE_QUICK_RADIOS) || defined(PORTABLE_APP_SLEEP_LOCAL)\n"
        '#error "Quick Controls and native sleep belong to the resident host"\n'
        "#endif\n"
        "static bool sdr_resident_active, sdr_lifecycle_started;")
    adapter = once(adapter,
        "  /* Optional resident role is resolved only at app_main, never during init. */",
        "  /* Require the ABI before acquiring providers; bind the role only in app_main. */\n"
        "  if(rt->struct_size<RISC_RUNTIME_RESIDENT_SHELL_V1_SIZE || !rt->resident_shell)return -1;")
    adapter = once(adapter, config["append_adapter"], """
/* The controller and its stack remain the same owner across host presentation. */
bool portable_sdr_lifecycle_start(void) {
 if(sdr_lifecycle_started)return !failed && !native_custody_retained;
 if(failed || native_custody_retained || !sdr_resident_select())return false;
#ifdef PORTABLE_CONTEXTS_CLIENT
 if(!contexts_controls_load())return false;
#endif
 sdr_lifecycle_started=true;return !failed && !native_custody_retained;
}
""")
    (output / "adapter.c").write_text(adapter)

    # The canonical foreground Contexts policy reads preference data; it has no
    # local Quick sheet. The mixed historical variant is not part of this route.
    (output / "contexts_policy.inc").write_bytes(
        (system / "lib/PortableApps/src/contexts_policy.inc").read_bytes())
    alarm = (output / "alarm.inc").read_text()
    alarm = once(alarm,
        "static void sdr_quick_alarm_capabilities(void) {\n"
        " if(!sdr_alarm_available()){quick.ui.dnd_valid=false;quick.ui.volume_valid=false;}\n"
        "}\n", "")
    (output / "alarm.inc").write_text(alarm)
    for source, target in (
        ("sdr_resident_required.inc", "sdr_resident_select.inc"),
        ("sdr_resident_controls.inc", "sdr_controls_dispatch.inc"),
    ):
        (output / target).write_bytes((here / source).read_bytes())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--system", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    resident(args.system.resolve(), args.output.resolve())
