"""Read-only live dashboard and authenticated proxy for an existing ALiS job.

Starting this viewer never creates/resumes a calculation. No third-party assets,
dependencies, file-serving endpoints or arbitrary commands are exposed.
"""
from __future__ import annotations
import argparse,ctypes,csv,hmac,json,os,re,secrets,shutil,subprocess,threading,time,urllib.request,urllib.error,urllib.parse,webbrowser
from pathlib import Path
from http.server import BaseHTTPRequestHandler,ThreadingHTTPServer

ASSETS=Path(__file__).with_name('monitor_assets')
ACTIONS={'stop','resume','preview','project'}
BLOCK=re.compile(r'^(-?\d+_-?\d+)([abcd]*)$')

def read_json(path,limit=64*1024**2):
    path=Path(path)
    if path.stat().st_size>limit:raise ValueError('Metadata exceeds dashboard allowance')
    return json.loads(path.read_text(encoding='utf-8-sig'))

def tile_bounds(bounds,suffix):
    x0,y0,x1,y1=map(float,bounds)
    for quadrant in suffix:
        xm=(x0+x1)/2;ym=(y0+y1)/2
        if quadrant=='a':x1,y1=xm,ym
        elif quadrant=='b':x0,y1=xm,ym
        elif quadrant=='c':x1,y0=xm,ym
        elif quadrant=='d':x0,y0=xm,ym
    return [x0,y0,x1,y1]

