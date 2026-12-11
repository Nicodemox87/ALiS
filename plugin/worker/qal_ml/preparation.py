"""Bounded spatial preparation for saved models, for LAS and live-CC snapshots.

One immutable input scan; indexed tiles on disk; context halo never exported twice.
No training or automatic label promotion. Existing feature reuse is explicit.
"""
from __future__ import annotations
import argparse, ctypes, hashlib, html, json, math, os, re, shutil, subprocess, sys, time, tempfile
from pathlib import Path
from urllib.parse import unquote
import numpy as np

GEOMETRY = ('neighbor_count density_2d density_3d eigenvalue_1 eigenvalue_2 eigenvalue_3 eigenvalues_sum pca_1 pca_2 linearity planarity sphericity anisotropy omnivariance eigenentropy surface_variation verticality normal_x normal_y normal_z normal_z_absolute dip dip_direction roughness signed_roughness mean_curvature gaussian_curvature normal_change_rate moment_order_1 barycenter_offset_ratio z_minimum z_maximum z_range z_mean z_standard_deviation z_above_minimum z_below_maximum z_relative_to_mean z_percentile_10 z_percentile_25 z_median z_percentile_75 z_percentile_90').split()
CHUNK=100_000
worker_observer=None  # Optional owning monitor; never fabricates a worker PID.

def save(path, obj):
    path=Path(path);path.parent.mkdir(parents=True,exist_ok=True)
    encoded=json.dumps(obj,indent=2,allow_nan=False)
    fd,name=tempfile.mkstemp(prefix='.'+path.name+'.',suffix='.tmp',dir=path.parent);temp=Path(name)
    try:
        with os.fdopen(fd,'w',encoding='utf8') as stream:stream.write(encoded)
        # Windows readers/indexers may briefly open without FILE_SHARE_DELETE.
        # Retain atomic replacement and the previous valid document; a transient
        # sharing violation must not abort a multi-hour calculation.
        for attempt in range(10):
            try:os.replace(temp,path);break
            except PermissionError:
                if attempt==9:raise
                time.sleep(min(.2,.01*2**attempt))
    finally:
        try:temp.unlink(missing_ok=True)  # Only this call's private staging file.
        except OSError:pass
def read(path): return json.loads(Path(path).read_text(encoding='utf8'))
def digest(path,progress=False):
    path=Path(path);h=hashlib.sha256();size=path.stat().st_size;done=0;last=0.
    if progress:emit('verifying_file_bytes',0,size,'Verifica SHA256: '+path.name+' (non calcolo dei blocchi)')
    with path.open('rb') as f:
        for b in iter(lambda:f.read(8*1024**2),b''):
            h.update(b);done+=len(b)
            if progress and time.monotonic()-last>=.5:
                emit('verifying_file_bytes',done,size,'Verifica SHA256: '+path.name+' (byte letti)');last=time.monotonic()
    if progress:emit('verifying_file_bytes',done,size,'Verifica SHA256 completata: '+path.name)
    return h.hexdigest()
def emit(phase,done,total,message):
    print(json.dumps(dict(phase=phase,done=done,total=total,message=message)),flush=True)
def available_memory():
    if os.name=='nt':
        class Mem(ctypes.Structure): _fields_=[('length',ctypes.c_ulong),('load',ctypes.c_ulong)]+[(x,ctypes.c_ulonglong) for x in ('total','avail','tp','ap','tv','av','ex')]
        m=Mem();m.length=ctypes.sizeof(m);ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m));return m.avail
    if sys.platform=='darwin':
        # Free + inactive pages is conservative: do not count compressed RAM.
        try:
            result=subprocess.run(['/usr/bin/vm_stat'],capture_output=True,text=True,check=True,timeout=5)
            page=int(re.search(r'page size of (\d+) bytes',result.stdout).group(1))
            counts=[int(re.search(r'Pages '+name+r':\s*(\d+)',result.stdout).group(1)) for name in ('free','inactive')]
            value=sum(counts)*page
            if value>0:return value
        except (OSError,subprocess.SubprocessError,ValueError,AttributeError):
            pass
        return 2*1024**3
    try:return os.sysconf('SC_AVPHYS_PAGES')*os.sysconf('SC_PAGE_SIZE')
    except (OSError,ValueError,AttributeError):return 2*1024**3
def canceled(job):
    if (job/'CANCEL').exists(): raise InterruptedError('Stopped safely; completed blocks remain reusable. Remove CANCEL to resume.')

