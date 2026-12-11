"""Read-only dashboard regressions; no real calculation or UI action."""
import importlib.util,json,tempfile,unittest,threading,urllib.request,urllib.error
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer
from pathlib import Path
MODULE=Path(__file__).resolve().parents[1]/'qal_ml/monitor_dashboard.py'
spec=importlib.util.spec_from_file_location('dashboard',MODULE)
d=importlib.util.module_from_spec(spec);spec.loader.exec_module(d)

class DashboardTest(unittest.TestCase):
    def test_quadrants_match_native_order(self):
        self.assertEqual(d.tile_bounds([0,0,100,100],'a'),[0,0,50,50])
        self.assertEqual(d.tile_bounds([0,0,100,100],'d'),[50,50,100,100])
        self.assertEqual(d.tile_bounds([0,0,100,100],'da'),[50,50,75,75])

    def test_only_committed_points_complete_parent(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp);index=root/'prepare/index';index.mkdir(parents=True)
            (index/'complete.json').write_text(json.dumps({'tiles':[{'key':'0_0','bounds':[0,0,100,100],'count':20}]}))
            blocks=root/'prepare/blocks';(blocks/'0_0a').mkdir(parents=True);(blocks/'0_0b').mkdir()
            (blocks/'0_0a/ready.json').write_text(json.dumps({'key':'0_0a','bounds':[0,0,50,50],'core_count':10}))
            collector=d.DashboardCollector(root,lambda:{})
            result=collector.block_snapshot({'active':True,'stage':'block feature progress','message':'global','current_block':'0_0b'})
            self.assertEqual(result['completed_points'],10)
            self.assertEqual(result['completed_parents'],0)
            self.assertEqual(result['parents'][0]['status'],'processing')
            collector.blocks_at=0
            result=collector.block_snapshot({'active':False,'stage':'failed','message':'0_0b'})
            self.assertEqual(result['parents'][0]['status'],'failed')
            (root/'prepare/prepared.json').write_text(json.dumps({'blocks':[{'key':'0_0','bounds':[0,0,100,100],'core_count':20}]}))
            collector.blocks_at=0
            result=collector.block_snapshot({'active':False,'stage':'completed'})
            self.assertEqual(result['completed_points'],20)
            self.assertEqual(result['completed_parents'],1)
            self.assertEqual(len(result['leaves']),1)

    def test_rejects_external_backend_and_asset_paths(self):
        with self.assertRaises(ValueError):d.make_dashboard_server('.', 'https://example.com/#'+'a'*32)
        with self.assertRaises(ValueError):d.asset('../background.py')
        for name in ('index.html','monitor.css','monitor.js'):
            self.assertTrue(d.asset(name)[0])

    def test_proxy_authorization_and_backend_offline(self):
        with tempfile.TemporaryDirectory() as tmp:
            calls=[]
            class FakeBackend(BaseHTTPRequestHandler):
                def log_message(self,*args):pass
                def do_GET(self):
                    raw=json.dumps({'job_root':tmp,'active':False}).encode();self.send_response(200);self.end_headers();self.wfile.write(raw)
                def do_POST(self):
                    calls.append((self.path,self.headers.get('X-ALiS-Token')))
                    raw=b'{"message":"Fake backend only"}';self.send_response(200);self.end_headers();self.wfile.write(raw)
            backend=ThreadingHTTPServer(('127.0.0.1',0),FakeBackend)
            threading.Thread(target=backend.serve_forever,daemon=True).start()
            backend_token='b'*32
            proxy=d.make_dashboard_server(tmp,f'http://127.0.0.1:{backend.server_port}/#{backend_token}')
            threading.Thread(target=proxy.serve_forever,daemon=True).start()
            base,token=proxy.dashboard_url.split('/#');base+='/'
            try:
                for headers in ({},{'X-ALiS-Token':token,'Origin':'https://example.com'}):
                    with self.assertRaises(urllib.error.HTTPError) as caught:urllib.request.urlopen(urllib.request.Request(base+'resume',data=b'',headers=headers))
                    self.assertEqual(caught.exception.code,403)
                self.assertEqual(calls,[])
                with urllib.request.urlopen(urllib.request.Request(base+'resume',data=b'',headers={'X-ALiS-Token':token,'Origin':base.rstrip('/')})) as response:
                    self.assertEqual(json.load(response)['message'],'Fake backend only')
                self.assertEqual(calls,[('/resume',backend_token)])
                backend.shutdown();backend.server_close()
                with self.assertRaises(urllib.error.HTTPError) as caught:urllib.request.urlopen(base+'status')
                self.assertEqual(caught.exception.code,503)
            finally:
                proxy.shutdown();proxy.server_close();backend.shutdown();backend.server_close()

if __name__=='__main__':unittest.main()
