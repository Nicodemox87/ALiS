"""Explicit XYZ-context adapters; never reinterpret scalar features as PointNet.

Training labels are copied ONLY for IDs already in a verified manual-reference
bundle. Other ROI points supply unlabelled neighbourhood geometry, not targets.
Prediction reuses immutable complete geometry blocks with a sufficient halo.
"""
from pathlib import Path
import os, shutil, tempfile
import numpy as np
from . import preparation as p
from .pointnet import INPUT_NAMES
from .dataset import load_dataset


def _completed(root):
    root=Path(root).resolve()
    plan=p.read(root/'plan.json');ready=p.read(root/'prepared.json')
    sha=p.digest(root/'plan.json')
    if not plan.get('geometry_only') or ready['plan_sha256']!=sha or ready['point_count']!=plan['point_count']:
        raise ValueError('Complete unchanged geometric preparation required')
    if sum(b['core_count'] for b in ready['blocks'])!=plan['point_count']:
        raise ValueError('Incomplete core coverage')
    return root,plan,ready,sha


def _link(source,target):
    try:os.link(source,target)
    except OSError:shutil.copyfile(source,target)


def _xyz_features(folder,n,chunk_size=100000):
    xy=np.memmap(folder/'xy.f64',dtype='<f8',mode='r',shape=(n,2))
    z=np.memmap(folder/'z.f64',dtype='<f8',mode='r',shape=(n,))
    try:
        origin=np.r_[np.min(xy,axis=0),np.min(z)]
        with (folder/'features.f32').open('wb') as stream:
            for start in range(0,n,chunk_size):
                xyz=np.column_stack((xy[start:start+chunk_size],z[start:start+chunk_size]))
                if not np.isfinite(xyz).all():raise ValueError('Nonfinite PointNet context')
                (xyz-origin).astype('<f4').tofile(stream)
    finally:xy._mmap.close();z._mmap.close()


def create_prediction_job(geometry_job,model,target):
    root,plan,ready,sha=_completed(geometry_job)
    target=Path(target).resolve()
    if target.exists():raise FileExistsError('Prediction target exists; no overwrite')
    required=p.requirements(model)
    radius=required['pointnet_radius']
    if required['classifier_id']!='pointnet' or required['features']!=list(INPUT_NAMES):
        raise ValueError('A raw XYZ PointNet model is required')
    if required['target_domain']!='asprs_working' or not np.isfinite(radius) or radius<=0:
        raise ValueError('Invalid PointNet requirements')
    if float(plan.get('halo_m',plan.get('halo',0)))<radius:
        raise ValueError('Geometric context halo is smaller than the PointNet radius')
    target.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='.pointnet-reuse-',dir=target.parent) as temp:
        stage=Path(temp);entries=[]
        for entry in ready['blocks']:
            p.canceled(root);source=root/'blocks'/entry['key'];p.verify_block(source,entry)
            folder=stage/'blocks'/entry['key'];folder.mkdir(parents=True)
            for name in ('xy.f64','z.f64','point_ids.u64','core.u8'):_link(source/name,folder/name)
            _xyz_features(folder,int(entry['context_count']))
            p.save(folder/'manifest.json',dict(schema='qal-ml-dataset/1.0',
                point_count=entry['context_count'],feature_count=3,feature_names=list(INPUT_NAMES),
                labels_trusted=False,target_domain=required['target_domain'],metadata={
                    'source_geometric_plan_sha256':sha,'context_radius_m':radius,
                    'raw_xyz_context':True,'label_dependent_features':False}))
            derived=dict(entry,checksums=p.block_checksums(folder));p.save(folder/'ready.json',derived);entries.append(derived)
        derived=dict(plan,**required);derived['geometry_only']=False
        derived['warning']='PointNet raw XYZ inference. Existing geometric core ownership and full-radius halo reused; no scalar reinterpretation or accuracy claim.'
        p.save(stage/'plan.json',derived)
        p.save(stage/'prepared.json',dict(plan_sha256=p.digest(stage/'plan.json'),blocks=entries,point_count=plan['point_count']))
        p.save(stage/'POINTNET_REUSE.json',dict(source_job=str(root),source_plan_sha256=sha,
            radius_m=radius,halo_m=float(plan.get('halo_m',plan.get('halo',0))),
            raw_xyz=True,new_geometric_feature_calculation=False,source_modified=False))
        if target.exists():raise FileExistsError('Target appeared; preserved')
        os.rename(stage,target)
    return target


