"""Read-only reuse of completed geometric cores for non-spatial ML models.

No feature calculation, source mutation, label promotion or whole-cloud matrix.
Only the ML-domain manifest is new; exact arrays are linked (or copied boundedly).
"""
from pathlib import Path
import os,shutil,tempfile
from . import preparation as p

def create_prediction_job(geometry_job,model,target):
    geometry_job=Path(geometry_job).resolve();model=Path(model).resolve();target=Path(target).resolve()
    if target.exists():raise FileExistsError('Prediction job exists; no overwrite')
    plan=p.read(geometry_job/'plan.json');prepared=p.read(geometry_job/'prepared.json')
    if not plan.get('geometry_only'):raise ValueError('Select a completed geometric preparation')
    plan_hash=p.digest(geometry_job/'plan.json')
    if plan_hash!=prepared['plan_sha256'] or prepared['point_count']!=plan['point_count']:raise ValueError('Incomplete or changed geometric preparation')
    required=p.requirements(model)
    if required['classifier_id']=='pointnet':raise ValueError('PointNet needs an explicit spatial-context compatibility check; generic scalar reuse is not sufficient')
    if required['target_domain']!='asprs_working' or required['features']!=plan['features']:raise ValueError('Model feature names/order/scales or target domain do not match these exact geometric cores')
    if not prepared['blocks'] or sum(b['core_count'] for b in prepared['blocks'])!=plan['point_count']:raise ValueError('Incomplete geometric core coverage')
    target.parent.mkdir(parents=True,exist_ok=True);entries=[];linked=0;copied=0
    with tempfile.TemporaryDirectory(prefix='.reuse-geometric-',dir=target.parent) as temp:
        stage=Path(temp)
        for entry in prepared['blocks']:
            p.canceled(geometry_job);source=geometry_job/'blocks'/entry['key'];p.verify_block(source,entry)
            folder=stage/'blocks'/entry['key'];folder.mkdir(parents=True)
            for name in ('features.f32','xy.f64','z.f64','point_ids.u64','core.u8'):
                try:os.link(source/name,folder/name);linked+=1
                except OSError:shutil.copyfile(source/name,folder/name);copied+=1
            manifest=p.read(source/'manifest.json')
            manifest.update(target_domain=required['target_domain'],labels_trusted=False,
                            metadata=dict(manifest.get('metadata',{}),reused_geometric_plan=plan_hash,geometry_features_reused=True))
            p.save(folder/'manifest.json',manifest)
            checksums=dict(entry['checksums']);checksums['manifest.json']=p.digest(folder/'manifest.json')
            reused=dict(entry,checksums=checksums);p.save(folder/'ready.json',reused);entries.append(reused)
        derived=dict(plan,**required);derived['geometry_only']=False
        derived['warning']='Existing exact geometric cores reused. Inference is not training or independent accuracy evaluation.'
        p.save(stage/'plan.json',derived)
        p.save(stage/'prepared.json',dict(plan_sha256=p.digest(stage/'plan.json'),blocks=entries,point_count=plan['point_count']))
        p.save(stage/'GEOMETRY_REUSE.json',dict(source_job=str(geometry_job),source_plan_sha256=plan_hash,
               model=str(model),model_sha256=required['model_sha256'],point_count=plan['point_count'],
               linked_payloads=linked,copied_payloads=copied,new_feature_calculation=False,source_modified=False,
               note='Payload arrays are read-only inputs. Halo is excluded by the existing ALiS prediction merger.'))
        if target.exists():raise FileExistsError('Target appeared; not replaced')
        os.rename(stage,target)
    return target
