#!/usr/bin/env python3
"""Exercise actual unloadable Countdown/provider ELFs with the production Runtime."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from scene_support import ROOT, sdk, time_sources


def link_replace(source, destination):
    if os.path.exists(destination): os.unlink(destination)
    os.link(source,destination)
    return destination

def run(runtime: Path, system: Path, output: Path, sanitize: bool, headless_only: bool = False, scheduler_source: Path | None = None) -> None:
    countdown_sources = [ROOT/'Apps/countdown_scene.c', ROOT/'Apps/countdown_raw_core.c',
                         ROOT/'Apps/countdown_utc_core.c', *time_sources(system)]
    tracked = [*(Path(x) for x in countdown_sources if Path(x).is_file()), ROOT/'Apps/CountdownAppControl.h', ROOT/'Apps/CountdownAppStore.h',
               ROOT/'Services/countdown_control/control.c',
               ROOT/'Services/alarm_service/service.c', Path(__file__)]
    for directory in (ROOT/'lib/Alarm',ROOT/'test/shared_countdown',runtime/'src',
                      runtime/'lib/ArduinoJson/src',runtime/'include',runtime/'test/drivers/stubs',
                      system/'Services/scene_host',system/'Services/scene_profile',
                      system/'lib/PortableApps/include',system/'lib/PortableApps/src',
                      system/'lib/PortableApps/time'):
        tracked += [p for p in directory.rglob('*') if p.is_file() and '__pycache__' not in str(p)]
    provenance = {str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(set(tracked))}
    if os.environ.get('COUNTDOWN_REUSE_RUNTIME'):
        previous=json.loads((output/'sources.json').read_text())
        for path in [*runtime.rglob('*.cpp'),ROOT/'test/shared_countdown/runtime_test.cpp',ROOT/'test/shared_countdown/hardware.c']:
            if str(path) in previous: assert provenance.get(str(path))==previous[str(path)], 'Runtime reuse input changed'
    (output/'sources.json').write_text(json.dumps(provenance,indent=2)+'\n')
    previous_sdk={str(p.relative_to(output/'sdk')):hashlib.sha256(p.read_bytes()).hexdigest() for p in (output/'sdk').rglob('*') if p.is_file()} if os.environ.get('COUNTDOWN_REUSE_RUNTIME') else {}
    include = sdk(runtime, system, output/'sdk')
    sdk_hashes={str(p.relative_to(output/'sdk')):hashlib.sha256(p.read_bytes()).hexdigest() for p in (output/'sdk').rglob('*') if p.is_file()}
    if previous_sdk: assert previous_sdk==sdk_hashes, 'Compiled Runtime SDK changed during reuse'
    (output/'sdk-inputs.json').write_text(json.dumps(sdk_hashes,indent=2)+'\n')
    (output/'compiler-tmp').mkdir(exist_ok=True)
    os.environ['TMPDIR']=str(output/'compiler-tmp')
    cc, cxx = os.environ.get('CC', 'cc'), os.environ.get('CXX', 'c++')
    san = (['-g0', '-pipe', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
            '-fno-omit-frame-pointer'] if sanitize else ['-g0', '-pipe'])
    cflags = [*san, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-I'+str(include)]
    shared = ['-fPIC', '-fvisibility=hidden', '-shared']
    if os.uname().sysname == 'Darwin':
        shared += ['-undefined', 'dynamic_lookup']
    def build(destination: Path, sources: list[Path | str], defines: list[str] = [], dso: bool = True):
        subprocess.run([cc, *cflags, *(shared if dso else ['-c']), *defines,
                        *map(str, sources), '-o', str(destination)], check=True)
    common = output/'common'
    common.mkdir(exist_ok=True)
    build(common/'countdown.elf', [*countdown_sources, ROOT/'test/shared_countdown/hooks.c'])
    build(common/'scene-host.elf', [system/'Services/scene_host/host.c'])
    for index,(name,capability,api) in enumerate((('display','display.output',1),('touch','input.touch.raw',1),('navigation','input.navigation',1))):
        build(common/(name+'.elf'),[ROOT/'test/shared_countdown/provider.c'],[f'-DPROVIDER_INDEX={index}',f'-DPROVIDER_ID="{name}"',f'-DPROVIDER_CAP="{capability}"',f'-DPROVIDER_API={api}'])
    build(common/'launcher.elf', [ROOT/'test/shared_countdown/launcher.c'])
    build(output/'hardware.o',[ROOT/'test/shared_countdown/hardware.c'],dso=False)
    # Host helper's time conversion is linked once into the executable, not any
    # application. The product application itself remains exactly the same DSO.
    for index,source in enumerate(time_sources(system)):
        build(output/f'time{index}.o',[source],dso=False)
    sources = ('bootstrap/Json.cpp', 'bootstrap/Board.cpp', 'bootstrap/Runtime.cpp',
               'runtime/streams/AppStreamSessions.cpp', 'runtime/streams/ProviderQueueHost.cpp',
               'runtime/drivers/ProviderGraphV2.cpp', 'runtime/drivers/ProviderModuleV2.cpp',
               'runtime/storage/AppDataFiles.cpp')
    executable=output/'runtime-test'
    cppflags=[*san,'-std=c++17','-O0','-Wall','-Wextra','-Werror',
              '-Wno-missing-field-initializers','-DRISC_RUNTIME_PROVIDER_CAPACITY=28','-I'+str(include),
              *['-I'+str(runtime/path) for path in ('src','lib/ArduinoJson/src','test/drivers/stubs','test')]]
    if not os.environ.get('COUNTDOWN_REUSE_RUNTIME'):
        objects=[]
        for index,source in enumerate([*[runtime/'src'/source for source in sources],ROOT/'test/shared_countdown/runtime_test.cpp']):
            obj=output/f'runtime{index}.o'
            subprocess.run([cxx,*cppflags,'-c',str(source),'-o',str(obj)],check=True)
            objects.append(obj)
        subprocess.run([cxx,*san,'-rdynamic',*map(str,objects),str(output/'hardware.o'),
                        *[str(output/f'time{i}.o') for i in range(3)],'-ldl','-o',str(executable)],check=True)
    env=dict(os.environ)
    if scheduler_source: env['ALARM_SCENE_SCHEDULES_ONLY']='1'
    env.setdefault('ASAN_OPTIONS','detect_leaks=0')
    results=[]
    app_hash=hashlib.sha256((common/'countdown.elf').read_bytes()).hexdigest()
    profiles = (('paper',None,None),) if env.get('ALARM_SCENE_COLOR_WIDTH') else (('paper',None,None),('watch',240,240),('amoled',410,502),('watch-raw',240,240),('amoled-raw',410,502))
    for profile,native_width,native_height in profiles:
        if scheduler_source and profile.endswith('-raw'):continue
        profile_env=dict(env)
        if native_width:
            profile_env['ALARM_SCENE_COLOR_WIDTH']=str(native_width)
            profile_env['ALARM_SCENE_COLOR_HEIGHT']=str(native_height)
        staging=output/profile
        shutil.copytree(common,staging,dirs_exist_ok=True,copy_function=link_replace)
        native=not profile.endswith('-raw') # Clock/service composition is independent of app geometry.
        profile_flags=['-DSCENE_PROFILE_PAPER=1','-DSCENE_DISPLAY_ROTATION=90'] if native and not profile_env.get('ALARM_SCENE_COLOR_WIDTH') else []
        build(staging/'scene-presentation-profile.elf',[system/'Services/scene_profile/profile.c'],profile_flags)
        if not native:
            for index,name,capability,api in ((3,'rtc','rtc.clock',2),(4,'haptic','haptic.effect',1),(5,'audio','audio.output',1)):
                build(staging/(name+'.elf'),[ROOT/'test/shared_countdown/provider.c'],[f'-DPROVIDER_INDEX={index}',f'-DPROVIDER_ID="{name}"',f'-DPROVIDER_CAP="{capability}"',f'-DPROVIDER_API={api}'])
        control_flags=['-DALARM_NATIVE_UTC','-DALARM_SERVICE_CLOCK_EDIT_V2'] if native else ['-DPORTABLE_RTC_UTC8_DENVER']
        build(staging/'countdown-control.elf',[ROOT/'Services/countdown_control/control.c',*time_sources(system)],control_flags)
        scheduler_flags=['-DPOINTS_IN_TIME_SERVICE','-DALARM_DND_CONTROL']
        if native:scheduler_flags += ['-DALARM_SERVICE_CLOCK_EDIT_V2','-DPOINTS_SERVICE_CONTEXT','-DALARM_NATIVE_MIXED_POINTS']
        scheduler_flags += (['-DALARM_NATIVE_UTC','-DALARM_VISUAL_ONLY','-DALARM_SERVICE_TAGGED_V2']
                            if native else ['-DALARM_VOLUME_CONTROL'])
        if scheduler_source:
            scheduler_flags=['-DALARM_NATIVE_UTC','-DALARM_NATIVE_SCHEDULES_ONLY','-DALARM_SERVICE_TAGGED_V2','-DALARM_VISUAL_ONLY','-DALARM_DND_CONTROL','-DALARM_SERVICE_CLOCK_EDIT_V2']
        scheduler_root=scheduler_source or ROOT
        build(staging/'alarm-service.elf',[scheduler_root/'Services/alarm_service/service.c',*time_sources(system)],scheduler_flags)
        for mode in ('demand','retained-providers','no-ui'):
            fixture=output/f'{profile}-{mode}'
            shutil.copytree(staging,fixture,dirs_exist_ok=True,copy_function=link_replace)
            try:
                assert hashlib.sha256((fixture/'countdown.elf').read_bytes()).hexdigest()==app_hash
                subprocess.run([str(executable),str(fixture),'paper' if native else 'raw',mode],env=profile_env,check=True)
                results.append({'profile':profile,'activation':mode,'clock_binding':'utc' if native else 'raw-calendar','width':int(profile_env.get('ALARM_SCENE_COLOR_WIDTH','800')),'height':int(profile_env.get('ALARM_SCENE_COLOR_HEIGHT',profile_env.get('ALARM_SCENE_COLOR_WIDTH','480'))),'app_sha256':app_hash,'passed':True})
            except subprocess.CalledProcessError:
                # Generated fixtures contain no user data. Preserve the exact
                # admission inputs in CI evidence rather than hiding bootstrap failures.
                for manifest in sorted(fixture.glob('*.json')):
                    print(f'FAILED FIXTURE {manifest.name}: {manifest.read_bytes()!r}', flush=True)
                raise
    assert all(hashlib.sha256(Path(p).read_bytes()).hexdigest()==h for p,h in provenance.items()), 'Source changed during qualification'
    (output/'results.json').write_text(json.dumps({'cases':results,'sanitize':sanitize,'scope':'actual host Runtime/provider/app; physical devices doubled','hardware':'not tested'},indent=2)+'\n')
    print(('Selected schedules-only' if scheduler_source else 'Current mixed-service')+' GUI/unload/continuation paths passed; host Runtime integration only, not physical acceptance.')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime',type=Path,required=True)
    parser.add_argument('--system-apps',type=Path,required=True)
    parser.add_argument('--scheduler-source',type=Path)
    parser.add_argument('--sanitize',action='store_true')
    parser.add_argument('--headless-only',action='store_true')
    parser.add_argument('--output',type=Path)
    args=parser.parse_args()
    if args.output:
        args.output.mkdir(parents=True,exist_ok=bool(os.environ.get('COUNTDOWN_REUSE_RUNTIME')))
        run(args.runtime.resolve(),args.system_apps.resolve(),args.output.resolve(),args.sanitize,args.headless_only,args.scheduler_source.resolve() if args.scheduler_source else None)
    else:
        with tempfile.TemporaryDirectory(prefix='risc-scene-runtime-') as temporary:
            run(args.runtime.resolve(),args.system_apps.resolve(),Path(temporary),args.sanitize,args.headless_only,args.scheduler_source.resolve() if args.scheduler_source else None)
