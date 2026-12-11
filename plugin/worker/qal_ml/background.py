"""Durable bounded feature job detached from the saved CloudCompare session."""
from __future__ import annotations
import argparse, json, math, os, re, secrets, subprocess, threading, time, traceback, webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import numpy as np
from . import preparation as p

PAGE=r'''<!doctype html><meta charset="utf-8"><title>ALiS — elaborazione autonoma</title>
<style>body{font:18px system-ui;max-width:1050px;margin:40px auto;background:#eef3f8;color:#182b41}main{background:white;padding:32px;border-radius:20px}progress{width:100%;height:28px}button{padding:14px;margin:8px;border:0;border-radius:8px;background:#166b88;color:white}button:disabled{background:#a3adb5;cursor:not-allowed}pre{white-space:pre-wrap;overflow-wrap:anywhere}small{color:#52657a}#error,#connection{color:#a11621}#identity{padding:12px;background:#eef3f8}</style>
<main><h1>ALiS · elaborazione autonoma</h1><p id="identity">Identificazione del lavoro…</p>
<p>Questo monitor riguarda solo il calcolo delle feature, non una classificazione. Durante il calcolo CloudCompare deve restare chiuso.</p>
<h2 id="stage">Connessione — nessun calcolo confermato</h2><p id="connection" role="alert"></p><progress id="bar" max="100"></progress><p id="count"></p><p id="message"></p><p id="activity"></p>
<p id="command" role="status"></p>
<button id="stop" disabled onclick="action('stop')">Arresta in sicurezza</button><button id="resume" disabled onclick="action('resume')">Riprendi incompleti</button><button id="preview" disabled onclick="action('preview')">Apri anteprima leggera in CC</button>
<details><summary>Errore e diagnostica completa</summary><pre id="error"></pre><a href="/diagnostics" target="_blank">Apri il rapporto diagnostico</a></details>
<details><summary>Riapri il progetto originale completo</summary><p>Il BIN originale può richiedere molta RAM. Non carica automaticamente tutti i nuovi scalari.</p><button id="project" disabled onclick="if(confirm('Riaprire il BIN originale completo? La memoria richiesta dipende dalla nuvola, non dai blocchi.'))action('project')">Riapri BIN originale</button></details>
<pre id="paths"></pre><small>L’anteprima è solo per visualizzazione. I risultati a risoluzione completa restano su disco. La percentuale si riferisce alla fase indicata, non all’intero workflow.</small></main>
<script>
const token=location.hash.slice(1),ids=['stop','resume','preview','project'];let busy=false;
function disabled(){ids.forEach(id=>document.getElementById(id).disabled=true)}
async function request(path,options){const r=await fetch(path,{...options,signal:AbortSignal.timeout(6000)});const s=await r.json();if(!r.ok)throw Error(s.message||s.error||r.status);return s}
async function action(a){if(busy)return;busy=true;disabled();try{const s=await request('/'+a,{method:'POST',headers:{'X-ALiS-Token':token}});document.getElementById('command').textContent=s.message}catch(e){document.getElementById('command').textContent='Comando non eseguito: '+e.message}finally{busy=false;await update()}}
async function update(){try{const s=await request('/status');document.getElementById('connection').textContent='';document.getElementById('identity').textContent=s.job_label+' · '+s.source_points.toLocaleString()+' punti · '+s.feature_keys.join(', ')+' · cartella: '+s.job_root;document.getElementById('stage').textContent=s.stage_label;const bar=document.getElementById('bar');if(s.total>0)bar.value=100*s.done/s.total;else bar.removeAttribute('value');if(!s.active&&!s.execution_started)bar.value=0;document.getElementById('count').textContent=s.total>0?s.done.toLocaleString()+' / '+s.total.toLocaleString()+' (fase corrente)':'Nessuna percentuale disponibile per questa fase';document.getElementById('message').textContent=s.message||'';document.getElementById('activity').textContent='Elaborazione attiva: '+(s.active?'SÌ':'NO')+' · Worker nativo: '+(s.native_pid||'non attivo')+' · Ultimo evento: '+s.updated_at;document.getElementById('error').textContent=s.error?(s.error+'\n\n'+(s.traceback||'')+'\n'+(s.error_file||'')):'Nessun errore registrato';document.getElementById('paths').textContent=JSON.stringify(s.outputs||{},null,2);ids.forEach(id=>document.getElementById(id).disabled=busy||!s.actions[id]);if(s.error)document.getElementById('error').parentElement.open=true}catch(e){disabled();document.getElementById('connection').textContent='MONITOR DISCONNESSO: attività non verificabile. Nessun comando inviato. '+e.message;document.getElementById('stage').textContent='Connessione persa — non è una conferma di avanzamento'}}
setInterval(update,2000);update();</script>'''