def create_training_context(geometry_job,manual_bundle,target,*,radius_m=.5,chunk_size=100000):
    root,plan,ready,sha=_completed(geometry_job)
    target=Path(target).resolve()
    if target.exists():raise FileExistsError('Training target exists; no overwrite')
    if not np.isfinite(radius_m) or radius_m<=0 or chunk_size<1 or chunk_size>1000000:
        raise ValueError('Invalid context radius or chunk size')
    manual=load_dataset(manual_bundle)
    if not manual.labels_trusted or manual.point_ids is None or manual.labels is None:
        raise ValueError('Verified ID-aligned manual reference bundle required')
    if manual.metadata.get('geometric_plan_sha256')!=sha or manual.metadata.get('manual_reference_verified') is not True:
        raise ValueError('Reference belongs to a different geometry or is not verified')
    if manual.trusted_mask is not None and not np.all(manual.trusted_mask):
        raise ValueError('Manual reference bundle must contain only trusted rows')
    order=np.argsort(manual.point_ids);ids=np.asarray(manual.point_ids)[order]
    labels=np.asarray(manual.labels)[order]
    if len(np.unique(ids))!=len(ids):raise ValueError('Duplicate manual target IDs')
    ref_xyz=np.column_stack((manual.xy,manual.z));lo=ref_xyz.min(axis=0)-radius_m;hi=ref_xyz.max(axis=0)+radius_m
    target.parent.mkdir(parents=True,exist_ok=True);n=0;trusted_count=0;trusted_ids=[]
    with tempfile.TemporaryDirectory(prefix='.pointnet-training-',dir=target.parent) as temp:
        stage=Path(temp)
        streams={name:(stage/name).open('wb') for name in ('xy.f64','z.f64','point_ids.u64','labels.u8','trusted.u8')}
        try:
            for entry in ready['blocks']:
                bounds=entry.get('bounds')
                if bounds and (bounds[2]<lo[0] or bounds[0]>hi[0] or bounds[3]<lo[1] or bounds[1]>hi[1]):continue
                folder=root/'blocks'/entry['key'];p.canceled(root);p.verify_block(folder,entry)
                size=int(entry['context_count'])
                arrays=[np.memmap(folder/name,dtype=dtype,mode='r',shape=shape) for name,dtype,shape in
                    [('xy.f64','<f8',(size,2)),('z.f64','<f8',(size,)),('point_ids.u64','<u8',(size,)),('core.u8','u1',(size,))]]
                xy,z,point_ids,core=arrays
                try:
                    for start in range(0,size,chunk_size):
                        stop=min(size,start+chunk_size);xyz=np.column_stack((xy[start:stop],z[start:stop]))
                        take=np.flatnonzero((core[start:stop]!=0)&np.all((xyz>=lo)&(xyz<=hi),axis=1))
                        if not len(take):continue
                        chosen=np.asarray(point_ids[start:stop][take]);where=np.searchsorted(ids,chosen)
                        match=(where<len(ids))&(ids[np.minimum(where,len(ids)-1)]==chosen)
                        codes=np.zeros(len(take),dtype='u1');codes[match]=labels[where[match]]
                        xyz[take,:2].astype('<f8').tofile(streams['xy.f64']);xyz[take,2].astype('<f8').tofile(streams['z.f64'])
                        chosen.astype('<u8').tofile(streams['point_ids.u64']);codes.tofile(streams['labels.u8']);match.astype('u1').tofile(streams['trusted.u8'])
                        trusted_ids.append(chosen[match]);trusted_count+=int(match.sum());n+=len(take)
                finally:
                    for array in arrays:array._mmap.close()
        finally:
            for stream in streams.values():stream.close()
        if trusted_count!=len(ids) or not np.array_equal(np.sort(np.concatenate(trusted_ids)),ids):
            raise ValueError('PointNet context lost or duplicated manual target IDs')
        _xyz_features(stage,n,chunk_size)
        p.save(stage/'manifest.json',dict(schema='qal-ml-dataset/1.0',point_count=n,feature_count=3,
            feature_names=list(INPUT_NAMES),target_domain='asprs_working',labels_trusted=True,
            label_source='Same verified manual target IDs as scalar-model training; unlabelled full-density ROI context',
            metadata=dict(manual.metadata,pointnet_context_radius_m=radius_m,context_rows=n,
                trusted_rows=trusted_count,unlabelled_context_rows=n-trusted_count,
                reference_bundle=str(Path(manual_bundle).resolve()),
                feature_processing={'raw_xyz':True,'label_dependent_features':False})))
        if target.exists():raise FileExistsError('Target appeared; preserved')
        os.rename(stage,target)
    return target
