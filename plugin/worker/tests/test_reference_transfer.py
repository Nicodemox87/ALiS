import json,sys,tempfile,unittest
from pathlib import Path
import numpy as np
from scipy.spatial import cKDTree
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from qal_ml import preparation as p
from qal_ml.reference_transfer import unique_matches,create_training_bundle
from qal_ml.dataset import load_dataset

class ReferenceTransferTest(unittest.TestCase):
    def test_only_unique_quantization_matches_not_nearest_extrapolation(self):
        tree=cKDTree([[0,0,0],[1,0,0],[1.0001,0,0]])
        valid,indices,distances=unique_matches(tree,[[.0001,0,0],[1,0,0],[2,0,0]],.001)
        np.testing.assert_array_equal(valid,[True,False,False])
        self.assertEqual(indices[0],0)

    def test_target_features_core_only_manual_labels_and_preservation(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)/'geometry';folder=root/'blocks/0_0';folder.mkdir(parents=True)
            xyz=np.array([[0,0,0],[1,0,0],[2,0,0],[3,0,0]],dtype='<f8')
            xyz[:,:2].copy().tofile(folder/'xy.f64');xyz[:,2].copy().tofile(folder/'z.f64')
            np.arange(4,dtype='<u8').tofile(folder/'point_ids.u64')
            np.array([1,0,1,1],dtype='u1').tofile(folder/'core.u8')
            np.array([[10],[20],[30],[40]],dtype='<f4').tofile(folder/'features.f32')
            p.save(folder/'manifest.json',{})
            second=root/'blocks/0_1';second.mkdir()
            xyz[1:2,:2].copy().tofile(second/'xy.f64');xyz[1:2,2].copy().tofile(second/'z.f64')
            np.array([1],dtype='<u8').tofile(second/'point_ids.u64');np.array([1],dtype='u1').tofile(second/'core.u8')
            np.array([[20]],dtype='<f4').tofile(second/'features.f32');p.save(second/'manifest.json',{})
            p.save(root/'plan.json',{'geometry_only':True,'point_count':4,'features':['planarity@0.5']})
            entry={'key':'0_0','core_count':3,'context_count':4,'checksums':p.block_checksums(folder)}
            other={'key':'0_1','core_count':1,'context_count':1,'checksums':p.block_checksums(second)}
            p.save(root/'prepared.json',{'point_count':4,'plan_sha256':p.digest(root/'plan.json'),'blocks':[entry,other]})
            before=p.block_checksums(folder);target=Path(tmp)/'training'
            create_training_bundle(root,xyz,np.array([2,4,6,7],dtype='u1'),target,tolerance_m=.001,reference_provenance={'manual_reference_verified':True},chunk_size=2)
            result=load_dataset(target)
            np.testing.assert_array_equal(result.features[:,0],[10,30,40,20])
            np.testing.assert_array_equal(result.labels,[2,6,7,4]);np.testing.assert_array_equal(result.point_ids,[0,2,3,1])
            self.assertTrue(result.labels_trusted)
            self.assertFalse(result.metadata['new_predictions'])
            self.assertEqual(p.block_checksums(folder),before)
            with self.assertRaises(FileExistsError):create_training_bundle(root,xyz,np.array([2,4,6,7],dtype='u1'),target,tolerance_m=.001,reference_provenance={'manual_reference_verified':True})
            del result

if __name__=='__main__':unittest.main()