class ResourceSampler:
    def __init__(self):self.previous={};self.gpu_at=0.;self.gpu_cache={'available':False,'reason':'Rilevamento in corso'}
    def process(self,pid,now):
        if not pid:return None
        pid=int(pid)
        if os.name!='nt':return {'pid':pid,'available':False,'reason':'Contatori processo non disponibili su questa piattaforma'}
        from ctypes import wintypes as w
        kernel=ctypes.WinDLL('kernel32',use_last_error=True);psapi=ctypes.WinDLL('psapi',use_last_error=True)
        kernel.OpenProcess.argtypes=[w.DWORD,w.BOOL,w.DWORD];kernel.OpenProcess.restype=w.HANDLE
        kernel.CloseHandle.argtypes=[w.HANDLE]
        class Memory(ctypes.Structure):
            _fields_=[('cb',w.DWORD),('faults',w.DWORD)]+[(k,ctypes.c_size_t) for k in ('peak_ws','ws','peak_paged','paged','peak_nonpaged','nonpaged','pagefile','peak_pagefile','private')]
        class IO(ctypes.Structure):_fields_=[(k,ctypes.c_ulonglong) for k in ('read_ops','write_ops','other_ops','read','write','other')]
        handle=kernel.OpenProcess(0x1000|0x10,False,pid)
        if not handle:return {'pid':pid,'available':False,'reason':'Processo terminato o contatori non accessibili'}
        try:
            mem=Memory();mem.cb=ctypes.sizeof(mem);io=IO();created=w.FILETIME();exited=w.FILETIME();kt=w.FILETIME();ut=w.FILETIME()
            psapi.GetProcessMemoryInfo.argtypes=[w.HANDLE,ctypes.POINTER(Memory),w.DWORD]
            kernel.GetProcessTimes.argtypes=[w.HANDLE]+[ctypes.POINTER(w.FILETIME)]*4
            kernel.GetProcessIoCounters.argtypes=[w.HANDLE,ctypes.POINTER(IO)]
            if not psapi.GetProcessMemoryInfo(handle,ctypes.byref(mem),mem.cb):return {'pid':pid,'available':False,'reason':'RAM processo non leggibile'}
            cpu=None
            if kernel.GetProcessTimes(handle,ctypes.byref(created),ctypes.byref(exited),ctypes.byref(kt),ctypes.byref(ut)):
                cpu=((kt.dwHighDateTime<<32)+kt.dwLowDateTime+(ut.dwHighDateTime<<32)+ut.dwLowDateTime)/1e7
            io_ok=kernel.GetProcessIoCounters(handle,ctypes.byref(io));prior=self.previous.get(pid);rate_cpu=rate_read=rate_write=None
            if prior and now>prior[0] and created.dwLowDateTime==prior[4]:
                elapsed=now-prior[0]
                if cpu is not None and prior[1] is not None:rate_cpu=max(0.,100*(cpu-prior[1])/elapsed/max(1,os.cpu_count() or 1))
                if io_ok:rate_read=max(0.,(io.read-prior[2])/elapsed);rate_write=max(0.,(io.write-prior[3])/elapsed)
            self.previous[pid]=(now,cpu,io.read,io.write,created.dwLowDateTime)
            return dict(pid=pid,available=True,rss_bytes=mem.ws,private_bytes=mem.private,cpu_percent_pc=rate_cpu,read_bytes_s=rate_read,write_bytes_s=rate_write)
        finally:kernel.CloseHandle(handle)
    def system(self,now):
        result={'cpu_percent':None,'ram_total_bytes':None,'ram_available_bytes':None,'logical_cpus':os.cpu_count()}
        if os.name!='nt':return result
        from ctypes import wintypes as w
        kernel=ctypes.WinDLL('kernel32',use_last_error=True)
        class Memory(ctypes.Structure):_fields_=[('length',w.DWORD),('load',w.DWORD)]+[(k,ctypes.c_ulonglong) for k in ('total','available','page_total','page_available','virtual_total','virtual_available','extended')]
        memory=Memory();memory.length=ctypes.sizeof(memory)
        if kernel.GlobalMemoryStatusEx(ctypes.byref(memory)):result.update(ram_total_bytes=memory.total,ram_available_bytes=memory.available)
        idle=w.FILETIME();kt=w.FILETIME();ut=w.FILETIME()
        if kernel.GetSystemTimes(ctypes.byref(idle),ctypes.byref(kt),ctypes.byref(ut)):
            integer=lambda x:(x.dwHighDateTime<<32)+x.dwLowDateTime
            values=(integer(idle),integer(kt)+integer(ut));prior=self.previous.get('system')
            if prior and values[1]>prior[1]:result['cpu_percent']=max(0.,min(100.,100*(1-(values[0]-prior[0])/(values[1]-prior[1]))))
            self.previous['system']=values
        return result
    def gpu(self,now):
        if now-self.gpu_at<10:return self.gpu_cache
        self.gpu_at=now
        try:
            command=['nvidia-smi','--query-gpu=name,utilization.gpu,memory.used,memory.total','--format=csv,noheader,nounits']
            run=subprocess.run(command,capture_output=True,text=True,timeout=2,check=True,creationflags=subprocess.CREATE_NO_WINDOW if os.name=='nt' else 0)
            rows=list(csv.reader(run.stdout.strip().splitlines()));devices=[]
            for row in rows:
                if len(row)!=4:continue
                devices.append(dict(name=row[0].strip(),utilization_percent=float(row[1]),used_bytes=int(float(row[2])*1024**2),total_bytes=int(float(row[3])*1024**2)))
            self.gpu_cache={'available':bool(devices),'devices':devices,'scope':'Intero PC: include altri programmi e visualizzazione, non solo ALiS'}
        except (OSError,ValueError,subprocess.SubprocessError):self.gpu_cache={'available':False,'reason':'Telemetria NVIDIA non disponibile; nessun valore stimato'}
        return self.gpu_cache
    def sample(self,pids,root):
        now=time.monotonic();processes=[self.process(pid,now) for pid in dict.fromkeys(pids) if pid];valid=[x for x in processes if x and x.get('available')]
        total=lambda key:sum(x[key] for x in valid if x.get(key) is not None) if any(x.get(key) is not None for x in valid) else None
        disk=shutil.disk_usage(root)
        return dict(sampled_at=time.strftime('%Y-%m-%d %H:%M:%S %z'),system=self.system(now),gpu=self.gpu(now),processes=processes,
                    job=dict(rss_bytes=total('rss_bytes'),private_bytes=total('private_bytes'),cpu_percent_pc=total('cpu_percent_pc'),read_bytes_s=total('read_bytes_s'),write_bytes_s=total('write_bytes_s')),
                    disk=dict(path=str(Path(root).anchor),free_bytes=disk.free,total_bytes=disk.total),scope='Valori correnti; monitor backend e worker effettivi. Non rappresentano il picco storico.')

