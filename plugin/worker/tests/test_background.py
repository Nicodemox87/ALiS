"""Autonomous handoff regressions: no loaded CC, all IDs, safe stop/reuse."""
import hashlib,json,os,sys,tempfile,unittest,threading,time,urllib.request,urllib.error
from pathlib import Path
from unittest.mock import patch
import numpy as np
import laspy
sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from qal_ml import preparation as p
from qal_ml.background import BackgroundJob,make_preview,process_alive,make_server,acquire_lock,PAGE

class BackgroundTest(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory();self.root=Path(self.tmp.name)
        self.xyz=np.array([[440000+x*.1,4130000+y*.1,580+.01*x] for x in range(10) for y in range(10)],dtype='<f8')
        n=len(self.xyz);self.rows=np.empty(n,dtype=[('xyz','<f8',(3,)),('attrs','<f4',(2,))]);self.rows['xyz']=self.xyz;self.rows['attrs'][:,0]=2;self.rows['attrs'][:,1]=np.arange(n)
        self.rows.tofile(self.root/'export_snapshot.bin')
        p.save(self.root/'export_snapshot.json',dict(schema='alis-disk-feature-snapshot/1',point_count=n,mins=self.xyz.min(axis=0).tolist(),maxs=self.xyz.max(axis=0).tolist(),coordinate_sha256=hashlib.sha256(self.xyz.tobytes()).hexdigest(),columns=[dict(name='Classification',kind='sf'),dict(name='qAL_HAG',kind='sf')]))
        (self.root/'saved.bin').write_bytes(b'CCB2test')
        (self.root/'native.exe').write_bytes(b'test-only')
    def job(self,**extra):
        config=dict(project=str(self.root/'saved.bin'),snapshot=str(self.root),source_points=100,cc_pid=0,job_label='TEST 100 points',cloudcompare='not-used',
                    preparation=dict(source=str(self.root),native=str(self.root/'native.exe'),metric_units=True,feature_keys=['planarity@0.25'],memory_gib=.6,threads=2,block_m=1,compute_device='cpu'))
        config.update(extra);p.save(self.root/'background.json',config);return BackgroundJob(self.root/'background.json')
    def wait(self,condition):
        deadline=time.monotonic()+5
        while not condition():
            if time.monotonic()>deadline:self.fail('Timed out waiting for real lifecycle transition')
            time.sleep(.01)
    def tearDown(self):self.tmp.cleanup()
    def test_export_snapshot_adapter(self):
        s=p.Source(self.root,[],False);rows=list(s.batches());self.assertEqual(s.n,100);np.testing.assert_array_equal(rows[0][1],self.xyz)
    def test_native_global_progress_keeps_actual_active_tile(self):
        job=self.job()
        job.event('prepare',0,100,'Block 0_0ab: 10 core + 5 halo points')
        job.event('block feature progress',50,100,'global')
        self.assertEqual(job.snapshot()['current_block'],'0_0ab')
        job.event('ready',100,100,'Saved')
        self.assertIsNone(job.snapshot()['current_block'])
    def test_snapshot_reuses_hag_and_original_scalar_aliases(self):
        source=p.Source(self.root,['hag@0','sf:Classification'],False)
        _,_,attrs=next(source.batches())
        np.testing.assert_array_equal(attrs['hag@0'],self.rows['attrs'][:,1])
        np.testing.assert_array_equal(attrs['sf:Classification'],self.rows['attrs'][:,0])
    def test_snapshot_pages_do_not_map_the_full_cloud(self):
        source=p.Source(self.root,['hag@0'],False)
        with patch.object(p,'CHUNK',17),patch.object(np,'memmap',side_effect=AssertionError('whole-cloud mapping forbidden')):
            batches=list(source.batches())
        self.assertEqual(len(batches),6);self.assertEqual([x[0] for x in batches],[0,17,34,51,68,85])
        np.testing.assert_array_equal(np.concatenate([x[1] for x in batches]),self.xyz)
        np.testing.assert_array_equal(np.concatenate([x[2]['hag@0'] for x in batches]),self.rows['attrs'][:,1])
    def test_packed_spatial_cells_match_exact_lexicographic_grid(self):
        cells=np.random.default_rng(42).integers(-1000000,1000001,size=(10000,2),dtype=np.int64)
        cells=np.concatenate((cells,cells[:100],np.array([[-1000000,-1000000],[1000000,1000000],[0,-1],[-1,0]],dtype=np.int64)))
        np.testing.assert_array_equal(p.unique_spatial_cells(cells),np.unique(cells,axis=0))
        self.assertEqual(p.unique_spatial_cells(np.empty((0,2),dtype=np.int64)).shape,(0,2))
        with self.assertRaisesRegex(ValueError,'range'):p.unique_spatial_cells(np.array([[1000001,0]],dtype=np.int64))
    def test_atomic_status_write_retries_windows_sharing_and_preserves_previous(self):
        target=self.root/'status_test.json';p.save(target,{'value':1});replace=os.replace;calls=[]
        def temporary_sharing(source,destination):
            calls.append(1)
            if len(calls)<4:raise PermissionError('temporary Windows reader')
            replace(source,destination)
        with patch.object(p.os,'replace',side_effect=temporary_sharing),patch.object(p.time,'sleep'):
            p.save(target,{'value':2})
        self.assertEqual(p.read(target),{'value':2});self.assertEqual(len(calls),4)
        with patch.object(p.os,'replace',side_effect=PermissionError('persistent')),patch.object(p.time,'sleep'):
            with self.assertRaises(PermissionError):p.save(target,{'value':3})
        self.assertEqual(p.read(target),{'value':2});self.assertFalse(list(self.root.glob('.status_test.json.*.tmp')))
    def test_monitor_restart_keeps_per_attempt_error_reports(self):
        original={'error':'preserve old failure'};p.save(self.root/'background_error_attempt_004.json',original)
        job=self.job();self.assertEqual(job.state['attempt'],4)
        self.assertEqual(p.read(self.root/'background_error_attempt_004.json'),original)
    def test_hash_progress_is_exact_and_cancelable_before_full_read(self):
        path=self.root/'export_snapshot.bin';events=[]
        with patch.object(p,'emit',side_effect=lambda *event:events.append(event)):
            actual=p.digest(path,progress=True)
        self.assertEqual(actual,hashlib.sha256(path.read_bytes()).hexdigest())
        self.assertEqual(events[0][1],0);self.assertEqual(events[-1][1:3],(path.stat().st_size,path.stat().st_size))
        with patch.object(p,'emit',side_effect=InterruptedError('stopped during verification')):
            with self.assertRaisesRegex(InterruptedError,'verification'):p.digest(path,progress=True)
        self.assertTrue(path.is_file())
    def test_process_check_does_not_require_psutil_or_terminate(self):
        self.assertTrue(process_alive(os.getpid()));self.assertFalse(process_alive(0))
    def test_truncated_snapshot_rejected(self):
        (self.root/'export_snapshot.bin').write_bytes(b'bad')
        with self.assertRaisesRegex(ValueError,'Incomplete'):p.Source(self.root,[],False)
    def test_preflight_failure_has_no_processing_or_success_controls(self):
        job=self.job();(self.root/'export_snapshot.bin').write_bytes(b'bad');job.start();job.thread.join(5)
        self.assertEqual(job.state['stage'],'failed');self.assertFalse(job.state['execution_started']);self.assertFalse(job.snapshot()['active'])
        self.assertIn('incompleta',job.state['error']);self.assertTrue(job.snapshot()['actions']['resume']);self.assertFalse(job.snapshot()['actions']['stop'])
        self.assertIn('Traceback',p.read(self.root/'background_error.json')['traceback'])
    def test_waiting_can_stop_without_starting_compute(self):
        job=self.job(cc_pid=os.getpid());job.start();self.wait(lambda:job.state['stage']=='waiting_for_cloudcompare_exit')
        self.assertFalse(job.snapshot()['active']);self.assertFalse(job.state['execution_started'])
        with self.assertRaisesRegex(ValueError,'già attivo'):job.action('resume')
        job.action('stop');job.thread.join(5);self.assertEqual(job.state['stage'],'canceled');self.assertFalse((self.root/'prepare'/'plan.json').exists())
    def test_launch_requires_native_gui_authorization(self):
        job=self.job(launch_id='test-launch');job.start();self.wait(lambda:job.state['stage']=='waiting_for_authorization')
        self.assertFalse(job.state['execution_started']);job.action('stop');job.thread.join(5)
        self.assertEqual(job.state['stage'],'canceled')
    def test_failed_attempt_restarts_once_and_clears_stale_error(self):
        job=self.job()
        with patch.object(p,'prepare',side_effect=RuntimeError('worker exit 7: test error')):
            job.start();job.thread.join(5)
        self.assertEqual(job.state['stage'],'failed');self.assertIn('exit 7',job.state['error'])
        calls=[]
        def computing(config,path):
            calls.append(1);p.emit('prepare',0,100,'real test started')
            while not job.stop_requested.wait(.01):pass
            raise InterruptedError('test stop')
        with patch.object(p,'prepare',side_effect=computing):
            job.action('resume');self.wait(lambda:job.state['execution_started'])
            self.assertNotIn('error',job.state);self.assertTrue(job.snapshot()['active'])
            with self.assertRaisesRegex(ValueError,'già attivo'):job.action('resume')
            job.action('stop');job.thread.join(5)
        self.assertEqual(len(calls),1);self.assertEqual(job.state['attempt'],2);self.assertEqual(job.state['stage'],'canceled')
    def test_http_status_errors_and_command_authorization(self):
        job=self.job();server=make_server(job);thread=threading.Thread(target=server.serve_forever,daemon=True);thread.start();base='http://127.0.0.1:'+str(server.server_port)
        try:
            status=json.load(urllib.request.urlopen(base+'/status'));self.assertEqual(status['job_label'],'TEST 100 points');self.assertFalse(status['active'])
            for headers,code in [({},403),({'X-ALiS-Token':job.token},409),({'X-ALiS-Token':job.token,'Origin':'http://evil.test'},403)]:
                req=urllib.request.Request(base+'/resume',method='POST',headers=headers)
                with self.assertRaises(urllib.error.HTTPError) as error:urllib.request.urlopen(req)
                self.assertEqual(error.exception.code,code)
            self.assertIn('not_started',urllib.request.urlopen(base+'/diagnostics').read().decode())
        finally:server.shutdown();server.server_close();thread.join(2)
    def test_stale_lock_explicit_recovery_never_replaces_live_lock(self):
        lock=self.root/'background.lock';lock.write_text(str(os.getpid()),encoding='ascii')
        with self.assertRaisesRegex(RuntimeError,'già un monitor'):acquire_lock(lock,True)
        lock.write_text('0',encoding='ascii')
        with self.assertRaisesRegex(RuntimeError,'--resume'):acquire_lock(lock)
        fd=acquire_lock(lock,True);os.close(fd);self.assertTrue(list(self.root.glob('background.lock.stale.*')))
    def test_page_does_not_hide_disconnect_or_enable_unavailable_buttons(self):
        self.assertIn('MONITOR DISCONNESSO',PAGE);self.assertIn('s.actions[id]',PAGE);self.assertIn('id="error"',PAGE)
        self.assertNotIn('catch(()=>{})',PAGE);self.assertIn('feature_keys',PAGE)
    def test_preview_is_capped_and_marked_not_full_source(self):
        h=laspy.LasHeader(point_format=3,version='1.2');h.offsets=[440000,4130000,580];h.scales=[.001]*3
        data=laspy.LasData(h);data.x,self.y,data.z=self.xyz[:,0],self.xyz[:,1],self.xyz[:,2];data.y=self.y;data.classification=np.full(100,2,dtype='u1');data.red=np.arange(100,dtype='u2')
        full=self.root/'full.las';preview=self.root/'preview.las';data.write(full)
        count=make_preview(full,preview,cap=13);self.assertLessEqual(count,13);self.assertTrue(p.read(preview.with_suffix('.preview.json'))['display_only']);np.testing.assert_array_equal(laspy.read(preview).red,data.red[::8])
    @unittest.skipUnless(os.environ.get('ALIS_TEST_BLOCK_WORKER'),'native worker required')
    def test_real_http_stop_resume_then_native_completion(self):
        job=self.job(cc_pid=os.getpid());job.config['preparation']['native']=os.environ['ALIS_TEST_BLOCK_WORKER']
        server=make_server(job);server_thread=threading.Thread(target=server.serve_forever,daemon=True);server_thread.start();base='http://127.0.0.1:'+str(server.server_port)
        def action(name):
            req=urllib.request.Request(base+'/'+name,method='POST',headers={'X-ALiS-Token':job.token})
            return json.load(urllib.request.urlopen(req))
        observed=[];original=job.worker_event
        def observer(pid,exit_code=None):observed.append((pid,exit_code));original(pid,exit_code)
        job.worker_event=observer
        try:
            job.start();self.wait(lambda:job.state['stage']=='waiting_for_cloudcompare_exit')
            action('stop');job.thread.join(5);self.assertEqual(job.state['stage'],'canceled')
            with patch('qal_ml.background.process_alive',return_value=False):
                action('resume');job.thread.join(30)
            status=json.load(urllib.request.urlopen(base+'/status'))
            self.assertEqual(status['stage'],'completed',status);self.assertEqual(status['done'],100)
            self.assertFalse(status['active']);self.assertFalse(status['actions']['resume']);self.assertFalse(status['actions']['stop']);self.assertTrue(status['actions']['preview'])
            self.assertTrue(any(pid>0 and exit_code is None for pid,exit_code in observed));self.assertTrue(any(exit_code==0 for pid,exit_code in observed))
            self.assertEqual(len(laspy.read(status['outputs']['full_las']).points),100)
        finally:
            if job.thread and job.thread.is_alive():job.action('stop');job.thread.join(10)
            server.shutdown();server.server_close();server_thread.join(2)
    @unittest.skipUnless(os.environ.get('ALIS_TEST_BLOCK_WORKER'),'native worker required')
    def test_full_detached_feature_export_without_cc(self):
        config=dict(project=str(self.root/'saved.bin'),snapshot=str(self.root),cc_pid=0,cloudcompare='not-used',preparation=dict(source=str(self.root),native=os.environ['ALIS_TEST_BLOCK_WORKER'],metric_units=True,feature_keys=['planarity@0.25','z_range@0.25'],memory_gib=.6,threads=2,block_m=1,compute_device='cpu'))
        p.save(self.root/'background.json',config)
        old_emit=p.emit
        try:
            job=BackgroundJob(self.root/'background.json');job.run();self.assertEqual(job.state['stage'],'completed',job.state)
            output=laspy.read(job.state['outputs']['full_las']);self.assertEqual(len(output.points),100);self.assertTrue(p.read(self.root/'attributes'/'ATTRIBUTE_ARCHIVE_AUDIT.json')['passed']);self.assertEqual(job.state['done'],100)
            hashes={x.name:p.digest(x) for x in (self.root/'prepare'/'blocks').glob('*/features.f32')}
            job.run();self.assertEqual(job.state['stage'],'completed',job.state);self.assertEqual(hashes,{x.name:p.digest(x) for x in (self.root/'prepare'/'blocks').glob('*/features.f32')})
        finally:p.emit=old_emit

if __name__=='__main__':unittest.main()
