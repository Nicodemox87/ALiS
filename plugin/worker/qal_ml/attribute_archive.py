"""Publish prepared geometric cores as the native persistent attribute archive.

No model or classification. Source row IDs and all halo support remain immutable;
only core results are published. Atomic new target; existing archives never replaced.
"""
from pathlib import Path
import hashlib,json,os,struct,tempfile,uuid
import numpy as np
from . import preparation as p

def publish(job,target,batch_rows=32768):
    job=Path(job);target=Path(target).resolve()
    if target.exists():raise FileExistsError('Attribute archive already exists; preserve it')
    plan=p.read(job/'plan.json');prepared=p.read(job/'prepared.json');index=p.read(job/'index/complete.json')
    if not plan.get('geometry_only'):raise ValueError('Only explicit geometric feature jobs can become this attribute archive')
    if p.digest(job/'plan.json')!=prepared['plan_sha256']:raise ValueError('Prepared plan changed')
    n=int(plan['point_count']);keys=plan['features'];geometry=index.get('geometry_identity')
    if not 0<n<=np.iinfo('u4').max or prepared['point_count']!=n:raise ValueError('Unsupported or incomplete source row-ID coverage')
    if not geometry or len(geometry.get('sha256',''))!=64:raise ValueError('Missing ordered source geometry identity; re-index into a new job folder')
    if not 1<=batch_rows<=65536:raise ValueError('Invalid bounded publication batch')
    source=p.Source(plan['source'],keys,False)
    if source.fingerprint!=plan['source_fingerprint'] or source.n!=n:raise ValueError('Source changed since geometric preparation')
    if source.kind=='snapshot' and source.meta.get('coordinate_sha256') and geometry['sha256']!=source.meta['coordinate_sha256']:
        raise ValueError('Snapshot coordinate/order identity differs from indexed geometry')
    source_files=[source.path] if source.kind=='las' else [source.data_path,source.metadata_path]
    source_stats=[(f.stat().st_size,f.stat().st_mtime_ns) for f in source_files]
    if p.available_memory()<2*1024**3:raise MemoryError('Insufficient free RAM for safe attribute publication; prepared blocks retained')
    config=dict(engine='alis-geometric-native-v1',point_count=n,features=keys,
                radii=sorted({p.feature_radius(k) for k in keys}),halo_m=plan['halo_m'],block_m=plan['block_m'],
                coordinate_sha256=geometry['sha256'],source_geometry=geometry,
                source_fingerprint=plan['source_fingerprint'],source=plan['source'],
                prepared_plan_sha256=prepared['plan_sha256'])
    identity_config=json.dumps(config,sort_keys=True,separators=(',',':'))
    identity=hashlib.sha256(identity_config.encode()).hexdigest()
    job_id=str(uuid.uuid5(uuid.NAMESPACE_URL,'alis-attributes:'+identity))
    target.parent.mkdir(parents=True,exist_ok=True)
    # At most 512 MiB mapped bitmap for the format's entire uint32 ID domain;
    # publication arrays otherwise depend only on bounded native context/batches.
    required=n*(4+4*len(keys))+(n+7)//8
    p.require_disk(target.parent,required)
    total=0;cells=[];entries={}
    with tempfile.TemporaryDirectory(prefix='.attribute-publish-',dir=target.parent) as temp:
        stage=Path(temp);bitmap=stage/'coverage.tmp'
        seen=np.memmap(bitmap,dtype='u1',mode='w+',shape=((n+7)//8,));seen[:]=0
        try:
            for block_number,entry in enumerate(prepared['blocks'],1):
                p.canceled(job);folder=job/'blocks'/entry['key'];p.verify_block(folder,entry)
                size=int(entry['context_count'])
                if size>int(plan['max_context_points']):raise ValueError('Prepared context exceeds the recorded bounded plan')
                ids=np.memmap(folder/'point_ids.u64',dtype='<u8',mode='r',shape=(size,))
                core=np.memmap(folder/'core.u8',dtype='u1',mode='r',shape=(size,))
                values=np.memmap(folder/'features.f32',dtype='<f4',mode='r',shape=(size,len(keys)))
                positions=np.flatnonzero(core)
                if len(positions)!=entry['core_count'] or not len(positions):raise ValueError('Invalid prepared core membership')
                positions=positions[np.argsort(ids[positions],kind='stable')]
                name=f'B{block_number:04d}';filename=f'{job_id}_{name}.alsf';path=stage/filename
                meta=dict(identity=identity,block=name,features=keys)
                header=json.dumps(meta,separators=(',',':'),ensure_ascii=False).encode('utf-8')
                if len(header)>65536:raise ValueError('Attribute schema exceeds native bounded header allowance; prepared blocks retained')
                digest=hashlib.sha256();last=-1
                with path.open('wb') as out:
                    raw=b'ALISF02'+struct.pack('<I',len(header))+header+struct.pack('<II',len(positions),len(keys));out.write(raw);digest.update(raw)
                    start=0
                    while start<len(positions):
                        p.canceled(job);free=p.available_memory()
                        if free<2*1024**3:raise MemoryError('RAM pressure during attribute publication; prepared blocks retained')
                        batch=min(batch_rows,max(1,int(min(64*1024**2,free*.05)/(32+12*len(keys)))))
                        chosen=positions[start:start+batch];rows=np.asarray(ids[chosen])
                        if int(rows[0])<=last or int(rows[-1])>=n or np.any(rows[1:]<=rows[:-1]):raise ValueError('Invalid/duplicated source IDs within core')
                        byte=(rows>>3).astype(np.intp);bits=np.left_shift(np.uint8(1),(rows&7).astype('u1'))
                        if np.any(np.asarray(seen[byte])&bits):raise ValueError('Overlapping core IDs across blocks; source remains untouched')
                        np.bitwise_or.at(seen,byte,bits)
                        selected=np.asarray(values[chosen],dtype='<f4')
                        if np.isinf(selected).any():raise ValueError('Infinite published attribute')
                        records=np.empty(len(rows),dtype=[('id','<u4'),('values','<f4',(len(keys),))]);records['id']=rows;records['values']=selected
                        raw=records.tobytes();out.write(raw);digest.update(raw);total+=len(rows);last=int(rows[-1]);start+=len(chosen)
                del values,core,ids
                entries[name]=dict(points=len(positions),checkpoint=str(target/filename),sha256=digest.hexdigest())
                cells.append(dict(id=name,selected=True,status='Completed',core_points=len(positions),file=str(target/filename),bounds=entry['bounds'],seconds=None))
            if total!=n:raise ValueError('Missing source IDs; publication refused')
            if source_stats!=[(f.stat().st_size,f.stat().st_mtime_ns) for f in source_files]:raise ValueError('Source changed during attribute publication')
            ledger=dict(schema=3,disk_only=True,job_id=job_id,identity=identity,point_count=n,config=config,
                        feature_keys=keys,blocks=entries,selection=list(range(len(cells))),checkpoint_folder=str(target))
            manifest=dict(schema='alis-spatial-blocks-2',identity=identity,source_name=Path(plan['source']).name,
                          source_points=n,config=config,blocks=cells,progress=ledger,storage='persistent_attributes',identity_config_utf8=identity_config)
            p.save(stage/'blocks.json',manifest);p.save(stage/'disk_features.json',ledger)
            p.save(stage/'ATTRIBUTE_ARCHIVE_AUDIT.json',dict(passed=True,source_points=n,unique_rows=total,duplicates=0,missing=0,
                   fields=len(keys),geometry_identity=geometry,source_fingerprint=plan['source_fingerprint'],
                   source_unmodified=True,publication_batch_rows=batch_rows,prepared_job=str(job.resolve())))
        finally:
            seen.flush();del seen
        bitmap.unlink()  # Owned temporary bitmap only; never a source/checkpoint.
        # Rename while TemporaryDirectory still owns the old path; it will not
        # remove the published directory. Existing targets are refused above.
        if target.exists():raise FileExistsError('Target appeared during publication; not replaced')
        os.rename(stage,target)
    return target
