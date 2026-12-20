#!/usr/bin/env python3
"""Current RF controller and real canvas provider with resident dispatch doubles.

Reuses the historical geometry/pixel oracle and current controller fixtures.
The exact native build defines, generated adapter and dependency closure are
required. Host callbacks verify quiescence and live model preservation; actual
Runtime dispatch and static target admission are qualified separately.
"""
import argparse
import json
import os
import subprocess
from pathlib import Path

import test_shared_sdr_canvas as canvas

ROOT = Path(__file__).resolve().parents[1]


def fixture():
    source = canvas.fixture()
    source = canvas.once(source,
        'static void fx_io(void){assert(!fx_radio_retained&&!fx_storage_retained);}',
        'static unsigned sc_retention_count;\n'
        'static void fx_io(void){assert(!sc_retention_count&&!fx_radio_retained&&!fx_storage_retained);}')
    source = canvas.once(source,
        'static bool fx_health(risc_runtime_health_v1*h){h->uptime_ms=fx_ticks;return true;}',
        'static bool fx_health(risc_runtime_health_v1*h){assert(!sc_retention_count);h->uptime_ms=fx_ticks;return true;}')
    source = canvas.once(source, '#include "rf_shared_canvas_declarations.inc"',
        '#include "rf_shared_canvas_declarations.inc"\n#include "rf_resident_canvas_declarations.inc"')
    source = canvas.once(source, ' extern bool rf_host_idle_due(void);\n V("idle_due",rf_host_idle_due());',
        ' V("resident_polls",rc_polls);V("resident_controls",rc_controls);V("resident_policies",rc_policies);'
        'V("retry",capture_retries);V("retry_delay",capture_retry_delay);V("capture_requested",capture_requested);')
    source = canvas.once(source, '#include "rf_shared_canvas_peripherals.inc"',
        '#define rf_host_probe_replay_defer rf_host_probe_frame_defer\n'
        '#include "rf_shared_canvas_peripherals.inc"\n#undef rf_host_probe_replay_defer\n'
        '#include "rf_resident_canvas_fixture.inc"')
    source = canvas.once(source, 'int sc_status=sc_command(op);',
        'int sc_status=rc_command(op);if(!sc_status)sc_status=sc_command(op);')
    source = canvas.once(source, '.boot_provider_absent=sc_boot_provider_absent};',
        '.boot_provider_absent=sc_boot_provider_absent,.resident_shell=rc_get};')
    return canvas.once(source, '#include "rf_shared_canvas_main.inc"',
        '#include "rf_resident_canvas_main.inc"')


def observed_adapter(original):
    return (
        '#define portable_sdr_canvas_refresh_geometry rf_host_canvas_refresh_impl\n'
        + original.read_text() + '\n#undef portable_sdr_canvas_refresh_geometry\n'
        '#if defined(PORTABLE_QUICK_ACTIONS) || defined(PORTABLE_APP_SLEEP_LOCAL)\n'
        '#error resident qualification must not substitute a local OS lifecycle\n#endif\n'
        'static unsigned rf_host_refresh_count;\n'
        'bool portable_sdr_canvas_refresh_geometry(void){rf_host_refresh_count++;return rf_host_canvas_refresh_impl();}\n'
        'unsigned rf_host_canvas_refresh_count(void){return rf_host_refresh_count;}\n'
        'unsigned rf_host_canvas_pending(void){return (surface.frame?1u:0u)|(paper_token?2u:0u)|'
        '(rf_canvas.surface.lease?4u:0u)|(rf_canvas.surface.receipt?8u:0u)|(alarm_modal?256u:0u);}\n'
        'bool rf_host_probe_frame_defer(void){if(rf_host_canvas_pending())return false;'
        'unsigned w=info.width,h=info.height;risc_display_info_v1 next={0};'
        'if(!display->get_info(display->context,&next)||(next.width==w&&next.height==h))return false;'
        'surface.frame=1;bool ok=rf_host_canvas_refresh_impl();'
        'bool unchanged=info.width==w&&info.height==h&&surface.frame==1;surface.frame=0;return ok&&unchanged;}\n'
        'unsigned rf_host_canvas_contract(void){return (rf_canvas.input_active?1u:0u)|'
        '((info.flags&RISC_DISPLAY_INFO_BRIGHTNESS)?2u:0u);}\n')


def scene(case):
    # Local idle timers and Quick replay do not exist in this build. The same
    # actual capture/time advance now proves resident policy stays inhibited.
    lines = canvas.scene(case).splitlines()
    result = []
    for line in lines:
        if line == 'check idle_due eq 0':
            result.append('remember resident_polls')
        elif line == 'check idle_due eq 1':
            result.append('same resident_polls')
        elif line != 'sc_replay_consumed':
            result.append(line)
    return '\n'.join(result)+'\n'