def process_alive(pid):
    """Read-only process check with stdlib; never send a Windows kill signal."""
    if not pid:return False
    if os.name=='nt':
        import ctypes
        from ctypes import wintypes
        kernel=ctypes.WinDLL('kernel32',use_last_error=True)
        kernel.OpenProcess.argtypes=[wintypes.DWORD,wintypes.BOOL,wintypes.DWORD];kernel.OpenProcess.restype=wintypes.HANDLE
        kernel.WaitForSingleObject.argtypes=[wintypes.HANDLE,wintypes.DWORD];kernel.WaitForSingleObject.restype=wintypes.DWORD
        kernel.CloseHandle.argtypes=[wintypes.HANDLE]
        handle=kernel.OpenProcess(0x00100000,False,pid) # SYNCHRONIZE only, no write/terminate permission
        if not handle:
            code=ctypes.get_last_error()
            if code==87:return False
            raise OSError(code,'Cannot safely confirm CloudCompare has exited')
        try:
            result=kernel.WaitForSingleObject(handle,0)
            if result==0:return False
            if result==258:return True
            raise OSError('Cannot query CloudCompare exit state')
        finally:kernel.CloseHandle(handle)
    try:os.kill(pid,0);return True # POSIX signal 0 does not terminate.
    except ProcessLookupError:return False
    except PermissionError:return True

def make_preview(source, output, cap=1_000_000):
    """Stream a final LAS; preserve original attributes, deterministic display only."""
    import laspy
    output=Path(output)
    if output.exists():
        raise FileExistsError('Preview exists; no overwrite')
    stage=output.with_suffix('.staging.las')
    try:
        with laspy.open(source) as src:
            n=src.header.point_count;step=max(1,math.ceil(n/cap));count=0;offset=0
            with laspy.open(stage,mode='w',header=src.header.copy()) as dst:
                for rows in src.chunk_iterator(100_000):
                    first=(-offset)%step;chosen=rows[np.arange(first,len(rows),step)];dst.write_points(chosen);count+=len(chosen);offset+=len(rows)
        if not 0<count<=cap:raise ValueError('Invalid preview point count')
        os.replace(stage,output)
        p.save(output.with_suffix('.preview.json'),dict(display_only=True,full_source=str(source),source_points=n,preview_points=count,stride=step))
        return count
    finally:
        if stage.exists():stage.unlink()  # This function's own unfinished output only.

