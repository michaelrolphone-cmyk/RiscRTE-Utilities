import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'scripts'))
from package_shared_viewer import boot_bytes, encode


class BootEncoding(unittest.TestCase):
    def test_routes_policies_and_string_whitespace_survive(self):
        boot = {'drivers':[{'manifest':'viewer-canvas/manifest.json','bindings':[
                    {'capability':'ui.presentation-profile','api':1,'instance_id':0}]}],
                'app_capabilities':[{'manifest':'model_viewer.json',
                    'image_source':{'path':'Apps/Viewer  3D/model_viewer.elf','volume_instance':9},
                    'grants':[{'capability':'storage.key-value','api':1,'instance_id':3}]}],
                'resident_shell':{'api':1,'host':'default.elf','foreground':['model_viewer.elf']},
                'values':['a  b', 'line\nbreak', True, None, 1, 1.0, '☀']}
        pretty = encode(boot)
        raw = boot_bytes(boot)
        self.assertLess(len(raw),len(pretty))
        self.assertEqual(encode(json.loads(raw)),pretty)
        self.assertEqual(boot_bytes(dict(reversed(list(boot.items())))),raw)
        self.assertEqual(boot_bytes(json.loads(raw)),raw)
        self.assertEqual(encode(boot),pretty)

    def test_invalid_numbers_are_rejected(self):
        with self.assertRaises(ValueError):
            boot_bytes({'api':float('nan')})
