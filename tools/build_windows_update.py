"""Build an offline EXE updater around the unchanged verified alpha.5.21 payload."""
from pathlib import Path
import argparse, hashlib, json, subprocess, zipfile

ROOT=Path(__file__).resolve().parents[1]
ZIP_HASH='7da8c6af2fc4b365226e421b46f27020e926f3886ec491475b7f8498a24cbe4d'

def sha(path):
    with path.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--payload',type=Path,required=True)
    ap.add_argument('--out',type=Path,required=True)
    ap.add_argument('--compiler',type=Path,default=Path('C:/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe'))
    args=ap.parse_args();assert sha(args.payload)==ZIP_HASH,'Payload differs from published alpha.5.21'
    out=args.out.resolve();out.mkdir(parents=True,exist_ok=True)
    exe=out/'ALiS-0.1.0-alpha.5.21-Windows-x64-Update-Setup-r3.exe'
    refs=['System.Windows.Forms.dll','System.Drawing.dll','System.Web.Extensions.dll','System.IO.Compression.dll','System.Core.dll']
    command=[str(args.compiler),'/nologo','/target:winexe','/platform:x64','/optimize+',f'/out:{exe}',f'/win32icon:{ROOT / "packaging/assets/ALiS.ico"}',f'/resource:{args.payload.resolve()},ALiSPayload',f'/resource:{ROOT / "packaging/assets/ALiS.ico"},ALiSIcon']
    command+=['/r:'+r for r in refs]+[str(ROOT/'packaging/windows-update/UpdateSetup.cs')]
    subprocess.run(command,check=True)
    source=out/'ALiS-0.1.0-alpha.5.21-Windows-Update-Source-r3.zip'
    with zipfile.ZipFile(source,'w',zipfile.ZIP_DEFLATED) as z:
        for path in [ROOT/'packaging/windows-update/UpdateSetup.cs',ROOT/'packaging/windows-update/README.md',ROOT/'tools/tests/test_windows_update.py',Path(__file__),ROOT/'packaging/assets/ALiS.ico',ROOT/'LICENSE']:
            z.write(path,path.relative_to(ROOT).as_posix())
    metadata={'version':'0.1.0-alpha.5.21','packaging_revision':'update-r3','payload_sha256':ZIP_HASH,'signed':False,'host_required':'CloudCompare 2.13.2 x64 / Qt 5.15.2','native_plugin_changed':False,'assets':[{'name':p.name,'bytes':p.stat().st_size,'sha256':sha(p)} for p in [exe,source]]}
    (out/'ALiS-Windows-Update-r3.json').write_text(json.dumps(metadata,indent=2)+'\n',encoding='utf8')
    (out/'ALiS-Windows-Update-r3-SHA256SUMS.txt').write_text(''.join(f'{a["sha256"]}  {a["name"]}\n' for a in metadata['assets']),encoding='ascii')
    print(json.dumps(metadata,indent=2))

if __name__=='__main__':main()

