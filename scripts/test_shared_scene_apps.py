#!/usr/bin/env python3
"""Guard shared-app identities, profile-free recipes and byte-identical selections."""
import copy,json,tempfile,unittest
from pathlib import Path
from build_shared_scene_apps import inventory,distribute,select_rows
class SharedApps(unittest.TestCase):
 def setUp(self):
  self.temp=tempfile.TemporaryDirectory();self.root=Path(self.temp.name);(self.root/'Apps').mkdir()
  (self.root/'Apps/app.c').write_text('void app_main(void){}')
  self.manifest={'id':'app','version':'1','file_name':'app.elf','type':'application','architecture':'xtensa-esp32s3','entry':'app_main'}
  self.row={'id':'app','version':'1','file_name':'app.elf','runtime_profile':'shared-scene-v1','manifest_path':'Apps/app.json','sources':['Apps/app.c'],'exports':['app_main']}
 def tearDown(self):self.temp.cleanup()
 def save(self,rows=None):
  (self.root/'Apps/app.json').write_text(json.dumps(self.manifest));(self.root/'utilities-manifest.json').write_text(json.dumps({'shared_scene_apps':rows or [self.row]}))
 def test_cohort_default(self):
  rows=[{"id":"a"},{"id":"b"}];self.assertEqual(select_rows(rows),rows)
 def test_cohort_explicit(self):
  rows=[{"id":"a"},{"id":"b"},{"id":"c"}];self.assertEqual(select_rows(rows,["c","a"]),[rows[0],rows[2]]);self.assertEqual(select_rows(rows,"b"),[rows[1]])
 def test_cohort_invalid(self):
  for selection in ([],["a","a"],["missing"]):self.assertRaises(ValueError,select_rows,[{"id":"a"}],selection)
 def test_valid(self):self.save();self.assertEqual(inventory(self.root)[0],self.row)
 def test_identity(self):self.row['version']='2';self.save();self.assertRaises(ValueError,inventory,self.root)
 def test_device_flags(self):self.row['defines']=['-DWATCH'];self.save();self.assertRaises(ValueError,inventory,self.root)
 def test_duplicate(self):self.save([self.row,copy.deepcopy(self.row)]);self.assertRaises(ValueError,inventory,self.root)
 def test_escape(self):self.row['sources']=['../outside.c'];self.save();self.assertRaises(ValueError,inventory,self.root)
 def test_id_traversal(self):
  self.row['id']=self.manifest['id']='../escaped';self.save();self.assertRaises(ValueError,inventory,self.root)
 def test_id_absolute(self):
  self.row['id']=self.manifest['id']='/tmp/escaped';self.save();self.assertRaises(ValueError,inventory,self.root)
 def test_exports(self):self.row['exports']=['app_main','physical_device_driver'];self.save();self.assertRaises(ValueError,inventory,self.root)
 def test_non_elf(self):
  self.row['file_name']=self.manifest['file_name']='app.bin';self.save();self.assertRaises(ValueError,inventory,self.root)
 def test_receipt_collision(self):
  self.row['file_name']=self.manifest['file_name']='build.json';self.save();self.assertRaises(ValueError,inventory,self.root)
 def test_manifest_receipt_collision(self):
  self.row['file_name']=self.manifest['file_name']='build.elf';self.save();self.assertRaises(ValueError,inventory,self.root)
 def test_wrong_sidecar(self):
  package=self.root/'package';package.mkdir();(package/'app.elf').write_bytes(b'module');(package/'app.json').write_text('{}')
  self.assertRaises(ValueError,distribute,package,self.manifest,self.root/'out')
 def test_selection(self):
  package=self.root/'package';package.mkdir();(package/'app.elf').write_bytes(b'exact compiled module');(package/'app.json').write_text(json.dumps(self.manifest))
  out=self.root/'out';result=distribute(package,self.manifest,out)
  self.assertEqual(set(result),{'x4','twatch','waveshare'});self.assertEqual(len({v['sha256'] for v in result.values()}),1)
  for value in result.values():self.assertEqual((out/value['path']).read_bytes(),(package/'app.elf').read_bytes())
class SelectionManifests(unittest.TestCase):
    def test_countdown_declarations_and_identical_bytes(self):
        import build_shared_scene_apps as build
        import json
        import tempfile
        from pathlib import Path
        row = next(row for row in build.inventory() if row['id'] == 'countdown')
        manifest = json.loads((build.ROOT/row['manifest_path']).read_text())
        with tempfile.TemporaryDirectory() as scratch:
            output = Path(scratch)
            image = output/manifest['file_name']
            image.write_bytes(b'one ELF for all deployments')
            image.with_suffix('.json').write_text(json.dumps(manifest))
            result = build.distribute(output, manifest, output, row['selection_optional'])
            self.assertEqual(len({x['sha256'] for x in result.values()}), 1)
            for target, selected in result.items():
                path = output/selected['path']
                self.assertEqual(path.read_bytes(), image.read_bytes())
                actual = json.loads(path.with_suffix('.json').read_text())
                extra = {(d['capability'], d['api']) for d in actual['optional']
                         if d not in manifest['optional']}
                expected = ({('alarm.service', 2), ('runtime.realtime', 1)}
                            if target == 'x4' else {('alarm.service', 1), ('rtc.clock', 2)})
                self.assertEqual(extra, expected)
                self.assertEqual({k:v for k,v in actual.items() if k != 'optional'},
                                 {k:v for k,v in manifest.items() if k != 'optional'})

    def test_rejects_incomplete_duplicate_or_malformed_projection(self):
        import build_shared_scene_apps as build
        manifest = {'optional': [{'capability': 'ui.scene', 'api': 1}]}
        valid = [{'capability': 'alarm.service', 'api': 1}]
        for invalid in ([], valid + valid, [{'capability': 'ui.scene', 'api': 2}],
                        [{'capability': 'rtc.clock', 'api': True}],
                        [{'capability': 'rtc.clock', 'api': 2, 'instance_id': 8}]):
            selections = dict.fromkeys(build.TARGETS, valid)
            selections['x4'] = invalid
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                build.selection_manifests(manifest, selections)
        with self.assertRaises(ValueError):
            build.selection_manifests(manifest, {'x4': valid})


if __name__=='__main__':unittest.main()
