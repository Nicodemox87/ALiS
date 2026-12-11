"""Measured CPU/CUDA dispatch for persistent, bounded, feature-only jobs.

Optional CUDA never changes the feature schema or radii. CPU is the reference,
including numerical sphere boundaries and non-unique normal directions.
"""
from __future__ import annotations
from pathlib import Path
import json,os,re,shutil,tempfile,time
import numpy as np
from .geometry_cuda import CudaGeometry,schema

class GeometryDeviceExecutor:
    def __init__(self,native_runner,job,requested='auto',remaining_blocks=1,tick=None):
        if requested not in ('auto','cpu','cuda'):raise ValueError('Unknown geometry device policy')
        self.native_runner=native_runner;self.job=Path(job);self.requested=requested;self.remaining=max(1,int(remaining_blocks))
        self.gpu=None;self.decision=None;self.disabled_reason=None;self.tick=tick

    def close(self):
        if self.gpu is not None:self.gpu.close();self.gpu=None
    def __del__(self):
        try:self.close()
        except Exception:pass

    def save(self,report,folder):
        report=dict(report,requested=self.requested)
        path=Path(folder)/'device_report.json';path.write_text(json.dumps(report,indent=2),encoding='utf-8')
        (self.job/'device_profile.json').write_text(json.dumps(report,indent=2),encoding='utf-8');return report

    def native(self,p,folder,reason):
        start=time.perf_counter();self.native_runner(p,folder,self.job)
        return self.save(dict(selected='cpu',reason=reason,wall_seconds=time.perf_counter()-start),folder)

    def subset(self,p,folder,request,rows):
        """Same complete support; only requested reference queries are changed."""
        rows=np.sort(np.asarray(rows,dtype='<u4'))
        with tempfile.TemporaryDirectory(prefix='.cpu-reference-',dir=folder) as temp:
            directory=Path(temp)
            try:os.link(Path(folder)/'xyz.f64',directory/'xyz.f64')
            except OSError:shutil.copyfile(Path(folder)/'xyz.f64',directory/'xyz.f64')
            rows.tofile(directory/'query_indices.u32');reference=dict(request,directory=str(directory),query_indices_file='query_indices.u32')
            (directory/'request.json').write_text(json.dumps(reference),encoding='utf-8')
            start=time.perf_counter();self.native_runner(p,directory,self.job);wall=time.perf_counter()-start
            data=np.memmap(directory/'features.f32',dtype='<f4',mode='r',shape=(request['point_count'],len(request['features'])))
            values=np.array(data[rows]);data._mmap.close();del data
            text=(directory/'native.log').read_text(encoding='utf-8',errors='replace')
            timing=re.search(r'ALIS_TIMING (\{[^\n]+\})',text)
            return values,wall,json.loads(timing.group(1)) if timing else {},text[-4096:]

    def run(self,p,folder):
        folder=Path(folder);request=json.loads((folder/'request.json').read_text(encoding='utf-8'))
        try:schema(request['features'])
        except ValueError as error:return self.native(p,folder,str(error))
        if self.requested=='cpu' or self.disabled_reason:return self.native(p,folder,self.disabled_reason or 'CPU policy')
        if request.get('supplied') or request.get('needs_hag'):return self.native(p,folder,'Supplied attributes/terrain retained on CPU')
        n=int(request['point_count']);k=len(request['features'])
        queries=np.fromfile(folder/'query_indices.u32',dtype='<u4') if request.get('query_indices_file') else np.arange(n,dtype='u4')
        if self.requested=='auto' and len(queries)<8192:return self.native(p,folder,'Small core: avoid GPU startup/index overhead')
        # An already measured loss is respected, rather than blindly enabling CUDA.
        if self.decision=='cpu' and self.requested=='auto':return self.native(p,folder,'CPU won the complete-cost pilot')
        attempt=None;result=None;reference=None;reference_wall=0.;started=time.perf_counter()
        try:
            if self.gpu is None:self.gpu=CudaGeometry(self.job/'cuda_cache')
            first=self.decision is None
            # Sparse query pilots are NOT linearly predictive: native spatial
            # traversal amortizes over nearby queries. Measure a complete first
            # core and retain that valid CPU output if it wins.
            reference=None;reference_wall=0.;reference_log=''
            if first:
                before=time.perf_counter();self.native_runner(p,folder,self.job);reference_wall=time.perf_counter()-before
                reference=np.memmap(folder/'features.f32',dtype='<f4',mode='r',shape=(n,k))
                reference_log=(folder/'native.log').read_text(encoding='utf-8',errors='replace')[-4096:]
            attempt,flags,gpu_report=self.gpu.compute(request,folder,tick=self.tick)
            cold_seconds=self.gpu.initialization_seconds+gpu_report['wall_seconds']
            if first and self.requested=='auto' and self.remaining>=3:
                # First-call library JIT and context costs are recorded separately.
                # Measure the steady-state route, amortizing cold cost over the job.
                old=attempt;attempt,flags,gpu_report=self.gpu.compute(request,folder,tick=self.tick);old.unlink()
            if self.requested=='auto' and len(flags)>len(queries)//2:
                attempt.unlink();attempt=None;self.decision='cpu'
                if reference is not None:
                    reference._mmap.close();reference=None
                    return self.save(dict(selected='cpu',reason='Most queries need CPU numerical resolution',wall_seconds=time.perf_counter()-started),folder)
                return self.native(p,folder,'Most queries need CPU numerical resolution; avoid redundant GPU work')
            result=np.memmap(attempt,dtype='<f4',mode='r+',shape=(n,k))
            if len(flags):
                values,fallback_wall,_,_=self.subset(p,folder,request,flags);result[flags]=values
            else:fallback_wall=0.
            if first:
                count_columns=[i for i,key in enumerate(request['features']) if key.startswith('neighbor_count@')]
                for start in range(0,n,16384):
                    if self.tick:self.tick()
                    actual=np.array(result[start:start+16384]);expected=np.array(reference[start:start+16384])
                    finite=np.isfinite(expected)&np.isfinite(actual)
                    errors=np.abs(actual[finite]-expected[finite]);tolerance=2e-5*np.maximum(1,np.abs(expected[finite]))
                    if (not np.array_equal(np.isnan(actual),np.isnan(expected)) or not np.array_equal(np.isfinite(actual),np.isfinite(expected)) or np.isinf(actual).any() or np.any(errors>tolerance) or not np.array_equal(actual[:,count_columns],expected[:,count_columns],equal_nan=True)):
                        raise ArithmeticError('CUDA/reference parity failed; CPU retained for the job')
                reference._mmap.close();reference=None
                cpu_estimate=reference_wall
                cuda_estimate=gpu_report['wall_seconds']+fallback_wall+cold_seconds/self.remaining
                self.decision='cuda' if self.requested=='cuda' or cuda_estimate*1.25<cpu_estimate else 'cpu'
                calibration=dict(reference_queries=len(queries),all_support_points=n,reference_wall_seconds=reference_wall,cold_gpu_seconds=cold_seconds,measured_cpu_seconds=cpu_estimate,projected_cuda_seconds=cuda_estimate,remaining_blocks_estimate=self.remaining,parity_passed=True,count_columns_exact=True,minimum_advantage_required=1.25,reference_log_tail=reference_log)
            else:calibration=None
            result.flush();result._mmap.close();result=None
            report=dict(selected=self.decision,gpu=gpu_report,cpu_fallback_queries=len(flags),cpu_fallback_wall_seconds=fallback_wall,calibration=calibration,complete_route_wall_seconds=time.perf_counter()-started)
            if self.decision=='cpu':
                attempt.unlink();attempt=None
                if not first:self.native_runner(p,folder,self.job)
                self.close()
            else:
                os.replace(attempt,folder/'features.f32');attempt=None
            return self.save(report,folder)
        except Exception as error:
            # Never publish a partial/unvalidated GPU result. CPU uses the same
            # immutable request, full support and exact radii.
            if result is not None:result._mmap.close();result=None
            if reference is not None:reference._mmap.close();reference=None
            if attempt is not None:attempt.unlink(missing_ok=True)
            self.disabled_reason=str(error)
            self.close()
            if self.requested=='cuda':raise
            if self.tick:self.tick()
            if reference_wall>0:
                return self.save(dict(selected='cpu',reason='CUDA unavailable/unsafe: '+self.disabled_reason,wall_seconds=time.perf_counter()-started),folder)
            return self.native(p,folder,'CUDA unavailable/unsafe: '+self.disabled_reason)
