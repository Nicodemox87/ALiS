"""CPU/GPU dispatch failure and transaction tests; no GPU required."""
import json,sys,tempfile,time,unittest
from pathlib import Path
from unittest.mock import patch
import numpy as np
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from qal_ml.geometry_device import GeometryDeviceExecutor
from qal_ml.geometry_cuda import schema

class DeviceTest(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.root=Path(self.temp.name);self.folder=self.root/'block';self.folder.mkdir()
        self.request=dict(point_count=10000,features=['neighbor_count@1','planarity@1'],origin=[0,0,0],memory_bytes=1024**3)
        (self.folder/'xyz.f64').write_bytes(b'')
        self.write_request();self.calls=0
    def write_request(self):(self.folder/'request.json').write_text(json.dumps(self.request))
    def tearDown(self):self.temp.cleanup()
    def native(self,p,folder,job):
        self.calls+=1
        values=np.full((10000,2),np.nan,dtype='<f4');values[:,0]=7;values[:,1]=.5
        if (Path(folder)/'query_indices.u32').exists():
            rows=np.fromfile(Path(folder)/'query_indices.u32',dtype='<u4');mask=np.ones(10000,dtype=bool);mask[rows]=False;values[mask]=np.nan
        values.tofile(Path(folder)/'features.f32');(Path(folder)/'native.log').write_text('READY')
    def fake_gpu(self,seconds=1.,bad=None,flags=()):
        class Fake:
            initialization_seconds=0.
            closed=False
            def __init__(self,*args):pass
            def close(self):self.closed=True
            def compute(inner,request,folder,tick=None):
                if tick:tick()
                path=Path(folder)/'uncommitted.f32'
                values=np.full((10000,2),.5,dtype='<f4');values[:,0]=7
                if bad is not None:values[5000,1]=bad
                values.tofile(path)
                return path,np.array(flags,dtype='u4'),dict(wall_seconds=seconds)
        return Fake
    def run_with(self,fake,requested='auto'):
        with patch('qal_ml.geometry_device.CudaGeometry',fake):
            executor=GeometryDeviceExecutor(self.native,self.root,requested,remaining_blocks=1)
            report=executor.run({},self.folder);executor.close()
        return report
    def test_cpu_winner_reuses_full_pilot(self):
        report=self.run_with(self.fake_gpu());self.assertEqual(report['selected'],'cpu');self.assertEqual(self.calls,1)
        self.assertEqual(report['calibration']['reference_queries'],10000)
        self.assertFalse((self.folder/'uncommitted.f32').exists())
    def test_cuda_output_committed_only_after_whole_core_parity(self):
        report=self.run_with(self.fake_gpu(seconds=0.),requested='cuda');self.assertEqual(report['selected'],'cuda');self.assertEqual(self.calls,1)
        self.assertFalse((self.folder/'uncommitted.f32').exists())
        self.assertEqual(np.fromfile(self.folder/'features.f32',dtype='<f4').size,20000)
    def test_nan_inf_and_wrong_values_retain_cpu(self):
        for bad in [float('nan'),float('inf'),.8]:
            self.calls=0;report=self.run_with(self.fake_gpu(bad=bad));self.assertEqual(report['selected'],'cpu');self.assertEqual(self.calls,1)
            self.assertIn('parity',report['reason']);self.assertEqual(np.fromfile(self.folder/'features.f32',dtype='<f4')[10001],.5)
    def test_missing_runtime_and_oom_fallback(self):
        for error in [ImportError('no cupy'),MemoryError('VRAM full')]:
            self.calls=0
            with patch('qal_ml.geometry_device.CudaGeometry',side_effect=error):
                executor=GeometryDeviceExecutor(self.native,self.root)
                self.assertEqual(executor.run({},self.folder)['selected'],'cpu');self.assertEqual(self.calls,1)
                executor.run({},self.folder);self.assertEqual(self.calls,2)
    def test_optional_fields_and_small_cores_do_not_initialize_cuda(self):
        for keys,n in [(['eigenentropy@1'],10000),(['planarity@1'],100)]:
            self.request['features']=keys;self.request['point_count']=n;self.write_request()
            with patch('qal_ml.geometry_device.CudaGeometry',side_effect=AssertionError('must not initialize')):
                report=GeometryDeviceExecutor(self.native,self.root).run({},self.folder);self.assertEqual(report['selected'],'cpu')
    def test_cancellation_does_not_start_fallback(self):
        def canceled():raise InterruptedError('Canceled')
        with patch('qal_ml.geometry_device.CudaGeometry',self.fake_gpu()):
            executor=GeometryDeviceExecutor(self.native,self.root,tick=canceled)
            with self.assertRaises(InterruptedError):executor.run({},self.folder)
            self.assertEqual(self.calls,1)
    def test_schema_rejects_bad_radius_duplicate_and_unsupported(self):
        for keys in [[],['planarity@nan'],['planarity@0'],['planarity@1','planarity@1'],['x@1']]:
            with self.assertRaises(ValueError):schema(keys)

if __name__=='__main__':unittest.main()
