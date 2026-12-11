"""Optional bounded CUDA geometry; CPU remains the numerical reference.

No training, sampling, radius clipping, or dense pairwise distance matrix.
Boundary/degenerate queries are explicitly returned for CPU recomputation.
"""
from __future__ import annotations
from pathlib import Path
import os,time,uuid,ctypes,site,tempfile
import numpy as np

FEATURES=('neighbor_count','linearity','planarity','sphericity','surface_variation','normal_z_absolute','roughness','z_range')
_dll_handles=[]

def configure_runtime(cache_dir,runtime_root=None):
    cache_dir=Path(cache_dir);cache_dir.mkdir(parents=True,exist_ok=True)
    os.environ['CUPY_CACHE_DIR']=str(cache_dir.resolve());os.environ['CUDA_CACHE_PATH']=str(cache_dir.resolve())
    os.environ['TEMP']=os.environ['TMP']=str(cache_dir.resolve());tempfile.tempdir=str(cache_dir.resolve())
    root=runtime_root or os.environ.get('ALIS_CUDA_RUNTIME_DIR')
    if not root:
        for candidate in [Path(__file__).resolve().parent.parent/'cuda_runtime',*(Path(p) for p in site.getsitepackages())]:
            if (candidate/'nvidia/cuda_runtime/include').is_dir():root=candidate;break
    if root:
        root=Path(root);runtime=root/'nvidia/cuda_runtime' if (root/'nvidia/cuda_runtime').is_dir() else root;nvrtc=root/'nvidia/cuda_nvrtc' if (root/'nvidia/cuda_nvrtc').is_dir() else root
        if not (runtime/'include').is_dir():raise RuntimeError('Optional CUDA runtime headers are missing')
        os.environ['CUDA_PATH']=str(runtime)
        binaries=[str(p.resolve()) for p in [nvrtc/'bin',runtime/'bin',nvrtc/'lib',runtime/'lib'] if p.is_dir()]
        os.environ['PATH']=os.pathsep.join(binaries+[os.environ.get('PATH','')])
        for path in [runtime/'bin',nvrtc/'bin',runtime/'lib',nvrtc/'lib']:
            if path.is_dir() and os.name=='nt':_dll_handles.append(os.add_dll_directory(str(path.resolve())))
        if os.name=='nt':
            for path in (nvrtc/'bin').glob('nvrtc-builtins*.dll'):_dll_handles.append(ctypes.WinDLL(str(path.resolve())))

def schema(keys):
    parsed=[]
    for key in keys:
        parts=key.split('@')
        if len(parts)!=2 or parts[0] not in FEATURES:raise ValueError('CUDA profile does not support '+key)
        radius=float(parts[1])
        if not np.isfinite(radius) or radius<=0:raise ValueError('Invalid CUDA radius')
        parsed.append((FEATURES.index(parts[0]),radius))
    radii=sorted({r for _,r in parsed})
    if not parsed or len(radii)>4 or len(set(parsed))!=len(parsed):raise ValueError('Unsupported/duplicated CUDA schema')
    return parsed,radii