def device_tick(job):
    canceled(job)
    if available_memory()<2*1024**3:raise MemoryError('Free RAM safety reserve reached; completed blocks remain reusable.')

def requirements(model):
    from .model import load_artifact
    a=load_artifact(model)  # GUI explicitly asks the user to trust executable model files.
    names=list(a['feature_schema']['names']);meta=a.get('provenance',{}).get('dataset_metadata',{})
    result={'schema':'alis-preparation-requirements/1','model':str(Path(model).resolve()),'model_sha256':digest(model),
            'features':names,'classifier_id':a.get('classifier_id'),'target_domain':a['target_domain'],
            'ground_recipe':meta.get('automatic_ground',{}),'terrain_recipe':meta.get('automatic_terrain',{}),
            'pointnet_radius':float(getattr(a['estimator'],'radius',.5)) if a.get('classifier_id')=='pointnet' else 0.}
    return result

def feature_radius(key):
    parts=key.split('@')
    if len(parts)!=2 or parts[0] not in GEOMETRY: raise ValueError('Unsupported feature: '+key)
    r=float(parts[1])
    if not math.isfinite(r) or r<=0: raise ValueError('Invalid feature radius: '+key)
    return r

class Source:
    def __init__(self,path,features,reuse):
        self.path=Path(path);self.features=features;self.reuse=reuse;self.columns={};self.kind='snapshot' if self.path.is_dir() else 'las'
        if self.kind=='snapshot':
            exported=(self.path/'export_snapshot.json').is_file()
            self.metadata_path=self.path/('export_snapshot.json' if exported else 'snapshot.json')
            self.data_path=self.path/('export_snapshot.bin' if exported else 'points.bin')
            self.meta=read(self.metadata_path);self.n=int(self.meta['point_count']);self.origin=self.meta['mins'] if exported else self.meta['origin']
            self.attrs=[c['name'] for c in self.meta['columns']] if exported else self.meta['columns']
            self.dtype=np.dtype([('xyz','<f8',(3,)),('attrs','<f4',(len(self.attrs),))])
            if self.data_path.stat().st_size!=self.n*self.dtype.itemsize: raise ValueError('Incomplete CloudCompare snapshot')
            self.fingerprint=digest(self.data_path,progress=True)+digest(self.metadata_path)
            for key in features:
                field=key if key in self.attrs else (unquote(key[3:]) if key.startswith('sf:') else 'qAL_HAG' if key=='hag@0' else key[4:] if key.startswith('rgb:') else key)
                if key.startswith('rgb:') and exported and not any(c['name']==field and c['kind']=='rgb' for c in self.meta['columns']):
                    raise ValueError('Snapshot does not identify this channel as RGB: '+key)
                if field in self.attrs and (reuse or key=='hag@0' or key.startswith(('sf:','rgb:'))):self.columns[key]=self.attrs.index(field)
        else:
            import laspy
            with laspy.open(self.path) as f:
                self.n=f.header.point_count;self.origin=f.header.mins.tolist();self.attrs=list(f.header.point_format.dimension_names)
                self.header=f.header.copy()
                aliases={};original_aliases={};rgb_encoding=None
                for vlr in list(f.header.vlrs)+list(f.header.evlrs or []):
                    if vlr.user_id=='ALiS' and vlr.record_id==1:
                        try:
                            mapping=json.loads(vlr.record_data_bytes())
                            if mapping.get('schema')=='alis-disk-feature-export/1':
                                aliases=mapping.get('features',{});rgb_encoding=mapping.get('rgb_encoding')
                                if {c.get('name') for c in mapping.get('original_columns',[]) if c.get('kind')=='rgb'}!={'red','green','blue'}:rgb_encoding=None
                                for index,alias in mapping.get('original_fields',{}).items():
                                    original_aliases[mapping['original_columns'][int(index)]['name']]=alias
                        except (ValueError,TypeError):pass
                if f.header.point_format.id in (4,5,9,10):raise ValueError('Waveform LAS needs a waveform-aware exporter; this path will not silently discard waveform payloads.')
            self.fingerprint=digest(self.path,progress=True)
            for key in features:
                field=original_aliases.get(unquote(key[3:]),unquote(key[3:])) if key.startswith('sf:') else (original_aliases.get('qAL_HAG','qAL_HAG') if key=='hag@0' else aliases.get(key,key))
                if field in self.attrs and (reuse or key=='hag@0' or key.startswith('sf:')):self.columns[key]=field
                if key.startswith('rgb:'):
                    channel=key[4:]
                    if rgb_encoding=='CC byte multiplied by 257' and channel in ('red','green','blue') and channel in self.attrs:self.columns[key]=channel
                    else:raise ValueError('LAS RGB scaling is not implied: use a CloudCompare snapshot with its explicit 0-255 channels.')
        if not self.n:raise ValueError('Empty source')
        for k in features:
            if k.startswith('sf:') and k not in self.columns:raise ValueError('Required scalar field missing: '+unquote(k[3:]))
    def batches(self):
        if self.kind=='snapshot':
            # A whole-file mapping lets the Windows working set grow with every
            # touched page (tens of GB on a large cloud), despite small views.
            # Explicit disposable reads keep process memory proportional to CHUNK;
            # filesystem cache remains reclaimable outside this process.
            with self.data_path.open('rb') as stream:
                for start in range(0,self.n,CHUNK):
                    count=min(CHUNK,self.n-start);rows=np.fromfile(stream,dtype=self.dtype,count=count)
                    if len(rows)!=count:raise ValueError('Snapshot truncated during bounded read')
                    yield start,np.asarray(rows['xyz']),{k:rows['attrs'][:,v] for k,v in self.columns.items()}
                if stream.read(1):raise ValueError('Snapshot grew during bounded read')
        else:
            import laspy
            start=0
            with laspy.open(self.path) as f:
                for rows in f.chunk_iterator(CHUNK):
                    attrs={k:np.asarray(rows[v],dtype='f4')/(257 if k.startswith('rgb:') else 1) for k,v in self.columns.items()}
                    if getattr(self,'capture_integer_geometry',False):attrs['__alis_xyz_i64__']=np.column_stack((rows.X,rows.Y,rows.Z)).astype('<i8')
                    yield start,np.column_stack((rows.x,rows.y,rows.z)),attrs;start+=len(rows)