class DashboardCollector:
    def __init__(self,root,status_provider,backend_pid=None):
        self.root=Path(root).resolve();self.status_provider=status_provider;self.backend_pid=backend_pid;self.lock=threading.RLock();self.resources=ResourceSampler();self.cache_at=0.;self.cache=None;self.blocks_at=0.;self.blocks=None
    def block_snapshot(self,status):
        now=time.monotonic()
        if self.blocks is None or now-self.blocks_at>=5:
            parents=[];leaves=[];job=self.root/'prepare';authoritative=False
            try:parents=read_json(job/'index/complete.json')['tiles']
            except (OSError,ValueError,KeyError):pass
            try:
                prepared=read_json(job/'prepared.json');entries=prepared['blocks'];authoritative=True
            except (OSError,ValueError,KeyError):
                entries=[]
                for ready in (job/'blocks').glob('*/ready.json'):
                    try:entries.append(read_json(ready))
                    except (OSError,ValueError):pass
            committed={entry.get('key') for entry in entries}
            for entry in entries:
                key=entry.get('key','');match=BLOCK.fullmatch(key)
                if not match:continue
                # Ignore abandoned descendants once a complete ancestor exists.
                parent,suffix=match.groups()
                if not authoritative and any(parent+suffix[:i] in committed for i in range(len(suffix))):continue
                leaves.append(dict(key=key,parent=parent,bounds=entry['bounds'],points=int(entry['core_count']),status='completed',saved=True))
            known={x['key'] for x in leaves};parent_lookup={x['key']:x for x in parents}
            for directory in (job/'blocks').iterdir() if (job/'blocks').is_dir() else []:
                match=BLOCK.fullmatch(directory.name)
                if not directory.is_dir() or not match or directory.name in known:continue
                parent,suffix=match.groups()
                if parent not in parent_lookup or authoritative:continue
                leaves.append(dict(key=directory.name,parent=parent,bounds=tile_bounds(parent_lookup[parent]['bounds'],suffix),points=None,status='pending',saved=False))
            self.blocks=dict(parents=[dict(key=x['key'],bounds=x['bounds'],points=int(x['count'])) for x in parents],leaves=leaves,authoritative=authoritative)
            self.blocks_at=now
        data=json.loads(json.dumps(self.blocks));active=None;failed=None
        message=status.get('message','');candidate=status.get('current_block')
        if not isinstance(candidate,str) or not BLOCK.fullmatch(candidate):candidate=message if BLOCK.fullmatch(message) else None
        if not candidate:
            found=re.search(r'(?:Block |blocks[\\/])(-?\d+_-?\d+[abcd]*)(?:[ :\\/]|$)',message+' '+status.get('error',''))
            if found:candidate=found.group(1)
        if status.get('active') and status.get('stage') in ('prepare','block feature progress'):active=candidate
        if status.get('stage')=='failed':failed=candidate
        for leaf in data['leaves']:
            if not leaf['saved'] and leaf['key']==active:leaf['status']='processing'
            if not leaf['saved'] and leaf['key']==failed:leaf['status']='failed'
        for parent in data['parents']:
            children=[x for x in data['leaves'] if x['parent']==parent['key']];saved=sum(x['points'] or 0 for x in children if x['saved'])
            parent.update(saved_points=saved,leaf_count=len(children),saved_leaves=sum(x['saved'] for x in children))
            parent['status']='empty' if not parent['points'] else 'completed' if saved==parent['points'] else 'partial' if saved else 'pending'
            if any(x['status']=='processing' for x in children):parent['status']='processing'
            if any(x['status']=='failed' for x in children):parent['status']='failed'
        data.update(completed_points=sum(x['points'] or 0 for x in data['leaves'] if x['saved']),completed_leaves=sum(x['saved'] for x in data['leaves']),
                    completed_parents=sum(x['status']=='completed' for x in data['parents']),active_key=active,source_points=status.get('source_points',0),
                    note='Stato da checkpoint e processo reali; i sottoblocchi futuri non sono inventati. Verde indica salvato, non un nuovo audit SHA256.')
        return data
    def snapshot(self):
        with self.lock:
            now=time.monotonic()
            if self.cache is not None and now-self.cache_at<1:return self.cache
            status=self.status_provider()
            if Path(status.get('job_root',self.root)).resolve()!=self.root:raise ValueError('Il backend appartiene a un altro lavoro')
            status=dict(status);status['blocks']=self.block_snapshot(status)
            status['resources']=self.resources.sample([self.backend_pid,status.get('native_pid')],self.root)
            try:status['device']=read_json(self.root/'prepare/device_profile.json')
            except (OSError,ValueError):status['device']=None
            status['dashboard_revision']='blocks-resources-v1';self.cache=status;self.cache_at=now;return status