class BackgroundJob:
    def __init__(self, path):
        self.path=Path(path).resolve();self.config=p.read(self.path);self.root=self.path.parent
        self.token=secrets.token_urlsafe(32);self.lock=threading.RLock();self.thread=None;self.stop_requested=threading.Event();self.opened_cc=None
        previous_attempt=0
        for report in self.root.glob('background_error_attempt_*.json'):
            try:previous_attempt=max(previous_attempt,int(report.stem.rsplit('_',1)[1]))
            except ValueError:pass
        self.state=dict(stage='not_started',active=False,execution_started=False,attempt=previous_attempt,done=0,total=0,
                        source_points=int(self.config.get('source_points',0)),feature_keys=self.config.get('preparation',{}).get('feature_keys',[]),
                        job_label=self.config.get('job_label',self.root.name),job_root=str(self.root),native_pid=None,
                        message='Lavoro preparato: il calcolo non è ancora avviato.')
        self.write()
    def write(self):
        with self.lock:
            self.state['updated_at']=time.strftime('%Y-%m-%d %H:%M:%S %z')
            p.save(self.root/'background_status.json',self.state)
    def snapshot(self):
        with self.lock:
            s=dict(self.state);active=bool(self.thread and self.thread.is_alive())
            s['active']=active and s['stage'] not in ('waiting_for_cloudcompare_exit','waiting_for_authorization','validating_inputs','starting')
            labels={'not_started':'Non avviato','starting':'Avvio richiesto — non ancora confermato',
                    'validating_inputs':'Verifica iniziale — nessun blocco in calcolo',
                    'waiting_for_cloudcompare_exit':'In attesa della chiusura di CloudCompare — calcolo non avviato',
                    'waiting_for_authorization':'In attesa della conferma di avvio da ALiS — calcolo non avviato',
                    'failed':'ERRORE — elaborazione ferma','canceled':'Arrestato — completati conservati',
                    'completed':'Feature completate — classificazione non eseguita',
                    'stop_requested':'Arresto richiesto — attendo conferma dal worker'}
            s['stage_label']=labels.get(s['stage'],s['stage'])
            s['actions']=dict(stop=active and not self.stop_requested.is_set(),
                resume=not active and s['stage'] in ('failed','canceled') and not (self.opened_cc and self.opened_cc.poll() is None),
                preview=not active and s['stage']=='completed' and Path(s.get('outputs',{}).get('preview','')).is_file(),
                project=not active and Path(self.config.get('project','')).is_file())
            return s
    def validate(self):
        """Cheap preflight before CC closes; the complete hash audit follows."""
        prep=self.config['preparation'];project=Path(self.config['project'])
        if not project.is_file() or project.stat().st_size<8:raise ValueError('Progetto BIN salvato assente o incompleto: CloudCompare non deve essere chiuso.')
        if not Path(prep['native']).is_file():raise FileNotFoundError('Worker geometrico mancante: '+str(prep['native']))
        meta=p.read(Path(self.config['snapshot'])/'export_snapshot.json');n=int(meta['point_count'])
        if n<=0 or (self.config.get('source_points') and n!=int(self.config['source_points'])):raise ValueError('Numero di punti della copia di lavoro non coerente con la sorgente')
        expected=n*(24+4*len(meta['columns']))
        if (Path(self.config['snapshot'])/'export_snapshot.bin').stat().st_size!=expected:raise ValueError('Copia di lavoro incompleta: dimensione snapshot non valida')
        if Path(prep['source']).resolve()!=Path(self.config['snapshot']).resolve():raise ValueError('La sorgente del calcolo non corrisponde allo snapshot salvato')
        keys=prep.get('feature_keys',[])
        if not keys or len(set(keys))!=len(keys):raise ValueError('Feature assenti o duplicate')
        for key in keys:p.feature_radius(key)
        if not prep.get('metric_units'):raise ValueError('Unità metriche non confermate')
        self.state['source_points']=n
    def event(self,phase,done,total,message):
        if self.stop_requested.is_set() or (self.root/'prepare'/'CANCEL').exists():raise InterruptedError('Arresto richiesto; blocchi completati conservati')
        with self.lock:
            block=re.search(r'^Block (-?\d+_-?\d+[abcd]*):',message)
            if block:self.state['current_block']=block.group(1)
            elif phase not in ('prepare','block feature progress'):self.state['current_block']=None
            self.state.update(stage=phase,active=True,execution_started=True,done=done,total=total,message=message);self.write()
            print(json.dumps(self.state,ensure_ascii=False),flush=True)
    def worker_event(self, pid, exit_code=None):
        with self.lock:
            self.state.update(native_pid=pid if exit_code is None else None,native_exit_code=exit_code)
            if pid and exit_code is None:self.state.update(execution_started=True,active=True)
            self.write()
    def fail(self, error):
        with self.lock:
            details=traceback.format_exc();error_file=self.root/f'background_error_attempt_{self.state["attempt"]:03d}.json'
            self.state.update(stage='canceled' if isinstance(error,InterruptedError) else 'failed',active=False,native_pid=None,
                              error=str(error),traceback=details,error_file=str(error_file),message=str(error))
            p.save(error_file,dict(self.state));p.save(self.root/'background_error.json',dict(self.state));self.write()
            print(details,flush=True)
    def start(self):
        with self.lock:
            if self.thread and self.thread.is_alive():return False
            if self.state['stage']=='completed':return False
            if self.opened_cc and self.opened_cc.poll() is None:raise ValueError('Chiudere il CloudCompare riaperto dal monitor prima di riprendere il calcolo.')
            self.stop_requested.clear()
            cancel=self.root/'prepare'/'CANCEL'
            if cancel.exists():cancel.unlink()  # Only the owned explicit-resume marker.
            self.state.update(stage='starting',active=False,execution_started=False,done=0,total=0,native_pid=None,
                              attempt=self.state['attempt']+1,message='Avvio richiesto; attendo la verifica degli input.')
            for key in ('error','traceback','error_file','outputs','native_exit_code'):self.state.pop(key,None)
            self.write()
            self.thread=threading.Thread(target=self.run,daemon=True);self.thread.start();return True
    def run(self):
        old_emit=p.emit;old_worker=getattr(p,'worker_observer',None)
        from . import disk_features
        old_export_emit=disk_features.emit
        try:
            with self.lock:self.state.update(stage='validating_inputs',active=False);self.write()
            self.validate()
            launch_id=self.config.get('launch_id')
            if launch_id:
                with self.lock:self.state.update(stage='waiting_for_authorization',message='Monitor pronto. Nessun calcolo finché ALiS non conferma il salvataggio e autorizza questo avvio.');self.write()
                authorization=self.root/'start_authorized.json'
                while not authorization.exists() or p.read(authorization).get('launch_id')!=launch_id:
                    if self.stop_requested.wait(.2):raise InterruptedError('Avvio annullato prima dell’autorizzazione; nessun blocco calcolato.')
            pid=int(self.config.get('cc_pid',0))
            # Never kill CC or any third-party process. A cancelled close leaves
            # this job waiting, rather than computing alongside the loaded cloud.
            with self.lock:self.state.update(stage='waiting_for_cloudcompare_exit',message='Calcolo non avviato: attendo la chiusura del CloudCompare che ha salvato questo progetto.');self.write()
            while process_alive(pid):
                if self.stop_requested.wait(.2):raise InterruptedError('Avvio annullato mentre attendevo la chiusura di CloudCompare; nessun blocco calcolato.')
            if self.stop_requested.is_set():raise InterruptedError('Avvio annullato; nessun blocco calcolato.')
            p.emit=self.event
            p.worker_observer=self.worker_event
            with self.lock:self.state.update(stage='validating_inputs',message='Verifico identità e firme della sorgente; nessun blocco ancora in calcolo.');self.write()
            job=self.root/'prepare';job.mkdir(exist_ok=True)
            from . import attribute_archive, disk_features
            p.prepare(self.config['preparation'],job)  # checks identity + every reused block
            archive=self.root/'attributes'
            if not archive.exists():attribute_archive.publish(job,archive)
            output=self.root/'cloud_with_features.las'
            disk_features.emit=self.event
            if not output.exists():disk_features.export(Path(self.config['snapshot'])/'export_snapshot.json',archive/'disk_features.json',output)
            report=p.read(output.with_suffix('.features.json'))
            if report.get('pending_feature_points',0)!=0:raise ValueError('Final LAS still contains pending points')
            self.event('verifying_final_output',0,1,'Verifico la firma del LAS finale e conservo il report.')
            final_hash=p.digest(output,progress=True)
            preview=self.root/'ALiS_DISPLAY_PREVIEW_ONLY.las'
            self.event('creating_display_preview',0,1,'Creo una panoramica leggera; il LAS completo resta separato.')
            if not preview.exists():make_preview(output,preview)
            self.state.update(stage='completed',active=False,done=report['point_count'],total=report['point_count'],message='Feature completate. Originale e progetto conservati; classificazione NON eseguita.',outputs=dict(full_las=str(output),feature_report=str(output.with_suffix('.features.json')),archive=str(archive),project=self.config['project'],preview=str(preview)))
            self.state['outputs']['las_sha256']=final_hash
            self.write()
        except Exception as e:
            self.fail(e)
        finally:
            p.emit=old_emit;p.worker_observer=old_worker;disk_features.emit=old_export_emit
    def action(self, action):
        if action=='stop':
            with self.lock:
                if not self.thread or not self.thread.is_alive():raise ValueError('Nessuna elaborazione attiva da arrestare.')
                self.stop_requested.set();cancel=self.root/'prepare'/'CANCEL';cancel.parent.mkdir(exist_ok=True);cancel.touch()
                self.state.update(stage='stop_requested',message='Arresto richiesto: attendo la conferma effettiva del worker.');self.write()
            return 'Arresto richiesto; attendo la conferma prima di consentire la ripresa.'
        if action=='resume':
            with self.lock:
                if self.thread and self.thread.is_alive():raise ValueError('Il processo è già attivo: nessun duplicato avviato.')
                if self.state['stage'] not in ('failed','canceled'):raise ValueError('Ripresa disponibile soltanto dopo errore o arresto confermato.')
                if not self.start():raise ValueError('Ripresa non avviata.')
            return 'Tentativo di ripresa avviato; il monitor confermerà il calcolo solo dopo la verifica. Blocchi integri riutilizzati.'
        if action not in ('preview','project'):raise ValueError('Unknown action')
        with self.lock:
            if self.thread and self.thread.is_alive():raise ValueError('Attendere la fine o arrestare il processo prima di riaprire CloudCompare')
            if self.opened_cc and self.opened_cc.poll() is None:raise ValueError('CloudCompare è già stato riaperto da questo monitor; nessun duplicato avviato.')
            if action=='preview' and self.state['stage']!='completed':raise ValueError('Anteprima non ancora pronta')
            path=self.config['project'] if action=='project' else self.state['outputs']['preview']
            if not Path(path).is_file():raise ValueError('File non disponibile')
            self.opened_cc=subprocess.Popen([self.config['cloudcompare'],path],creationflags=subprocess.CREATE_NO_WINDOW if os.name=='nt' else 0)
        return 'Apertura richiesta. Nessun nuovo calcolo avviato.'