def plan(config):
    if not config.get('metric_units'):raise ValueError('Confirm metric coordinate units before preparing radius-based features.')
    geometry_only='feature_keys' in config
    if geometry_only:
        names=config['feature_keys']
        if not isinstance(names,list) or not names or len(names)>4096 or any(not isinstance(k,str) for k in names) or len(set(names))!=len(names):raise ValueError('Feature-only preparation requires unique geometric feature keys')
        for key in names:feature_radius(key)
        if config.get('model'):raise ValueError('Choose a model job or an explicit geometric feature job, not both')
        req=dict(schema='alis-geometric-preparation/2',features=list(names),classifier_id='geometry_only',target_domain='unlabeled',geometry_only=True,ground_recipe={},terrain_recipe={},pointnet_radius=0.)
        if config.get('compute_device','auto') not in ('auto','cpu','cuda'):raise ValueError('Unknown geometric device policy')
        req['compute_device']=config.get('compute_device','auto')
    else:req=requirements(config['model'])
    src=Source(config['source'],req['features'],config.get('reuse_features',False))
    if geometry_only:
        req['geometry_grid']={'kind':'world-f64/1'}
        if src.kind=='las':
            scales=np.asarray(src.header.scales,dtype='f8');offsets=np.asarray(src.header.offsets,dtype='f8')
            if not np.isfinite(scales).all() or not (scales>0).all() or not np.isfinite(offsets).all():raise ValueError('Invalid LAS coordinate grid')
            req['geometry_grid']=dict(kind='las-i64-le/1',scales=scales.tolist(),offsets=offsets.tolist())
            src.capture_integer_geometry=True
    if not geometry_only and req['target_domain']!='asprs_working':raise ValueError('Blocked LAS classification currently requires an ASPRS model; archaeology-only codes are not silently mapped to ASPRS.')
    neural=req['classifier_id']=='pointnet';missing=[k for k in req['features'] if k not in src.columns]
    radii=[feature_radius(k) for k in missing if k!='hag@0'] if not neural else [req['pointnet_radius']]
    halo=max(radii or [0.])+0.002  # Small numerical margin, never shrinks model radii.
    hag='hag@0' in missing
    if hag:
        if not config.get('allow_tiled_hag'):raise ValueError('HAG is missing. Supply HAG, or explicitly approve the displayed tiled CSF/HAG recipe (edge validation required).')
        req['ground_recipe']=config.get('ground_recipe') or req['ground_recipe']
        req['terrain_recipe']=config.get('terrain_recipe') or req['terrain_recipe']
        if not req['ground_recipe'] or not req['terrain_recipe']:raise ValueError('Legacy model lacks terrain provenance: choose and record a terrain recipe first.')
        for key in ('clothResolution','classificationThreshold','rigidness','iterations','timeStep','smoothSlope'):
            if key not in req['ground_recipe']:raise ValueError('Incomplete saved CSF recipe: missing '+key)
        for key in ('gridStep','interpolateEmptyCells','maximumInterpolationEdgeLength'):
            if key not in req['terrain_recipe']:raise ValueError('Incomplete saved terrain recipe: missing '+key+'. Supply existing HAG from CC or an explicit recipe in config.json.')
        halo=max(halo,float(config.get('terrain_halo_m',20.)))
        if halo<max(2*req['ground_recipe']['clothResolution'],req['terrain_recipe'].get('maximumInterpolationEdgeLength',0)):
            raise ValueError('Terrain buffer is smaller than cloth/interpolation support.')
    size=float(config.get('block_m',50.));budget=float(config.get('memory_gib',2.))*1024**3
    if not math.isfinite(size) or size<1 or size>10000:raise ValueError('Block size must be 1..10000 m')
    if not math.isfinite(budget) or budget<512*1024**2:raise ValueError('Memory budget must be at least 0.5 GiB')
    free=available_memory();safe=min(budget,free*.45,max(0,free-4*1024**3));bytes_per_point=256+len(req['features'])*16
    limit=min(1_000_000,int((safe-384*1024**2)/bytes_per_point))
    if limit<1000:raise MemoryError('Not enough free RAM while CloudCompare is open. Free memory or reduce loaded clouds.')
    return src,dict(req,source_fingerprint=src.fingerprint,point_count=src.n,source=str(src.path.resolve()),source_kind=src.kind,
        origin=src.origin,block_m=size,halo_m=halo,memory_bytes=int(safe),max_context_points=limit,
        supplied=list(src.columns),needs_hag=hag,allow_tiled_hag=hag,threads=int(config.get('threads',4)),
        native=str(config['native']),native_sha256=digest(config['native']),
        warning='Tiled CSF/HAG is not guaranteed equivalent to global terrain. Validate seams.' if hag else 'Fixed-radius feature context includes all halo points; no decimation.')