def asset(name):
    allowed={'index.html':'text/html','monitor.css':'text/css','monitor.js':'application/javascript'}
    if name not in allowed:raise ValueError('Unknown asset')
    return (ASSETS/name).read_bytes(),allowed[name]+'; charset=utf-8'

def make_dashboard_server(root,backend_url,backend_pid=None):
    parsed=urllib.parse.urlsplit(backend_url)
    if parsed.scheme!='http' or parsed.hostname!='127.0.0.1' or not parsed.port or parsed.username or parsed.path not in ('','/') or not re.fullmatch(r'[\w-]{20,128}',parsed.fragment):raise ValueError('Serve un backend ALiS locale verificato')
    origin=f'http://127.0.0.1:{parsed.port}';backend_token=parsed.fragment;token=secrets.token_urlsafe(32)
    def backend(path,post=False):
        request=urllib.request.Request(origin+path,data=b'' if post else None,headers={'X-ALiS-Token':backend_token},method='POST' if post else 'GET')
        with urllib.request.urlopen(request,timeout=4) as response:return json.load(response)
    collector=DashboardCollector(root,lambda:backend('/status'),backend_pid)
    class Handler(BaseHTTPRequestHandler):
        def log_message(self,*args):pass
        def send(self,value,kind='application/json; charset=utf-8',code=200):
            raw=value if isinstance(value,bytes) else json.dumps(value,ensure_ascii=False).encode()
            self.send_response(code);self.send_header('Content-Type',kind);self.send_header('Content-Length',str(len(raw)));self.send_header('Cache-Control','no-store');self.send_header('X-Content-Type-Options','nosniff');self.end_headers();self.wfile.write(raw)
        def do_GET(self):
            try:
                if self.path=='/status':self.send(collector.snapshot())
                elif self.path=='/diagnostics':self.send(backend('/diagnostics'))
                elif self.path in ('/','/monitor.css','/monitor.js'):self.send(*asset('index.html' if self.path=='/' else self.path[1:]))
                else:self.send({'error':'Not found'},code=404)
            except Exception as error:self.send({'error':str(error),'message':'Backend non raggiungibile: stato non verificabile. Nessun comando inviato.'},code=503)
        def do_POST(self):
            expected='http://127.0.0.1:'+str(self.server.server_port)
            if not hmac.compare_digest(self.headers.get('X-ALiS-Token',''),token) or self.headers.get('Origin') not in (None,expected):self.send({'message':'Forbidden'},code=403);return
            action=self.path[1:]
            if action not in ACTIONS:self.send({'message':'Comando non consentito'},code=404);return
            try:
                current=backend('/status')
                if Path(current.get('job_root','')).resolve()!=Path(root).resolve():raise ValueError('Lavoro non corrispondente')
                self.send(backend('/'+action,True));collector.cache_at=0
            except urllib.error.HTTPError as error:
                try:detail=json.load(error)
                except Exception:detail={'message':str(error)}
                self.send(detail,code=error.code)
            except Exception as error:self.send({'message':str(error)},code=503)
    server=ThreadingHTTPServer(('127.0.0.1',0),Handler)
    server.dashboard_url=f'http://127.0.0.1:{server.server_port}/#{token}'
    return server

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--job',type=Path,required=True);parser.add_argument('--no-browser',action='store_true');args=parser.parse_args()
    root=args.job.resolve();receipt=read_json(root/'monitor.json');server=make_dashboard_server(root,receipt['url'],receipt.get('pid'))
    saved=dict(url=server.dashboard_url,pid=os.getpid(),backend_pid=receipt.get('pid'),job_root=str(root),read_only_viewer=True,calculation_started=False)
    temp=root/('dashboard.json.'+secrets.token_hex(4)+'.tmp');temp.write_text(json.dumps(saved,indent=2),encoding='utf8');os.replace(temp,root/'dashboard.json')
    print(json.dumps(saved),flush=True)
    if not args.no_browser:webbrowser.open(server.dashboard_url)
    server.serve_forever()

if __name__=='__main__':main()