class CudaGeometry:
    def __init__(self,cache_dir,runtime_root=None,max_vram_bytes=2*1024**3):
        start=time.perf_counter();configure_runtime(cache_dir,runtime_root)
        import cupy as cp
        if cp.cuda.runtime.getDeviceCount()<1:raise RuntimeError('No CUDA device')
        self.cp=cp;free,total=cp.cuda.runtime.memGetInfo()
        self.budget=int(min(max_vram_bytes,free//4,max(0,free-2*1024**3)))
        if self.budget<128*1024**2:raise MemoryError('Insufficient free VRAM after display reserve')
        self.pool=cp.cuda.MemoryPool();self.pool.set_limit(size=self.budget)
        module=cp.RawModule(code=Path(__file__).with_suffix('.cu').read_text(encoding='utf-8'),options=('--std=c++14','--fmad=false'))
        self.bounds_kernel=module.get_function('candidate_bounds');self.geometry_kernel=module.get_function('geometry_queries')
        cp.cuda.Device().synchronize()
        self.initialization_seconds=time.perf_counter()-start
        properties=cp.cuda.runtime.getDeviceProperties(cp.cuda.Device().id)
        self.device_name=properties['name'].decode() if isinstance(properties['name'],bytes) else str(properties['name'])

    def close(self):self.pool.free_all_blocks()

    def compute(self,request,folder,tick=None,pair_budget=8_000_000):
        """Return uncommitted output + exact source-context IDs requiring CPU.

        All timing includes indexing, H2D, kernels and D2H/file scatter, but the
        separately reported once-per-job initialization must also be amortized.
        """
        cp=self.cp;folder=Path(folder);parsed,radii=schema(request['features'])
        if request.get('supplied') or request.get('needs_hag') or 'hag@0' in request['features']:raise ValueError('CUDA geometry does not replace supplied fields or terrain')
        n=int(request['point_count']);k=len(parsed)
        if not 0<n<2**31 or pair_budget<100000:raise ValueError('Invalid CUDA block dimensions')
        host_budget=int(request.get('memory_bytes',1024**3))
        if n*128+64*1024**2>self.budget*.8 or n*80+64*1024**2>host_budget*.6:raise MemoryError('Block exceeds bounded CUDA index/host plan')
        origin=np.asarray(request['origin'],dtype='f8')
        if origin.shape!=(3,) or not np.isfinite(origin).all():raise ValueError('Invalid CUDA source origin')
        xyz=np.memmap(folder/'xyz.f64',dtype='<f8',mode='r',shape=(n,3))
        if (folder/'xyz.f64').stat().st_size!=n*24 or not np.isfinite(xyz).all():raise ValueError('Invalid CUDA coordinate input')
        local=np.asarray(xyz-origin,dtype='f4');del xyz
        if not np.isfinite(local).all():raise ValueError('Coordinates cannot be represented like the CPU worker')
        if request.get('query_indices_file'):
            if request['query_indices_file']!='query_indices.u32':raise ValueError('Invalid core query filename')
            queries=np.fromfile(folder/'query_indices.u32',dtype='<u4')
            if (folder/'query_indices.u32').stat().st_size!=len(queries)*4:raise ValueError('Truncated core query indices')
        else:queries=np.arange(n,dtype='u4')
        if not len(queries) or int(queries[-1])>=n or np.any(queries[1:]<=queries[:-1]):raise ValueError('Invalid/duplicated core queries')
        cell=float(radii[-1]);minimum=local.min(axis=0).astype('f8');dims=np.floor((local.max(axis=0).astype('f8')-minimum)/cell).astype('i8')+1
        if np.any(dims<=0) or np.any(dims>2**30) or int(dims[0])*int(dims[1])*int(dims[2])>=2**62:raise ValueError('CUDA sparse grid key range exceeded; use CPU')
        output=folder/('.cuda-features-'+uuid.uuid4().hex+'.f32')
        result=np.memmap(output,dtype='<f4',mode='w+',shape=(n,k));result[:]=np.nan
        started=time.perf_counter();fallback=[];launches=0
        try:
            with cp.cuda.using_allocator(self.pool.malloc):
                g_xyz=cp.asarray(local);g_cell=cp.floor((g_xyz.astype(cp.float64)-cp.asarray(minimum))/cell).astype(cp.int64)
                keys=(g_cell[:,2]*int(dims[1])+g_cell[:,1])*int(dims[0])+g_cell[:,0];del g_cell
                order=cp.argsort(keys);g_sorted=g_xyz[order];g_ids=order.astype(cp.int32)
                g_keys,g_starts,g_counts=cp.unique(keys[order],return_index=True,return_counts=True);g_starts=g_starts.astype(cp.int32);g_counts=g_counts.astype(cp.int32)
                g_queries=cp.asarray(queries,dtype=cp.int32);g_queries=g_queries[cp.argsort(keys[g_queries])];query_rows=cp.asnumpy(g_queries)
                del order,keys
                common=(g_keys,g_counts,np.int32(len(g_keys)),*(np.int32(d) for d in dims),*(np.float64(d) for d in minimum),np.float64(cell))
                g_bounds=cp.empty(len(queries),dtype=cp.int32)
                for start in range(0,len(queries),65536):
                    if tick:tick()
                    stop=min(len(queries),start+65536);self.bounds_kernel(((stop-start+127)//128,),(128,),(g_xyz,g_queries[start:stop],np.int32(stop-start),*common,np.float64(cell),g_bounds[start:stop]))
                bounds=cp.asnumpy(g_bounds);del g_bounds
                setup_seconds=time.perf_counter()-started;g_radii=cp.asarray(radii,dtype=cp.float64)
                r_index=cp.asarray([radii.index(r) for _,r in parsed],dtype=cp.int32);f_index=cp.asarray([f for f,_ in parsed],dtype=cp.int32)
                start=0
                while start<len(queries):
                    if tick:tick()
                    free,_=cp.cuda.runtime.memGetInfo()
                    if free<512*1024**2:raise MemoryError('VRAM pressure; CPU fallback required')
                    maximum=max(1,int(bounds[start:min(len(queries),start+8192)].max()))
                    batch=max(1,min(8192,pair_budget//(maximum*len(radii)),len(queries)-start));stop=start+batch
                    g_output=cp.empty((batch,len(radii),8),dtype=cp.float32);g_flags=cp.zeros(batch,dtype=cp.int32)
                    self.geometry_kernel(((batch*len(radii)+127)//128,),(128,),(g_xyz,g_sorted,g_ids,g_keys,g_starts,g_counts,np.int32(len(g_keys)),*(np.int32(d) for d in dims),*(np.float64(d) for d in minimum),np.float64(cell),g_queries[start:stop],np.int32(batch),g_radii,np.int32(len(radii)),g_output,g_flags))
                    chosen=cp.asnumpy(g_output[:,r_index,f_index]);flags=cp.asnumpy(g_flags)
                    if np.isinf(chosen).any():raise ArithmeticError('Nonfinite CUDA output; CPU fallback required')
                    result[query_rows[start:stop]]=chosen
                    if flags.any():fallback.append(query_rows[start:stop][flags!=0])
                    del g_output,g_flags;start=stop;launches+=1
                cp.cuda.Device().synchronize()
                peak_pool=self.pool.total_bytes()
            result.flush();result._mmap.close();result=None
            fallback_rows=np.sort(np.concatenate(fallback).astype('u4')) if fallback else np.empty(0,dtype='u4')
            return output,fallback_rows,dict(device='cuda',gpu=self.device_name,support_points=n,core_queries=len(queries),conservative_candidate_pairs=int(bounds.astype('i8').sum())*len(radii),index_and_transfer_seconds=setup_seconds,wall_seconds=time.perf_counter()-started,initialization_seconds=self.initialization_seconds,vram_pool_peak_bytes=peak_pool,vram_pool_ceiling_bytes=self.budget,kernel_launches=launches,cpu_boundary_or_degenerate_queries=len(fallback_rows),exact_radii=True,neighbours_truncated=False)
        except Exception:
            if result is not None:result._mmap.close();result=None
            output.unlink(missing_ok=True)
            raise