def make_server(job):
    from .monitor_dashboard import DashboardCollector, asset
    dashboard=DashboardCollector(job.root,job.snapshot,os.getpid())
    class Handler(BaseHTTPRequestHandler):
        def log_message(self,*args):pass
        def send(self,data,content='application/json',code=200):
            raw=data if isinstance(data,bytes) else data.encode() if isinstance(data,str) else json.dumps(data,ensure_ascii=False).encode()
            self.send_response(code);self.send_header('Content-Type',content+'; charset=utf-8');self.send_header('Content-Length',str(len(raw)));self.send_header('Cache-Control','no-store');self.end_headers();self.wfile.write(raw)
        def do_GET(self):
            if self.path in ('/','/monitor.css','/monitor.js'):
                raw,content=asset('index.html' if self.path=='/' else self.path[1:]);self.send(raw,content.split(';')[0])
            elif self.path=='/status':self.send(dashboard.snapshot())
            elif self.path=='/diagnostics':self.send(job.snapshot())
            else:self.send({'error':'not found'},code=404)
        def do_POST(self):
            origin=self.headers.get('Origin');expected='http://127.0.0.1:'+str(self.server.server_port)
            if self.headers.get('X-ALiS-Token')!=job.token or (origin and origin!=expected):self.send({'message':'Forbidden'},code=403);return
            try:self.send({'message':job.action(self.path[1:])})
            except Exception as e:self.send({'message':str(e)},code=409)
    return ThreadingHTTPServer(('127.0.0.1',0),Handler)