def scenarios():
    entries = [(f'geometry-{index}', case, scene(case) if case[-1] else 'finish\n', {})
               for index, case in enumerate(canvas.cases())]
    square = (240, 240, 5, 0, 0, 0, 0, 0, 0, 2, 0, 1)
    controls = '''wait 10
sc_geometry
check running eq 1
home
wait 8
check resident_controls eq 1
rc_preserved
remember resident_controls
wait 8
same resident_controls
nav 2
wait 5
check running eq 1
finish
'''
    entries += [('controls-return', square, controls, {}),
                ('controls-busy-return', square, controls.replace('resident_controls eq 1', 'resident_controls eq 2'), {'RF_RESIDENT_BUSY': '1'})]
    deferred = '''wait 8
set frame_delay 200
nav 8
wait 3
check frame_pending eq 1
remember resident_controls
home
wait 4
same resident_controls
release_frame
wait 8
check resident_controls eq 1
rc_preserved
finish
'''
    entries.append(('controls-pending-frame', square, deferred, {}))
    retry = '''wait 4
check running eq 1
rc_policy_on
remember resident_polls
remember resident_policies
remember suspends
set jump 61000
wait 3
same resident_polls
same resident_policies
same suspends
set poll_ms 1
set rf_failure 4
set jump 1000
rc_wait_retry
check retry eq 1
check capture_active eq 1
remember captures
wait 50
same captures
same resident_polls
same resident_policies
set jump 251
rc_wait_recovered
check retry eq 0
check running eq 1
same resident_polls
nav 2
wait 8
check running eq 0
check capture_active eq 0
check resident_policies ge 1
nav 2
wait 5
check running eq 1
finish
'''
    entries.append(('capture-retry-policy', square, retry, {}))
    entries.append(('resident-home', square, 'wait 8\nsc_geometry\nnav 256\nwait 4\nfinish\n', {'RF_RESIDENT_EXPECT_HOME': '1'}))
    entries.append(('root-back-route', square, 'wait 8\nsc_geometry\nnav 1\nwait 4\nfinish\n', {'RF_RENDER_EXPECT_LAUNCH': '1'}))
    for mode in (1, 2, 3):
        entries.append((f'bind-{mode}', square, 'finish\n', {'RF_RESIDENT_BIND_MODE': str(mode)}))
    for name, status in (('exit', 2), ('denied', -1), ('unknown-retained', 77)):
        entries.append(('controls-'+name, square, 'wait 8\nsc_geometry\nhome\nwait 8\nfinish\n', {'RF_RESIDENT_REPLY': str(status)}))
    badge = (466, 466, 5, 0, 0, 69, 69, 69, 69, 2, 0, 1)
    for name in ('absent-radio', 'unreadable-policy'):
        entries.append((name, badge, 'wait 12\nsc_geometry\nrc_receiver_status\nfinish\n', {'RF_SHARED_BADGE_RECEIVER_CASE': name}))
    for name in ('acquire-denied', 'pause-refused'):
        entries.append(('broadcast-'+name, badge, 'finish\n', {'RF_SHARED_BROADCAST_FAULT': name}))
    return entries


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('shared', 'canvas-system', 'output'):
        parser.add_argument('--'+name, type=Path, required=True)
    parser.add_argument('--cc', default='cc')
    parser.add_argument('--case', action='append', help='Development: select named scenarios; selection is recorded')
    args = parser.parse_args()
    shared, system, out = args.shared.resolve(), args.canvas_system.resolve(), args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    build = json.loads((shared/'build.json').read_text())
    if build.get('profile') != 'resident-only':
        raise ValueError('Resident-only target receipt required')
    if subprocess.check_output(['git', '-C', str(system), 'rev-parse', 'HEAD'], text=True).strip() != build['source_pins']['canvas_system']:
        raise ValueError('Canvas source identity differs')
    subprocess.run(['git', '-C', str(system), 'diff', '--exit-code', 'HEAD', '--'], check=True)
    for name, digest in build['dependencies'].items():
        if canvas.sha(name) != digest:
            raise ValueError('Native dependency changed: '+name)
    if canvas.sha(shared/'waterfall.elf') != build['sha256'] or canvas.sha(shared/'waterfall.full.elf') != build['original']['sha256']:
        raise ValueError('Target artifact changed')
    src = out/'rf-resident-canvas.c'
    src.write_text(fixture())
    observed = out/'adapter-observed.c'
    observed.write_text(observed_adapter(shared/'adapter/adapter.c'))
    fixture_dir = ROOT/'test/native_apps'
    record = {'schema': 1, 'scope': __doc__, 'hardware_verified': False,
              'shipping_build': str(shared/'build.json'), 'shipping_elf_sha256': build['sha256'],
              'shipping_original_sha256': build['original']['sha256'], 'source_dirty': build['source_dirty'],
              'fixture_sha256': canvas.sha(src), 'case_selection': args.case,
              'sanitizer_scope': 'ASan/UBSan; leak checking disabled for intentional retained-custody cases; ordinary cleanup checks exact owned resources',
              'commands': [], 'runs': [], 'contracts': []}
    evidence = out/'evidence.json'

    def save():
        evidence.write_text(json.dumps(record, indent=2)+'\n')

    save()
    include_flags = []
    for command in build['commands']:
        for flag in command:
            if flag.startswith('-I') and flag not in include_flags:
                include_flags.append(flag)
    selected = scenarios()
    if args.case:
        selected = [entry for entry in selected if entry[0] in args.case]
        if len(selected) != len(set(args.case)):
            raise ValueError('Unknown or duplicated case')
    for sanitized in (False, True):
        suffix = '-san' if sanitized else ''
        san = ['-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer', '-no-pie'] if sanitized else []
        env = {**os.environ, 'RF_RENDER_ASYNC': '1', 'RF_RENDER_NO_IMAGES': '1',
               'ASAN_OPTIONS': 'detect_leaks=0:halt_on_error=1', 'UBSAN_OPTIONS': 'halt_on_error=1'}
        for name, source, defines in (
            ('custody', ROOT/'test/native_apps/sdr_optional_custody_test.c', []),
            ('required-binding', ROOT/'Apps/shared_sdr/sdr_resident_select_test.c', ['-DSDR_REQUIRE_RESIDENT']),
            ('historical-binding', ROOT/'Apps/shared_sdr/sdr_resident_select_test.c', []),
        ):
            exe = out/(name+suffix)
            # Historical selector includes its committed file, not the materialized current one.
            command = [args.cc, '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                       '-Wno-unused-function', *san, *defines, *include_flags, str(source), '-o', str(exe)]
            canvas.run_logged(command, out/(exe.name+'-compile.log'), 'contract-compile', evidence)
            result = canvas.run_logged([str(exe)], out/(exe.name+'.log'), 'contract', evidence, env=env)
            record['contracts'].append({'name': name, 'sanitized': sanitized, 'command': command, 'stdout': result.stdout})
            save()
        objects = []
        for index, shipping in enumerate(build['commands']):
            if '-c' not in shipping:
                continue
            original = Path(shipping[shipping.index('-c')+1])
            if original.name == 'SingleFloatDivisionCompat.c':
                continue
            source = src if original == ROOT/'Apps/waterfall.c' else observed if original == shared/'adapter/adapter.c' else original
            common = []
            flags = iter(shipping[1:])
            for flag in flags:
                if flag.startswith(('-D', '-I')):
                    common.append(flag)
                elif flag == '-include':
                    common.extend((flag, next(flags)))
            obj = out/(str(index)+suffix+'.o')
            command = [args.cc, '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
                       '-Wno-misleading-indentation', *san, *common, '-DRF_RENDER_ORDERED_INPUT',
                       '-DRF_RENDER_MONITOR_STATE', '-DFX_W=1088u', '-DFX_H=1088u',
                       '-I'+str(fixture_dir), '-I'+str(system/'Services/canvas_host'),
                       '-I'+str(system/'Services/scene_profile'), '-I'+str(system/'lib/PortableApps/include'),
                       '-c', str(source), '-o', str(obj)]
            canvas.run_logged(command, out/(obj.stem+'.log'), 'compile', evidence)
            record['commands'].append(command)
            objects.append(obj)
        exe = out/('resident-canvas'+suffix)
        command = [args.cc, *san, *map(str, objects), '-lm', '-o', str(exe)]
        canvas.run_logged(command, out/(exe.name+'-link.log'), 'link', evidence)
        record['commands'].append(command)
        save()
        for name, case, actions, extra in selected:
            destination = out/(name+suffix)
            destination.mkdir()
            script = destination/'actions.txt'
            script.write_text(actions)
            command = [str(exe), str(destination), str(script), *map(str, case)]
            result = canvas.run_logged(command, destination/'run.log', name, evidence, env={**env, **extra})
            record['runs'].append({'name': name, 'case': case, 'logical': canvas.logical(case),
                                  'sanitized': sanitized, 'command': command, 'environment': extra,
                                  'returncode': result.returncode, 'stdout': result.stdout,
                                  'log': str(destination/'run.log')})
            save()
            print(name, sanitized, result.stdout.strip(), flush=True)


if __name__ == '__main__':
    main()
