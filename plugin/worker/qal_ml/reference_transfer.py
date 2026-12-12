"""Transfer only uniquely coincident manual reference labels to geometric cores.

Descriptors always come from the target cloud's complete support, never from
the differently sampled manual reference. This is training input, not a new
prediction or an accuracy result. No nearest-surface extrapolation is allowed.
"""
from pathlib import Path
import json,os,tempfile
import numpy as np
from scipy.spatial import cKDTree
from . import preparation as p

def unique_matches(tree,queries,tolerance):
    """Accept exactly one reference within the explicit quantization allowance.

    Even coincident duplicates with identical labels are excluded conservatively.
    k=2 is sufficient to detect any non-unique match, irrespective of label.
    """
    distances,indices=tree.query(queries,k=2,distance_upper_bound=tolerance,workers=1)
    valid=np.isfinite(distances[:,0])&~np.isfinite(distances[:,1])
    return valid,indices[:,0],distances[:,0]

def create_training_bundle(geometry_job,reference_xyz,reference_labels,target,*,
                           tolerance_m,reference_provenance,chunk_size=100000):
    root=Path(geometry_job).resolve();target=Path(target).resolve()
    if target.exists():raise FileExistsError('Training target exists; no overwrite')
    xyz=np.asarray(reference_xyz,dtype='<f8');labels=np.asarray(reference_labels)
    if xyz.ndim!=2 or xyz.shape[1]!=3 or labels.shape!=(len(xyz),):raise ValueError('Reference XYZ/label shape mismatch')
    if not len(xyz) or not np.isfinite(xyz).all() or labels.dtype.kind not in 'ui' or np.any(labels<1) or np.any(labels>255):raise ValueError('Invalid or unclassified manual reference')
    if not 0<tolerance_m<=.01:raise ValueError('Explicit coincidence tolerance must be positive and at most 1 cm; no label extrapolation')
    if not 1<=chunk_size<=1000000:raise ValueError('Use bounded chunks')
    if reference_provenance.get('manual_reference_verified') is not True:raise ValueError('Verified manual reference provenance required')
    plan=p.read(root/'plan.json');prepared=p.read(root/'prepared.json');digest=p.digest(root/'plan.json')
    if not plan.get('geometry_only') or prepared['plan_sha256']!=digest or prepared['point_count']!=plan['point_count']:raise ValueError('Complete unchanged geometric preparation required')
    if sum(e['core_count'] for e in prepared['blocks'])!=plan['point_count']:raise ValueError('Incomplete core coverage')
    names=plan['features'];width=len(names);tree=cKDTree(xyz);lo=xyz.min(axis=0)-tolerance_m;hi=xyz.max(axis=0)+tolerance_m
    target.parent.mkdir(parents=True,exist_ok=True);matched=0;counts=np.zeros(256,dtype=np.int64);max_error=0.;last_ids=[];reference_ids=[];verified_blocks=0
    with tempfile.TemporaryDirectory(prefix='.reference-transfer-',dir=target.parent) as temp:
        stage=Path(temp)
        file_names=['features.f32','xy.f64','z.f64','labels.u8','trusted.u8','point_ids.u64','reference_rows.u64','match_distance.f32']
        handles={name:(stage/name).open('wb') for name in file_names}
        try:
            for entry in prepared['blocks']:
                bounds=entry.get('bounds')
                if bounds and (bounds[2]<lo[0] or bounds[0]>hi[0] or bounds[3]<lo[1] or bounds[1]>hi[1]):continue
                p.canceled(root);folder=root/'blocks'/entry['key'];p.verify_block(folder,entry)
                verified_blocks+=1
                n=int(entry['context_count'])
                xy=np.memmap(folder/'xy.f64',dtype='<f8',mode='r',shape=(n,2));z=np.memmap(folder/'z.f64',dtype='<f8',mode='r',shape=(n,))
                ids=np.memmap(folder/'point_ids.u64',dtype='<u8',mode='r',shape=(n,));core=np.memmap(folder/'core.u8',dtype='u1',mode='r',shape=(n,))
                features=np.memmap(folder/'features.f32',dtype='<f4',mode='r',shape=(n,width))
                try:
                    for start in range(0,n,chunk_size):
                        stop=min(n,start+chunk_size);points=np.column_stack((xy[start:stop],z[start:stop]))
                        select=(core[start:stop]!=0)&np.all((points>=lo)&(points<=hi),axis=1)
                        rows=np.flatnonzero(select)
                        if not len(rows):continue
                        valid,reference,distance=unique_matches(tree,points[rows],tolerance_m)
                        rows=rows[valid];reference=reference[valid];distance=distance[valid]
                        if not len(rows):continue
                        take=start+rows;codes=labels[reference].astype('u1');point_ids=np.array(ids[take],dtype='<u8')
                        if np.any(point_ids>=plan['point_count']):raise ValueError('Core ID outside the target source range')
                        features[take].astype('<f4').tofile(handles['features.f32']);points[rows,:2].astype('<f8').tofile(handles['xy.f64']);points[rows,2].astype('<f8').tofile(handles['z.f64'])
                        codes.tofile(handles['labels.u8']);np.ones(len(rows),dtype='u1').tofile(handles['trusted.u8']);point_ids.tofile(handles['point_ids.u64'])
                        reference.astype('<u8').tofile(handles['reference_rows.u64']);distance.astype('<f4').tofile(handles['match_distance.f32'])
                        last_ids.append(point_ids);reference_ids.append(reference);matched+=len(rows);counts+=np.bincount(codes,minlength=256);max_error=max(max_error,float(distance.max()))
                        if matched>len(xyz):raise ValueError('Reference labels would transfer to multiple target points')
                finally:
                    for array in (xy,z,ids,core,features):array._mmap.close()
            if not matched:raise ValueError('No uniquely coincident reference points; do not train')
            all_ids=np.concatenate(last_ids)
            if len(np.unique(all_ids))!=matched:raise ValueError('Duplicate target core IDs; refusing trusted training bundle')
            if len(np.unique(np.concatenate(reference_ids)))!=matched:raise ValueError('Reference rows are not one-to-one; refusing label extrapolation')
        finally:
            for stream in handles.values():stream.close()
        metadata=dict(reference_provenance,geometry_job=str(root),geometric_plan_sha256=digest,feature_support='Complete target working-cloud support, not manual-cloud density',
                      feature_processing={'radii_m':sorted(set(p.feature_radius(name) for name in names)),'label_dependent_features':False},
                      manual_match={'method':'Exactly one reference within quantization allowance; no label extrapolation','tolerance_m':tolerance_m,'maximum_distance_m':max_error,'matched_rows':matched,'reference_rows':len(xyz),'nonunique_matches':'excluded'},
                      class_counts={str(i):int(v) for i,v in enumerate(counts) if v},verified_input_blocks=verified_blocks,new_predictions=False,validation_performed=False)
        p.save(stage/'manifest.json',dict(schema='qal-ml-dataset/1.0',point_count=matched,feature_count=width,feature_names=names,target_domain='asprs_working',labels_trusted=True,label_source='Verified manual reference, unique geometric coincidence only',metadata=metadata))
        if target.exists():raise FileExistsError('Target appeared; preserved')
        os.rename(stage,target)
    return target
