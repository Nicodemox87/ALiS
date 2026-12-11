"""Regression tests for CC snapshots / disk LAS and exact fixed-radius block context."""
import json, os, subprocess, sys, tempfile, unittest
from pathlib import Path
from unittest.mock import patch
import joblib, laspy, numpy as np
from sklearn.ensemble import RandomForestClassifier
from sklearn.impute import SimpleImputer
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from qal_ml import preparation as p
from qal_ml.model import MODEL_SCHEMA

NATIVE=os.environ.get('ALIS_TEST_BLOCK_WORKER')

@unittest.skipUnless(NATIVE,'Set ALIS_TEST_BLOCK_WORKER to the built native executable')
class PreparationTest(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.root=Path(self.temp.name)
        rng=np.random.default_rng(849);n=1500
        xyz=np.column_stack((rng.uniform(0,8,n),rng.uniform(0,8,n),rng.uniform(0,.3,n)))+[440000,4130000,580]
        xyz[:5,:2]=[[440000,4130000],[440004,4130004],[440008,4130008],[440004,4130000],[440000,4130004]]
        header=laspy.LasHeader(point_format=3,version='1.2');header.scales=[.001]*3;header.offsets=[440000,4130000,580]
        las=laspy.LasData(header);las.x=xyz[:,0];las.y=xyz[:,1];las.z=xyz[:,2];las.classification=np.full(n,7,dtype='u1')
        las.intensity=np.arange(n,dtype='u2');las.return_number=np.ones(n,dtype='u1');las.red=np.arange(n,dtype='u2')*10
        self.las=self.root/'source.las';las.write(self.las);self.xyz=np.column_stack((las.x,las.y,las.z));self.n=n
        self.names=['neighbor_count@1.2','planarity@1.2','roughness@1.2','z_range@1.2','sf:intensity']
        globaldir=self.root/'global';globaldir.mkdir();self.xyz.astype('<f8').tofile(globaldir/'xyz.f64');np.asarray(las.intensity,dtype='<f4').tofile(globaldir/'input.f32')
        request=dict(directory=str(globaldir),point_count=n,origin=self.xyz.min(axis=0).tolist(),features=self.names,supplied={'sf:intensity':'input.f32'},cache_bytes=128*1024**2,threads=2)
        p.save(globaldir/'request.json',request)
        p.run_native({'native':NATIVE},globaldir,self.root)
        self.global_features=np.fromfile(globaldir/'features.f32',dtype='<f4').reshape(n,-1)
        prep=SimpleImputer(strategy='median').fit(self.global_features);est=RandomForestClassifier(n_estimators=10,random_state=1,n_jobs=1).fit(prep.transform(self.global_features),np.where(np.arange(n)>750,6,2))
        self.model=self.root/'model.joblib';joblib.dump(dict(schema=MODEL_SCHEMA,artifact_id='block-test',classifier_id='random_forest',model_family='random_forest',estimator=est,preprocessor=prep,feature_schema={'names':self.names,'count':len(self.names)},class_mapping={'probability_column_to_asprs':[2,6]},target_domain='asprs_working',provenance={}),self.model)
        self.config=dict(model=str(self.model),source=str(self.las),native=NATIVE,metric_units=True,block_m=4,memory_gib=.6)
    def tearDown(self):self.temp.cleanup()
    def test_completed_geometric_cores_feed_model_without_recalculation(self):
        from qal_ml.prepared_reuse import create_prediction_job
        config=dict(self.config);config.pop('model');config['feature_keys']=self.names[:-1]
        geometry=self.root/'reusable_geometry';p.prepare(config,geometry)
        artifact=joblib.load(self.model);values=self.global_features[:,:-1]
        imputer=SimpleImputer(strategy='median').fit(values)
        artifact.update(preprocessor=imputer,estimator=RandomForestClassifier(n_estimators=5,random_state=1,n_jobs=1).fit(imputer.transform(values),np.where(np.arange(self.n)>750,6,2)),feature_schema={'names':self.names[:-1],'count':len(self.names)-1})
        model=self.root/'matching.joblib';joblib.dump(artifact,model)
        before=p.digest(geometry/'plan.json');source_hash=p.digest(self.las)
        target=create_prediction_job(geometry,model,self.root/'reused_prediction')
        with patch.object(p,'run_native',side_effect=AssertionError('No feature recalculation allowed')):p.classify(target)
        self.assertEqual(p.read(target/'result/result.json')['valid_prediction_count'],self.n)
        self.assertEqual(p.digest(geometry/'plan.json'),before);self.assertEqual(p.digest(self.las),source_hash)
        self.assertFalse(p.read(target/'GEOMETRY_REUSE.json')['new_feature_calculation'])
        with self.assertRaisesRegex(ValueError,'read-only'):p.prepare(self.config,target)
        with self.assertRaises(FileExistsError):create_prediction_job(geometry,model,target)
        with self.assertRaisesRegex(ValueError,'match'):create_prediction_job(geometry,self.model,self.root/'wrong_schema')
    def test_feature_only_streaming_without_model_or_loaded_cloud(self):
        config=dict(self.config);config.pop('model');config['feature_keys']=self.names[:-1]
        job=self.root/'geometry_only';source_hash=p.digest(self.las)
        p.prepare(config,job);plan=p.read(job/'plan.json')
        self.assertTrue(plan['geometry_only']);self.assertNotIn('model',plan)
        seen=np.zeros(self.n,dtype='u1');assembled=np.empty((self.n,len(config['feature_keys'])),dtype='f4')
        for entry in p.read(job/'prepared.json')['blocks']:
            folder=job/'blocks'/entry['key'];ids=np.fromfile(folder/'point_ids.u64',dtype='<u8');mask=np.fromfile(folder/'core.u8',dtype='u1').astype(bool)
            values=np.fromfile(folder/'features.f32',dtype='<f4').reshape(len(ids),-1)
            assembled[ids[mask]]=values[mask];seen[ids[mask]]+=1
            self.assertTrue(np.isnan(values[~mask]).all())
            self.assertEqual(p.read(folder/'request.json')['query_indices_file'],'query_indices.u32')
        np.testing.assert_array_equal(seen,1);np.testing.assert_allclose(assembled,self.global_features[:,:-1],rtol=2e-5,atol=2e-5,equal_nan=True)
        before=(job/'prepared.json').read_bytes();p.prepare(config,job);self.assertEqual((job/'prepared.json').read_bytes(),before)
        self.assertEqual(p.digest(self.las),source_hash)
        from qal_ml.attribute_archive import publish
        archive=publish(job,self.root/'published_attributes',batch_rows=23)
        manifest=p.read(archive/'blocks.json');self.assertEqual(manifest['source_points'],self.n)
        source=laspy.read(self.las);raw_grid=np.column_stack((source.X,source.Y,source.Z)).astype('<i8')
        import hashlib,struct
        self.assertEqual(manifest['config']['coordinate_sha256'],hashlib.sha256(raw_grid.tobytes()).hexdigest())
        published=np.empty_like(assembled);published_seen=np.zeros(self.n,dtype='u1')
        for block in manifest['blocks']:
            path=Path(block['file']);data=path.read_bytes();self.assertEqual(data[:7],b'ALISF02');length=struct.unpack('<I',data[7:11])[0]
            rows,cols=struct.unpack('<II',data[11+length:19+length]);records=np.frombuffer(data[19+length:],dtype=[('id','<u4'),('values','<f4',(cols,))])
            self.assertEqual(len(records),rows);published[records['id']]=records['values'];published_seen[records['id']]+=1
        np.testing.assert_array_equal(published_seen,1);np.testing.assert_allclose(published,assembled,equal_nan=True)
        with self.assertRaises(FileExistsError):publish(job,archive)
        reader=os.environ.get('ALIS_TEST_PAGED_READER');display=os.environ.get('ALIS_TEST_PAGED_DISPLAY');io=os.environ.get('ALIS_TEST_LAS_PLUGIN')
        if reader:
            result=subprocess.run([reader,'--audit-real',str(archive)],capture_output=True,text=True,timeout=30);self.assertEqual(result.returncode,0,result.stderr)
        if display and io:
            result=subprocess.run([display,'--audit-real',str(self.las),str(archive),io],capture_output=True,text=True,timeout=30);self.assertEqual(result.returncode,0,result.stderr)
        with self.assertRaisesRegex(ValueError,'not a trained'):p.classify(job)
        for names in [[],['hag@0'],['planarity@0'],['planarity@1','planarity@1']]:
            with self.assertRaises(ValueError):p.plan(dict(config,feature_keys=names))
    def test_dense_neighbourhood_error_does_not_commit_features(self):
        folder=self.root/'dense';folder.mkdir();n=200001
        a=np.arange(n,dtype=np.float64)
        xyz=np.column_stack((a%101,(a//101)%101,a//10201))*.0001
        xyz.astype('<f8').tofile(folder/'xyz.f64')
        p.save(folder/'request.json',dict(directory=str(folder),point_count=n,origin=[0,0,0],features=['planarity@10'],cache_bytes=64*1024**2,memory_bytes=128*1024**2,threads=2))
        result=subprocess.run([NATIVE,str(folder/'request.json')],capture_output=True,text=True,timeout=60)
        self.assertNotEqual(result.returncode,0)
        self.assertIn('neighbourhood safety limit',result.stderr.lower())
        self.assertFalse((folder/'features.f32').exists())
    def test_dense_whole_support_counts_are_exact_without_quadratic_search(self):
        folder=self.root/'dense_counts';folder.mkdir();n=200001
        a=np.arange(n,dtype=np.float64);xyz=np.column_stack((a%101,(a//101)%101,a//10201))*.0001
        xyz.astype('<f8').tofile(folder/'xyz.f64')
        p.save(folder/'request.json',dict(directory=str(folder),point_count=n,origin=[0,0,0],features=['neighbor_count@10'],cache_bytes=64*1024**2,memory_bytes=128*1024**2,threads=2))
        result=subprocess.run([NATIVE,str(folder/'request.json')],capture_output=True,text=True,timeout=15)
        self.assertEqual(result.returncode,0,result.stderr)
        np.testing.assert_array_equal(np.fromfile(folder/'features.f32',dtype='<f4'),np.full(n,n-1,dtype='f4'))
    def assembled(self,job):
        entries=p.read(job/'prepared.json')['blocks'];out=np.empty_like(self.global_features);seen=np.zeros(self.n,dtype=int)
        for b in entries:
            folder=job/'blocks'/b['key'];ids=np.fromfile(folder/'point_ids.u64',dtype='<u8');mask=np.fromfile(folder/'core.u8',dtype='u1').astype(bool)
            values=np.fromfile(folder/'features.f32',dtype='<f4').reshape(len(ids),-1);out[ids[mask]]=values[mask];np.add.at(seen,ids[mask],1)
        np.testing.assert_array_equal(seen,1);return out
    def test_disk_seams_predict_attributes_and_resume(self):
        job=self.root/'disk';p.prepare(self.config,job)
        np.testing.assert_allclose(self.assembled(job),self.global_features,rtol=2e-5,atol=2e-5,equal_nan=True)
        p.classify(job);before=p.digest(job/'classified.las');p.prepare(self.config,job);p.classify(job);self.assertEqual(before,p.digest(job/'classified.las'))
        out=laspy.read(job/'classified.las');src=laspy.read(self.las)
        for name in src.point_format.dimension_names:
            if name!='classification':np.testing.assert_array_equal(np.asarray(out[name]),np.asarray(src[name]))
        artifact=joblib.load(self.model);expected=artifact['estimator'].predict(artifact['preprocessor'].transform(self.global_features))
        np.testing.assert_array_equal(out.classification,expected);np.testing.assert_array_equal(src.classification,7)
        self.assertIsNone(p.read(job/'result/result.json')['accuracy']);self.assertTrue((job/'result/REPORT.html').exists())
    def test_cc_snapshot_matches_disk_and_reuses_explicit_fields(self):
        snap=self.root/'snapshot';snap.mkdir();columns=self.names
        dtype=np.dtype([('xyz','<f8',(3,)),('attrs','<f4',(len(columns),))]);raw=np.empty(self.n,dtype=dtype);raw['xyz']=self.xyz;raw['attrs']=self.global_features;raw.tofile(snap/'points.bin')
        p.save(snap/'snapshot.json',dict(point_count=self.n,origin=self.xyz.min(axis=0).tolist(),columns=columns))
        config=dict(self.config,source=str(snap),reuse_features=True);job=self.root/'cc';p.prepare(config,job)
        np.testing.assert_array_equal(self.assembled(job),self.global_features);p.classify(job)
        self.assertFalse((job/'classified.las').exists());self.assertEqual(p.read(job/'result/result.json')['point_count'],self.n)
    @unittest.skipUnless(laspy.LazBackend.detect_available(), 'Install the laspy[lazrs] extra')
    def test_laz_input_matches_las(self):
        compressed=self.root/'source.laz';laspy.read(self.las).write(compressed)
        job=self.root/'laz';p.prepare(dict(self.config,source=str(compressed)),job)
        np.testing.assert_allclose(self.assembled(job),self.global_features,rtol=2e-5,atol=2e-5,equal_nan=True)
        p.classify(job)
        output=laspy.read(job/'classified.las');source=laspy.read(compressed)
        np.testing.assert_array_equal(output.X,source.X)
        np.testing.assert_array_equal(output.intensity,source.intensity)
        np.testing.assert_array_equal(source.classification,7)
    def test_cancel_resume_integrity_and_changed_model(self):
        job=self.root/'cancel';job.mkdir();(job/'CANCEL').touch()
        with self.assertRaises(InterruptedError):p.prepare(self.config,job)
        (job/'CANCEL').unlink();p.prepare(self.config,job)
        block=p.read(job/'prepared.json')['blocks'][0];path=job/'blocks'/block['key']/'core.u8'
        with path.open('r+b') as f:f.write(b'\x09')
        with self.assertRaisesRegex(ValueError,'integrity'):p.classify(job)
        with self.assertRaisesRegex(ValueError,'changed'):p.prepare(dict(self.config,block_m=5),job)
    def test_units_fields_hag_and_bad_budget_fail_closed(self):
        with self.assertRaisesRegex(ValueError,'metric'):p.plan(dict(self.config,metric_units=False))
        with self.assertRaises(ValueError):p.plan(dict(self.config,memory_gib=.1))
        a=joblib.load(self.model);a['feature_schema']={'names':['hag@0'],'count':1};joblib.dump(a,self.model)
        with self.assertRaisesRegex(ValueError,'HAG is missing'):p.plan(self.config)
        with self.assertRaisesRegex(ValueError,'terrain provenance'):p.plan(dict(self.config,allow_tiled_hag=True))

if __name__=='__main__':unittest.main()
