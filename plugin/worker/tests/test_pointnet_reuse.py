import sys,tempfile,unittest
from pathlib import Path
from unittest.mock import patch
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from qal_ml import preparation as p
from qal_ml.pointnet_reuse import create_training_context,create_prediction_job
from qal_ml.pointnet import INPUT_NAMES,coordinate_dataset
from qal_ml.dataset import load_dataset

class PointNetReuseTest(unittest.TestCase):
    def fixture(self,root):
        folder=root/'blocks/0_0';folder.mkdir(parents=True)
        xyz=np.array([[440000.,4100000.,600],[440000.2,4100000,600],
                      [440000.4,4100000,600],[440002,4100000,600]],dtype='<f8')
        xyz[:,:2].copy().tofile(folder/'xy.f64');xyz[:,2].copy().tofile(folder/'z.f64')
        np.arange(4,dtype='<u8').tofile(folder/'point_ids.u64')
        np.ones(4,dtype='u1').tofile(folder/'core.u8')
        np.arange(4,dtype='<f4').tofile(folder/'features.f32');p.save(folder/'manifest.json',{})
        p.save(root/'plan.json',dict(geometry_only=True,point_count=4,features=['planarity@0.5'],halo_m=.502))
        entry=dict(key='0_0',context_count=4,core_count=4,bounds=[440000,4100000,440003,4100001],checksums=p.block_checksums(folder))
        p.save(root/'prepared.json',dict(plan_sha256=p.digest(root/'plan.json'),point_count=4,blocks=[entry]))
        return xyz,folder

    def test_training_keeps_unlabelled_dense_context_and_exact_trusted_ids(self):
        with tempfile.TemporaryDirectory() as tmp:
            base=Path(tmp);root=base/'geometry';xyz,folder=self.fixture(root)
            manual=base/'manual';manual.mkdir()
            xyz[[0,2],:2].copy().tofile(manual/'xy.f64');xyz[[0,2],2].copy().tofile(manual/'z.f64')
            np.array([0,2],dtype='<u8').tofile(manual/'point_ids.u64')
            np.array([2,4],dtype='u1').tofile(manual/'labels.u8');np.ones(2,dtype='u1').tofile(manual/'trusted.u8')
            np.array([.1,.2],dtype='<f4').tofile(manual/'features.f32')
            p.save(manual/'manifest.json',dict(schema='qal-ml-dataset/1.0',point_count=2,feature_count=1,
                feature_names=['planarity@0.5'],target_domain='asprs_working',labels_trusted=True,
                metadata={'manual_reference_verified':True,'geometric_plan_sha256':p.digest(root/'plan.json')}))
            before=p.block_checksums(folder);target=base/'context'
            create_training_context(root,manual,target,radius_m=.5,chunk_size=2)
            data=load_dataset(target)
            np.testing.assert_array_equal(data.point_ids,[0,1,2])
            np.testing.assert_array_equal(data.trusted_mask,[1,0,1])
            np.testing.assert_array_equal(data.labels,[2,0,4])
            np.testing.assert_allclose(coordinate_dataset(data).features[:,0],[0,.2,.4],atol=1e-6)
            self.assertEqual(p.block_checksums(folder),before)
            self.assertEqual(data.metadata['unlabelled_context_rows'],1)
            del data

    def test_prediction_raw_xyz_and_insufficient_halo_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            base=Path(tmp);root=base/'geometry';xyz,folder=self.fixture(root)
            req=dict(classifier_id='pointnet',features=list(INPUT_NAMES),target_domain='asprs_working',
                     pointnet_radius=.5,model=str(base/'model'),model_sha256='test')
            before=p.block_checksums(folder)
            with patch.object(p,'requirements',return_value=req):
                target=create_prediction_job(root,base/'model',base/'prediction')
            data=load_dataset(target/'blocks/0_0')
            self.assertEqual(tuple(data.feature_names),INPUT_NAMES)
            self.assertFalse(data.labels_trusted)
            np.testing.assert_allclose(data.features[:,0],[0,.2,.4,2],atol=1e-6)
            self.assertEqual(p.block_checksums(folder),before)
            del data
            req['pointnet_radius']=1
            with patch.object(p,'requirements',return_value=req),self.assertRaisesRegex(ValueError,'halo'):
                create_prediction_job(root,base/'model',base/'bad')

if __name__=='__main__':unittest.main()