def record_dtype(supplied):return np.dtype([('xyz','<f8',(3,)),('id','<u8'),('attrs','<f4',(len(supplied),))])

def require_disk(folder, amount):
    if shutil.disk_usage(folder).free < amount+512*1024**2:
        raise OSError('Insufficient disk space for this block / output. Completed blocks remain reusable.')

def block_checksums(folder):
    return {name:digest(folder/name) for name in ('features.f32','xy.f64','z.f64','point_ids.u64','core.u8','manifest.json')}

def verify_block(folder, entry):
    if block_checksums(folder)!=entry.get('checksums'):raise ValueError('Prepared block integrity mismatch: '+str(folder))

def unique_spatial_cells(cell):
    # Bounded exact integer packing preserves the old lexicographic cell order,
    # avoiding numpy's slower structured-row sort for every source page.
    if cell.ndim!=2 or cell.shape[1]!=2 or np.abs(cell).max(initial=0)>1_000_000:raise ValueError('Spatial grid out of range')
    base=2_000_001;codes=np.unique((cell[:,0]+1_000_000)*base+cell[:,1]+1_000_000)
    return np.column_stack((codes//base-1_000_000,codes%base-1_000_000))

def index_source(src,p,job):
    index=job/'index';index.mkdir(exist_ok=True)
    if (index/'complete.json').exists():return read(index/'complete.json')['tiles']
    # An interrupted first scan is not a valid checkpoint; rebuild only owned spool files.
    for old in index.glob('tile_*.bin'):old.unlink()
    dtype=record_dtype(p['supplied']);counts={};size=p['block_m'];origin=np.asarray(p['origin'])
    geometry_hash=hashlib.sha256() if p.get('geometry_only') else None
    for start,xyz,attrs in src.batches():
        canceled(job)
        require_disk(job,len(xyz)*dtype.itemsize)
        if not np.isfinite(xyz).all():raise ValueError('Nonfinite coordinates cannot be spatially partitioned; source remains unchanged.')
        if geometry_hash is not None:
            ordered=attrs.pop('__alis_xyz_i64__',None) if p['geometry_grid']['kind']=='las-i64-le/1' else np.asarray(xyz,dtype='<f8')
            if ordered is None:raise ValueError('Missing ordered source coordinate page')
            geometry_hash.update(np.ascontiguousarray(ordered).tobytes())
        cell=np.floor((xyz[:,:2]-origin[:2])/size).astype('i8')
        if np.abs(cell).max(initial=0)>1_000_000:raise ValueError('Spatial grid out of range')
        records=np.empty(len(xyz),dtype=dtype);records['xyz']=xyz;records['id']=np.arange(start,start+len(xyz),dtype='u8')
        for i,k in enumerate(p['supplied']):records['attrs'][:,i]=attrs[k]
        for xy in unique_spatial_cells(cell):
            key=f'{xy[0]}_{xy[1]}';chosen=np.all(cell==xy,axis=1);rows=records[chosen]
            with (index/f'tile_{key}.bin').open('ab') as f:rows.tofile(f)
            counts[key]=counts.get(key,0)+len(rows)
        emit('index',start+len(xyz),src.n,'Indexing source once; original point IDs preserved')
    tiles=[dict(key=k,count=v,bounds=[origin[0]+int(k.split('_')[0])*size,origin[1]+int(k.split('_')[1])*size,
                                     origin[0]+(int(k.split('_')[0])+1)*size,origin[1]+(int(k.split('_')[1])+1)*size]) for k,v in sorted(counts.items())]
    assert sum(t['count'] for t in tiles)==src.n
    index_record={'tiles':tiles}
    if geometry_hash is not None:index_record['geometry_identity']=dict(p['geometry_grid'],sha256=geometry_hash.hexdigest())
    save(index/'complete.json',index_record);return tiles

def context_batches(tiles,bounds,halo,job,dtype):
    x0,y0,x1,y1=bounds
    for tile in tiles:
        a,b,c,d=tile['bounds']
        if c<x0-halo or a>x1+halo or d<y0-halo or b>y1+halo:continue
        with (job/'index'/f'tile_{tile["key"]}.bin').open('rb') as f:
            while True:
                canceled(job);rows=np.fromfile(f,dtype=dtype,count=CHUNK)
                if not len(rows):break
                xy=rows['xyz'][:,:2];sel=(xy[:,0]>=x0-halo)&(xy[:,0]<=x1+halo)&(xy[:,1]>=y0-halo)&(xy[:,1]<=y1+halo)
                yield rows[sel]
def core_mask(rows,b):
    xy=rows['xyz'][:,:2];return (xy[:,0]>=b[0])&(xy[:,0]<b[2])&(xy[:,1]>=b[1])&(xy[:,1]<b[3])

def run_native(p,folder,job):
    env=os.environ.copy();host=str(Path(p['native']).parent);env['PATH']=host+os.pathsep+env.get('PATH','')
    if (folder/'native.log').exists():
        (folder/'native.log').rename(folder/('native.previous.'+str(time.time_ns())+'.log'))
    # Native qCSF uses QApplication with the shipped minimal platform (no visible windows).
    with (folder/'native.log').open('w',encoding='utf8') as log, (folder/'native.log').open('r',encoding='utf8',errors='replace') as tail:
        proc=subprocess.Popen([p['native'],str(folder/'request.json')],stdout=log,stderr=log,env=env,
                              creationflags=subprocess.CREATE_NO_WINDOW if os.name=='nt' else 0)
        try:
            if worker_observer:worker_observer(proc.pid)
            while proc.poll() is None:
                canceled(job)
                for line in tail:
                    if line.startswith('ALIS_PROGRESS '):
                        try:emit('block feature progress',int(line.split()[1]),100,folder.name)
                        except (ValueError,IndexError):pass
                if available_memory()<2*1024**3:raise MemoryError('Free RAM safety reserve reached; completed blocks are preserved. Close other large tasks before resuming.')
                time.sleep(.05)
            if proc.returncode:
                log.flush()
                with (folder/'native.log').open('rb') as error_log:
                    error_log.seek(max(0,(folder/'native.log').stat().st_size-16384));detail=error_log.read().decode('utf8',errors='replace')
                raise RuntimeError(f'Native block failed (exit {proc.returncode}): {folder}\nLog: {folder/"native.log"}\n{detail}')
        finally:
            if proc.poll() is None:proc.kill();proc.wait()
            if worker_observer:worker_observer(proc.pid,proc.returncode)

def prepare(config,job):
    job=Path(job)
    if (job/'GEOMETRY_REUSE.json').exists():raise ValueError('This is a read-only reused prediction job. Use classify, not prepare; original geometric payloads must not be rewritten.')
    src,p=plan(config);job.mkdir(parents=True,exist_ok=True)
    if (job/'plan.json').exists():
        old=read(job/'plan.json')
        # Available RAM may vary between runs. Algorithm/input identity must not.
        for key in p:
            if key not in ('memory_bytes','max_context_points') and old.get(key)!=p[key]:raise ValueError('Job inputs/model/settings changed. Choose a new output folder.')
    save(job/'plan.json',p);tiles=index_source(src,p,job);dtype=record_dtype(p['supplied'])
    pending=[(t['key'],t['bounds']) for t in tiles];prepared=[];done=0
    device=None
    if p.get('geometry_only'):
        from .geometry_device import GeometryDeviceExecutor
        device=GeometryDeviceExecutor(run_native,job,p.get('compute_device','auto'),remaining_blocks=len(pending),tick=lambda:device_tick(job))
    while pending:
        canceled(job);key,b=pending.pop(0);folder=job/'blocks'/key
        if (folder/'ready.json').exists():
            entry=read(folder/'ready.json')
            verify_block(folder,entry)
            prepared.append(entry);done+=entry['core_count'];continue
        count=0;core=0
        for rows in context_batches(tiles,b,p['halo_m'],job,dtype):count+=len(rows);core+=int(core_mask(rows,b).sum())
        if not core:continue
        # Re-evaluate the allowance at every leaf: RAM available at initial
        # planning is not a promise while other applications remain open.
        free=available_memory();safe=min(p['memory_bytes'],free*.45,max(0,free-4*1024**3))
        limit=min(p['max_context_points'],int((safe-384*1024**2)/(256+len(p['features'])*16)))
        if limit<1000:raise MemoryError('Not enough free RAM to start the next block safely; completed blocks are preserved for resume.')
        if count>limit:
            if min(b[2]-b[0],b[3]-b[1])<1:raise MemoryError('Halo alone exceeds memory budget. Increase memory or provide existing HAG; model radii cannot shrink.')
            xm=(b[0]+b[2])/2;ym=(b[1]+b[3])/2
            pending[0:0]=[(key+'a',[b[0],b[1],xm,ym]),(key+'b',[xm,b[1],b[2],ym]),(key+'c',[b[0],ym,xm,b[3]]),(key+'d',[xm,ym,b[2],b[3]])];continue
        require_disk(job,count*(65+4*len(p['supplied'])+4*len(p['features'])))
        folder.mkdir(parents=True,exist_ok=True);supplied={k:f'input_{i}.f32' for i,k in enumerate(p['supplied'])}
        handles={name:(folder/name).open('wb') for name in ['xyz.f64','xy.f64','z.f64','point_ids.u64','core.u8',*supplied.values()]}
        try:
            for rows in context_batches(tiles,b,p['halo_m'],job,dtype):
                rows['xyz'].tofile(handles['xyz.f64']);rows['xyz'][:,:2].tofile(handles['xy.f64']);rows['xyz'][:,2].tofile(handles['z.f64']);rows['id'].tofile(handles['point_ids.u64']);core_mask(rows,b).astype('u1').tofile(handles['core.u8'])
                for i,k in enumerate(p['supplied']):rows['attrs'][:,i].tofile(handles[supplied[k]])
        finally:
            for f in handles.values():f.close()
        request=dict(p,directory=str(folder.resolve()),point_count=count,supplied=supplied,memory_bytes=int(safe),cache_bytes=int(safe*.4))
        if p.get('geometry_only'):
            # Complete halo support is retained, but only real core rows need
            # geometric queries. Write bounded positional indices, not an N-cloud mask.
            offset=0
            with (folder/'core.u8').open('rb') as masks,(folder/'query_indices.u32').open('wb') as indices:
                while True:
                    raw=masks.read(CHUNK)
                    if not raw:break
                    selected=np.flatnonzero(np.frombuffer(raw,dtype='u1')).astype('<u4')+np.uint32(offset)
                    selected.tofile(indices);offset+=len(raw)
            if offset!=count:raise ValueError('Truncated geometric core mask')
            request['query_indices_file']='query_indices.u32'
        save(folder/'request.json',request);emit('prepare',done,src.n,f'Block {key}: {core:,} core + {count-core:,} halo points')
        backend=None
        if p['classifier_id']=='pointnet':
            xyz=np.memmap(folder/'xyz.f64',dtype='f8',mode='r',shape=(count,3))
            with (folder/'features.f32').open('wb') as f:
                for start in range(0,count,CHUNK):(xyz[start:start+CHUNK]-p['origin']).astype('f4').tofile(f)
            del xyz
        elif device is not None:backend=device.run(p,folder)
        else:run_native(p,folder,job)
        save(folder/'manifest.json',dict(schema='qal-ml-dataset/1.0',point_count=count,feature_count=len(p['features']),feature_names=p['features'],
                                        target_domain=p['target_domain'],labels_trusted=False,metadata={'preparation_plan':str(job/'plan.json'),'tiled':True}))
        entry=dict(key=key,bounds=b,core_count=core,context_count=count,features_sha256=digest(folder/'features.f32'))
        if backend is not None:entry['compute_backend']=backend
        entry['checksums']=block_checksums(folder)
        save(folder/'ready.json',entry);prepared.append(entry);done+=core
        save(job/'status.json',dict(stage='preparing',points=done,total=src.n,blocks=len(prepared)))
    if done!=src.n:raise RuntimeError('Core ownership mismatch; refusing ready state')
    save(job/'prepared.json',dict(plan_sha256=digest(job/'plan.json'),blocks=prepared,point_count=done))
    if device is not None:device.close()
    save(job/'status.json',dict(stage='ready',points=done,total=done));emit('ready',done,done,'Geometric attributes prepared without a loaded CloudCompare cloud.' if p.get('geometry_only') else 'Data ready. Classify prepared blocks when required.')

def classify(job):
    from .dataset import load_dataset
    from .model import predict
    p=read(job/'plan.json');prepared=read(job/'prepared.json')
    if p.get('geometry_only'):raise ValueError('This is a geometric attribute job, not a trained classification model')
    if digest(p['model'])!=p['model_sha256']:raise ValueError('Model changed since preparation')
    if digest(job/'plan.json')!=prepared['plan_sha256']:raise ValueError('Preparation plan changed')
    n=p['point_count'];out=job/'result';out.mkdir(exist_ok=True)
    require_disk(job,n*6)
    save(job/'status.json',dict(stage='predicting',points=0,total=n))
    pred=np.memmap(out/'predictions.i16',dtype='<i2',mode='w+',shape=(n,));conf=np.memmap(out/'confidence.f32',dtype='<f4',mode='w+',shape=(n,));pred[:]=-1;conf[:]=np.nan
    done=0
    for block in prepared['blocks']:
        canceled(job);folder=job/'blocks'/block['key'];result=folder/'prediction'
        verify_block(folder,block)
        dataset=load_dataset(folder)
        if not (result/'result.json').exists():
            if result.exists() and any(result.iterdir()):
                backup=folder/('incomplete_prediction_'+str(time.time_ns()));result.rename(backup)
            emit('predict',done,n,'Classifying block '+block['key']);predict(dataset,p['model'],result,chunk_size=50000)
        resultmeta=read(result/'result.json')
        if resultmeta['provenance']['model_sha256']!=p['model_sha256']:raise ValueError('Cached prediction model mismatch')
        if resultmeta['provenance']['dataset_sha256']!=dataset.source_sha256:raise ValueError('Cached prediction dataset mismatch')
        size=block['context_count'];mask=np.memmap(folder/'core.u8',dtype='u1',mode='r',shape=(size,));ids=np.memmap(folder/'point_ids.u64',dtype='<u8',mode='r',shape=(size,))
        pp=np.memmap(result/'predictions.i16',dtype='<i2',mode='r',shape=(size,));cc=np.memmap(result/'confidence.f32',dtype='<f4',mode='r',shape=(size,))
        for start in range(0,size,CHUNK):
            sel=mask[start:start+CHUNK].astype(bool);target=ids[start:start+CHUNK][sel];pred[target]=pp[start:start+CHUNK][sel];conf[target]=cc[start:start+CHUNK][sel]
        done+=block['core_count'];pred.flush();conf.flush();save(job/'status.json',dict(stage='predicting',points=done,total=n))
        del mask,ids,pp,cc,dataset
        emit('predict',done,n,'Block committed; halo excluded')
    counts={};valid=0;confidence_sum=0.;confidence_count=0
    for start in range(0,n,CHUNK):
        values,c=np.unique(pred[start:start+CHUNK],return_counts=True)
        for k,v in zip(values,c):counts[str(int(k))]=counts.get(str(int(k)),0)+int(v)
        valid+=int((pred[start:start+CHUNK]>=0).sum())
        probabilities=np.asarray(conf[start:start+CHUNK]);finite=np.isfinite(probabilities);confidence_sum+=float(probabilities[finite].sum(dtype='f8'));confidence_count+=int(finite.sum())
    summary=dict(schema='qal-ml-prediction/1.0',point_count=n,valid_prediction_count=valid,classes=counts,
        alignment='original point index; halo excluded',provenance={'model_sha256':p['model_sha256'],'source_fingerprint':p['source_fingerprint']},
        warning=p['warning'],accuracy=None,mean_confidence=confidence_sum/confidence_count if confidence_count else None,
        output_checksums={'predictions.i16':digest(out/'predictions.i16'),'confidence.f32':digest(out/'confidence.f32')})
    save(out/'result.json',summary)
    if p['source_kind']=='las':
        import laspy
        if digest(p['source'])!=p['source_fingerprint']:raise ValueError('Source LAS changed; export refused')
        output=job/'classified.las';temp=job/'classified.partial.las';start=0
        with laspy.open(p['source']) as reader:require_disk(job,n*reader.header.point_format.size+reader.header.offset_to_point_data)
        with laspy.open(p['source']) as reader,laspy.open(temp,mode='w',header=reader.header.copy()) as writer:
            maxclass=31 if reader.header.point_format.id<=5 else 255
            for rows in reader.chunk_iterator(CHUNK):
                canceled(job);values=pred[start:start+len(rows)];sel=values>=0
                if np.any(values[sel]>maxclass):raise ValueError('Predicted classes exceed source LAS format capacity; no truncation performed')
                labels=np.array(rows.classification);labels[sel]=values[sel];rows.classification=labels;writer.write_points(rows);start+=len(rows)
            if reader.header.evlrs:writer.write_evlrs(reader.header.evlrs)
        os.replace(temp,output)
    bars=''.join(f'<tr><td>{html.escape(k)}</td><td>{v:,}</td><td><meter min="0" max="{n}" value="{v}"></meter> {100*v/n:.2f}%</td></tr>' for k,v in counts.items())
    (out/'REPORT.html').write_text('<!doctype html><html lang="en"><meta charset="utf-8"><title>ALiS blocked prediction</title><style>body{font:17px system-ui;max-width:1000px;margin:40px auto;color:#18365c}td{padding:8px}pre{white-space:pre-wrap;overflow-wrap:anywhere}meter{width:250px}</style><h1>ALiS — blocked prediction</h1><p>All original points retained; halo excluded from final outputs. Original source labels are unchanged.</p><p><b>Prediction distribution, not accuracy:</b> no independent test labels were supplied. Class -1 means no valid prediction; the source LAS class is retained for these points.</p><table><tr><th>Class</th><th>Points</th><th>Fraction</th></tr>'+bars+'</table><h2>Provenance and confidence</h2><pre>'+html.escape(json.dumps(summary,indent=2))+'</pre><h2>Exact preparation recipe</h2><pre>'+html.escape(json.dumps(p,indent=2))+'</pre></html>',encoding='utf8')
    save(job/'status.json',dict(stage='complete',points=done,total=n));emit('complete',done,n,'Classified outputs ready; original classes unchanged.')

def main():
    ap=argparse.ArgumentParser();ap.add_argument('action',choices=['inspect','prepare','classify','reuse-geometric']);ap.add_argument('--model');ap.add_argument('--output',type=Path);ap.add_argument('--config',type=Path);ap.add_argument('--job',type=Path)
    a=ap.parse_args()
    try:
        if a.action=='inspect':save(a.output,requirements(a.model))
        elif a.action=='prepare':prepare(read(a.config),a.job)
        elif a.action=='reuse-geometric':
            from .prepared_reuse import create_prediction_job
            create_prediction_job(a.job,a.model,a.output)
        else:classify(a.job)
        return 0
    except Exception as e:
        if a.job:save(a.job/'status.json',dict(stage='canceled' if isinstance(e,InterruptedError) else 'failed',error=str(e)))
        emit('error',0,1,str(e));return 1

if __name__=='__main__':sys.exit(main())
