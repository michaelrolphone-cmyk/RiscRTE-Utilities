#!/usr/bin/env python3
"""Generic policy projection guards, not device execution."""
import copy,json,unittest
from pathlib import Path
from project_schedule_scene import project, project_app_owned
from build_shared_scene_apps import inventory, selection_manifests
class Projection(unittest.TestCase):
 def fixture(self,version=1):
  key='timer_cfg' if version==1 else 'timer_utc_cfg'
  app={'type':'application','architecture':'xtensa-esp32s3','entry':'app_main','id':'countdown','file_name':'countdown.elf','requires':[],'optional':[{'capability':c,'api':1} for c in ('ui.scene','countdown.control','storage.app-data','storage.key-value')]}
  scheduler={'manifest':'scheduler.json','key_value':[{'key':key,'namespace':3,'access':'read'},{'key':'occurrence','namespace':4,'access':'read-write'}]}
  boot={'drivers':[scheduler,{'manifest':'scene.json'}],'app_capabilities':[{'manifest':'countdown.json','grants':[{'capability':'storage.key-value','api':1,'instance_id':3}],'image_source':{'path':'Apps/countdown/countdown.elf','volume_instance':12},'retained_metadata':True},{'manifest':'other.json','grants':[]}]}
  manifests={'countdown.json':dict(app,icon='old-icon'),'scheduler.json':{'provides':[{'capability':'alarm.service','api':version}]},'scene.json':{'provides':[{'capability':'ui.scene','api':1}]}}
  controls={k:{'type':'driver','driver_abi':2,'architecture':'xtensa-esp32s3','file_name':'driver.elf','id':'countdown-control-'+k,'provides':[{'capability':'countdown.control','api':1}],'requires':[{'capability':'storage.key-value.bound','api':1},{'capability':'alarm.service','api':v},{'capability':'rtc.clock' if v==1 else 'platform.realtime','api':2 if v==1 else 1}]} for k,v in [('raw',1),('utc',2)]}
  return [boot,manifests,app,controls,66,{1,2,3,4,65}]
 def call(self,args,**kw):return project(*args,app_id=kw.get('app_id','countdown'),control_capability='countdown.control',config_keys={'raw':'timer_cfg','utc':'timer_utc_cfg'})
 def test_raw_utc_routes(self):
  for version in (1,2):
   a=self.fixture(version);original=copy.deepcopy(a);p=self.call(a)
   self.assertEqual(a,original);self.assertEqual(p['preserved_scheduler'],a[0]['drivers'][0]);self.assertEqual(p['app']['image_source'],a[0]['app_capabilities'][0]['image_source']);self.assertEqual(p['app']['manifest']['icon'],'old-icon');self.assertEqual(p['control']['driver']['key_value'][0]['namespace'],3)
 def test_real_countdown_preserves_raw_and_utc_storage_across_routes(self):
  repo=Path(__file__).resolve().parents[1]
  item=next(row for row in inventory() if row['id']=='countdown')
  profiles=selection_manifests(json.loads((repo/item['manifest_path']).read_text()),item['selection_optional'])
  for version,mode,target in [(1,'raw','twatch'),(1,'raw','waveshare'),(2,'utc','x4')]:
   for volume in (None,12,9):
    with self.subTest(clock=mode,target=target,volume=volume):
     boot,manifests,_,_,namespace,used=self.fixture(version)
     policy=boot['app_capabilities'][0]
     if volume is None: del policy['image_source']
     else: policy['image_source']['volume_instance']=volume
     if volume==9: policy['catalog_authority']=True
     clock='rtc.clock' if version==1 else 'runtime.realtime'
     clock_api=2 if version==1 else 1
     clock_id=8 if version==1 else 0
     if version==1:
      boot['drivers'].append({'manifest':'clock.json','instance_id':clock_id})
      manifests['clock.json']={'provides':[{'capability':clock,'api':clock_api}]}
     policy['grants'].extend([
      {'capability':'storage.key-value','api':1,'instance_id':1},
      {'capability':'storage.key-value.atomic','api':1,'instance_id':3},
      {'capability':'storage.shared-data','api':1,'instance_id':11,'file':'retained.dat'},
      {'capability':'alarm.service','api':version,'instance_id':0},
      {'capability':clock,'api':clock_api,'instance_id':clock_id}])
     saved=copy.deepcopy(policy['grants'])
     policy['grants'].append({'capability':'display.output','api':1,'instance_id':5})
     before=copy.deepcopy(boot)
     keys={'raw':'timer_cfg','utc':'timer_utc_cfg'}
     result=project_app_owned(boot,manifests,profiles[target],namespace,used,config_keys=keys)
     self.assertEqual(before,boot)
     self.assertEqual(result['boot']['drivers'],boot['drivers'])
     self.assertEqual(result['clock_binding'],mode)
     self.assertEqual(result['preserved_scheduler'],boot['drivers'][0])
     projected=result['boot']['app_capabilities'][0]
     self.assertEqual(projected['grants'][2:],saved)
     self.assertEqual([g['capability'] for g in projected['grants'][:2]],['ui.scene','storage.app-data'])
     self.assertEqual(projected.get('image_source'),policy.get('image_source'))
     self.assertEqual(projected.get('catalog_authority'),policy.get('catalog_authority'))
     self.assertEqual(result['app'].get('sd_manifest'),'Apps/countdown/manifest.json' if volume else None)
     for kind in ('storage.key-value','alarm.service',clock):
      rejected=copy.deepcopy(boot)
      r=rejected['app_capabilities'][0]
      r['grants']=[g for g in r['grants'] if g['capability']!=kind]
      with self.assertRaises(ValueError):
       project_app_owned(rejected,manifests,profiles[target],namespace,used,config_keys=keys)
 def test_missing_preservation_declaration(self):
  a=self.fixture();a[2]['optional'].pop()
  with self.assertRaisesRegex(ValueError,'key-value contract'):self.call(a)
 def test_existing_writer_requires_review(self):
  a=self.fixture();a[0]['drivers'][0]['key_value'][0]['access']='read-write'
  with self.assertRaisesRegex(ValueError,'writer'):self.call(a)
 def test_duplicate_and_malformed_authority(self):
  for change in ('duplicate','boolean','wrong-api','wrong-owner','undeclared'):
   a=self.fixture();grants=a[0]['app_capabilities'][0]['grants']
   if change=='duplicate':grants.append(dict(grants[0]))
   if change=='boolean':grants[0]['api']=True
   if change=='wrong-api':grants[0]['api']=2
   if change=='wrong-owner':a[1]['countdown.json']['id']=a[2]['id']='unrelated'
   if change=='undeclared':grants.append(dict(grants[0],capability='storage.key-value.atomic'))
   with self.assertRaises(ValueError):self.call(a)
 def test_stale_allocation_inventory(self):
  a=self.fixture()
  a[0]['app_capabilities'][1]['grants']=[{'capability':'storage.app-data','api':1,'instance_id':66}]
  with self.assertRaisesRegex(ValueError,'already in use'):self.call(a)
 def test_invalid_namespace(self):
  for n in (0,-1,True,3,65,0x80000000):
   a=self.fixture();a[4]=n
   with self.assertRaises(ValueError):self.call(a)
 def test_identity(self):
  a=self.fixture();a[2]['entry']='other'
  with self.assertRaises(ValueError):self.call(a)
 def test_redirected_authority(self):
  a=self.fixture();a[0]['drivers'][0]['key_value'][0]['namespace']=99
  with self.assertRaises(ValueError):self.call(a)
 def test_existing_draft(self):
  a=self.fixture();a[0]['app_capabilities'][0]['grants'].append({'capability':'storage.app-data','instance_id':62})
  with self.assertRaises(ValueError):self.call(a)
 def test_ambiguous_scheduler(self):
  a=self.fixture();a[0]['drivers'].append(copy.deepcopy(a[0]['drivers'][0]))
  with self.assertRaises(ValueError):self.call(a)
 def test_existing_control(self):
  a=self.fixture();a[1]['countdown-control/manifest.json']={}
  with self.assertRaises(ValueError):self.call(a)
 def test_capability_contract(self):
  a=self.fixture();a[2]['optional']=[]
  with self.assertRaises(ValueError):self.call(a)
 def test_traversal(self):
  for path in ('/escape','../escape','Apps/../escape','Apps\\escape','.','Apps/\n/countdown.elf','Apps/countdown/image-deadbeef.elf'):
   a=self.fixture();a[0]['app_capabilities'][0]['image_source']['path']=path
   with self.assertRaises(ValueError):self.call(a)
 def test_provider_identity(self):
  for key,value in [('id','other'),('type','application'),('driver_abi',1),('architecture','other'),('file_name','other.elf')]:
   a=self.fixture();a[3]['raw'][key]=value
   with self.assertRaises(ValueError):self.call(a)
 def test_extra_dependency(self):
  a=self.fixture();a[3]['raw']['requires'].append({'capability':'secret','api':1})
  with self.assertRaises(ValueError):self.call(a)
 def test_extra_provider(self):
  a=self.fixture();a[3]['raw']['provides'].append({'capability':'secret','api':1})
  with self.assertRaises(ValueError):self.call(a)
 def test_unsafe_id(self):
  with self.assertRaises(ValueError):self.call(self.fixture(),app_id='../escape')
if __name__=='__main__':unittest.main()