def serve(job,open_browser=True):
    job.validate()  # No monitor/close acknowledgement for invalid saved inputs.
    server=make_server(job)
    url=f'http://127.0.0.1:{server.server_port}/#{job.token}'
    p.save(job.root/'monitor.json',dict(url=url,pid=os.getpid(),bind='127.0.0.1',job_root=str(job.root)))
    job.start()
    p.save(job.root/'startup.json',dict(status='ready',launch_id=job.config.get('launch_id'),pid=os.getpid(),url=url,
                                     message='Monitor raggiungibile, input verificati. Non significa che i blocchi siano in calcolo.'))
    if open_browser:webbrowser.open(url)
    server.serve_forever()

def acquire_lock(path,resume=False):
    """Never reuse a live job; explicit resume may archive a verified dead lock."""
    if path.exists():
        try:pid=int(path.read_text(encoding='ascii').strip())
        except ValueError:raise RuntimeError('Lock non leggibile: verificare il lavoro prima di riprendere.')
        if process_alive(pid):raise RuntimeError('Questo lavoro ha già un monitor attivo: PID '+str(pid))
        if not resume:raise RuntimeError('Monitor precedente terminato: usare --resume per recuperare esplicitamente questo lavoro.')
        path.rename(path.with_name('background.lock.stale.'+str(time.time_ns())))
    return os.open(path,os.O_CREAT|os.O_EXCL|os.O_WRONLY)

def main():
    ap=argparse.ArgumentParser();ap.add_argument('--config',required=True,type=Path);ap.add_argument('--no-browser',action='store_true');ap.add_argument('--resume',action='store_true');args=ap.parse_args()
    # O_EXCL prevents two monitors/workers from sharing a live job. Stale locks
    # are not silently removed: inspect the recorded PID before explicit resume.
    lock=args.config.resolve().parent/'background.lock'
    fd=acquire_lock(lock,args.resume)
    try:
        os.write(fd,str(os.getpid()).encode());os.close(fd);job=BackgroundJob(args.config);serve(job,not args.no_browser)
    except Exception as e:
        details=traceback.format_exc()
        p.save(args.config.resolve().parent/'startup.json',dict(status='failed',error=str(e),traceback=details))
        if 'job' in locals():job.fail(e)
        raise
    finally:
        if lock.exists() and lock.read_text(encoding='ascii').strip()==str(os.getpid()):lock.unlink()
