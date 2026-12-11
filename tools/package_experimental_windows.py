"""Package the local experimental source/binaries, without surveys or runtimes.
Build the same checked updater with version/hash substitutions, not a bypass.
"""
import argparse,hashlib,json,subprocess,zipfile,os
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def sha(path):
    with Path(path).open('rb') as s:return hashlib.file_digest(s,'sha256').hexdigest()
def dump(path,value):Path(path).write_text(json.dumps(value,indent=2)+'\n',encoding='utf8')
def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--build',type=Path,required=True);ap.add_argument('--host',type=Path,required=True);ap.add_argument('--out',type=Path,required=True);args=ap.parse_args()
    version=json.loads((ROOT/'plugin/info.json').read_text(encoding='utf8'))['version'];assert version=='0.1.0-alpha.5.27'
    assert version in (ROOT/'plugin/include/ReleaseVersion.h').read_text()
    out=args.out.resolve();out.mkdir(parents=True,exist_ok=True)
    payload={'plugins/ALIS_PLUGIN.dll':args.build/'ALIS_PLUGIN.dll','ALiS_prepare_block.exe':args.build/'ALiS_prepare_block.exe','platforms/qminimal.dll':args.host/'platforms/qminimal.dll'}
    for path in (ROOT/'plugin/worker').rglob('*'):
        rel=path.relative_to(ROOT/'plugin/worker')
        if path.is_file() and not any(p in ['tests','__pycache__'] for p in rel.parts) and path.suffix.lower() in ['.py','.md','.txt','.json','.ps1','.cu','.js','.css','.html','.svg','.png']:payload['worker/ALiS/'+rel.as_posix()]=path
    for name in ['setup_cpu_runtime.ps1','setup_cuda_runtime.ps1','verify_cuda_runtime.py']:payload['worker/ALiS/'+name]=ROOT/'tools'/name
    for name in ['LICENSE','THIRD_PARTY_NOTICES.md','TESTING_NOTICE.txt']:payload['doc/ALiS/'+name]=ROOT/name
    payload['doc/ALiS/RELEASE_ALPHA527_EXPERIMENTAL.md']=ROOT/'docs/RELEASE_ALPHA527_EXPERIMENTAL.md'
    for directory in ['third_party/qCSF','third_party/qt']:
        for path in (ROOT/directory).rglob('*'):
            if path.is_file() and path.suffix.lower() in ['.md','.txt']:payload['doc/ALiS/'+path.relative_to(ROOT).as_posix()]=path
    assert all(p.is_file() for p in payload.values())
    manifest=[dict(path=name,bytes=p.stat().st_size,sha256=sha(p)) for name,p in sorted(payload.items())]
    package=out/f'ALiS-{version}-Windows-x64-Experimental-Payload.zip'
    with zipfile.ZipFile(package,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for name,path in sorted(payload.items()):z.write(path,'payload/'+name)
        z.writestr('PAYLOAD_SHA256.json',json.dumps(manifest,indent=2))
        z.writestr('INSTALL.txt','Experimental payload for the matching updater only. Preserve your projects and install through the checked EXE. Existing CloudCompare 2.13.2 x64 / Qt 5.15.2 and a separately configured Python runtime are required. No macOS or Qt6 compatibility. See RELEASE_ALPHA527_EXPERIMENTAL.md.\n')
    setup=(ROOT/'packaging/windows-update/UpdateSetup.cs').read_text(encoding='utf8')
    setup=setup.replace('5.21','5.27').replace('521','527').replace('7da8c6af2fc4b365226e421b46f27020e926f3886ec491475b7f8498a24cbe4d',sha(package)).replace('d58b60bc15887e30f8d905f16d15234b22c68093341e7190944e50d5e8e218f9',sha(args.build/'ALIS_PLUGIN.dll'))
    setup=setup.replace('ALiS 5.27 - Installazione','ALiS 5.27 SPERIMENTALE - Installazione').replace('Aggiorna il plugin alla 5.27','Aggiorna il plugin alla 5.27 SPERIMENTALE')
    generated=out/'UpdateSetup527.cs';generated.write_text(setup,encoding='utf8')
    exe=out/f'ALiS-{version}-Windows-x64-Experimental-Setup-r3.exe';compiler=Path('C:/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe')
    refs=['System.Windows.Forms.dll','System.Drawing.dll','System.Web.Extensions.dll','System.IO.Compression.dll','System.Core.dll']
    subprocess.run([str(compiler),'/nologo','/target:winexe','/platform:x64','/optimize+',f'/out:{exe}',f'/win32icon:{ROOT/"packaging/assets/ALiS.ico"}',f'/resource:{package},ALiSPayload',f'/resource:{ROOT/"packaging/assets/ALiS.ico"},ALiSIcon',*['/r:'+r for r in refs],str(generated)],check=True)
    names=subprocess.check_output(['git','ls-files','--cached','--others','--exclude-standard'],cwd=ROOT,text=True).splitlines();source=out/f'ALiS-{version}-Windows-Experimental-Source.zip';source_records=[]
    with zipfile.ZipFile(source,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for name in sorted(set(names)):
            rel=Path(name);path=ROOT/rel
            if not path.is_file() or rel.parts[0] in ['downloads','.git'] or any(p in ['stage','__pycache__','build','output','.venv'] for p in rel.parts):continue
            if rel.parts[0] not in ['plugin','profiles','tools','third_party','docs','packaging'] and len(rel.parts)>1:continue
            if path.suffix.lower() in ['.las','.laz','.bin','.joblib','.pyc','.pdb','.dll','.exe','.zip','.pkg']:continue
            if 'macos' in rel.parts:continue
            z.write(path,name);source_records.append(dict(path=name,sha256=sha(path)))
        z.write(generated,'packaging/windows-update/GeneratedUpdateSetup527.cs')
        z.writestr('EXPERIMENTAL_SOURCE_NOTICE.txt','Corresponding working source snapshot for the attached Windows alpha.5.27 experimental binaries. The historical 5.21 tag is not this source. Build as a plugin in the official CloudCompare v2.13.2 / Qt5.15.2 source tree with ALIS_BUILD_TESTS enabled; optional Python/CUDA dependencies are separate. No private survey data or models included.\n')
        z.writestr('SOURCE_SHA256.json',json.dumps(source_records,indent=2))
    products=[exe,package,source];metadata=dict(version=version,experimental=True,prerelease=True,packaging_revision='update-r3',signed=False,host_required='CloudCompare 2.13.2 x64 / Qt5.15.2',native_plugin_sha256=sha(args.build/'ALIS_PLUGIN.dll'),block_worker_sha256=sha(args.build/'ALiS_prepare_block.exe'),payload_files=manifest,source_files=source_records,validation_file='VALIDATION.json',clean_machine_acceptance=False,assets=[dict(name=p.name,bytes=p.stat().st_size,sha256=sha(p)) for p in products])
    dump(out/'ALiS-Experimental-Windows.json',metadata)
    (out/'ALiS-Experimental-SHA256SUMS.txt').write_text(''.join(f'{sha(p)}  {p.name}\n' for p in products),encoding='ascii')
    print(json.dumps({k:metadata[k] for k in ['version','experimental','native_plugin_sha256','block_worker_sha256','assets']}),flush=True)
if __name__=='__main__':main()

