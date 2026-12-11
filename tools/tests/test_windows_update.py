"""Exercise the REAL offline updater EXE against isolated Windows fixtures.

Set ALIS_UPDATE_EXE, ALIS_UPDATE_WORK, ALIS_UPDATE_PAYLOAD, ALIS_OLD_ZIP.
No Program Files target, elevated process, production registry write or host kill.
"""
from pathlib import Path
import ctypes
from ctypes import wintypes
import hashlib
import json
import os
import shutil
import struct
import subprocess
import tempfile
import unittest
import zipfile

def digest(path):
    with path.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()

@unittest.skipUnless(os.name=='nt' and os.environ.get('ALIS_UPDATE_EXE'),'Windows updater fixture test requires EXE')
class UpdaterTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.exe=Path(os.environ['ALIS_UPDATE_EXE']).resolve()
        cls.work=Path(os.environ['ALIS_UPDATE_WORK']).resolve();cls.work.mkdir(parents=True,exist_ok=True)
        cls.host=Path(os.environ.get('ALIS_UPDATE_HOST','C:/Program Files/CloudCompare'))
        with zipfile.ZipFile(os.environ['ALIS_UPDATE_PAYLOAD']) as archive:
            cls.manifest=json.loads(archive.read('PAYLOAD_SHA256.json'))
        with zipfile.ZipFile(os.environ['ALIS_OLD_ZIP']) as archive:
            cls.old_dll=archive.read('plugins/ALIS_PLUGIN.dll')

    def setUp(self):
        self.root=Path(tempfile.mkdtemp(prefix='case-',dir=self.work))
        self.target=self.root/"Installazione con spazi e l'apostrofo";self.target.mkdir()
        for name in ['CloudCompare.exe','Qt5Core.dll']:
            shutil.copy2(self.host/name,self.target/name)
        (self.target/'CHANGELOG.md').write_text('CloudCompare\n\nv2.13.2 (Kharkiv)\n',encoding='utf8')
        (self.target/'plugins').mkdir();(self.target/'worker/ALiS').mkdir(parents=True)
        (self.target/'plugins/ALIS_PLUGIN.dll').write_bytes(self.old_dll)
        (self.target/'ALiS_prepare_block.exe').write_bytes(b'previous worker - retain in backup')
        (self.target/'worker/ALiS/user-note.txt').write_bytes(b'custom user file')
        for name in ['original.las','project.bin','model.joblib','plugins/ThirdParty.dll']:
            (self.target/name).write_bytes(('DO NOT MODIFY '+name).encode())
        self.before=self.snapshot()

    def snapshot(self):
        return {p.relative_to(self.target).as_posix():digest(p) for p in self.target.rglob('*') if p.is_file() and 'ALiS-Backups' not in p.parts}

    def run_installer(self,target=None,exe=None,extra=()):
        log=self.root/('install-'+next(tempfile._get_candidate_names())+'.log')
        result=subprocess.run([str(exe or self.exe),'--silent','--target',str(target or self.target),'--log',str(log),*extra],timeout=90,capture_output=True)
        report_path=Path(str(log)+'.json')
        report=json.loads(report_path.read_text()) if report_path.exists() else None
        return result,report,log

    def assert_preserved(self):
        for name in ['original.las','project.bin','model.joblib','plugins/ThirdParty.dll','worker/ALiS/user-note.txt','CloudCompare.exe','Qt5Core.dll','CHANGELOG.md']:
            self.assertEqual(digest(self.target/name),self.before[name],name)

    def test_upgrade_old_plugin_and_preserve_data(self):
        result,report,log=self.run_installer();self.assertEqual(result.returncode,0,log.read_text());self.assertTrue(report['success'])
        for item in self.manifest:self.assertEqual(digest(self.target/item['path']),item['sha256'],item['path'])
        backup=Path(report['backup'])
        self.assertEqual(digest(backup/'plugins/ALIS_PLUGIN.dll'),self.before['plugins/ALIS_PLUGIN.dll'])
        self.assertEqual((backup/'ALiS_prepare_block.exe').read_bytes(),b'previous worker - retain in backup')
        receipt=json.loads((self.target/'doc/ALiS/INSTALL_RECEIPT.json').read_text())
        self.assertEqual(receipt['version'],os.environ.get('ALIS_EXPECT_VERSION','0.1.0-alpha.5.21'));self.assertEqual(receipt['packaging_revision'],'update-r3')
        self.assert_preserved()

    def test_reinstall_is_safe(self):
        first,r,_=self.run_installer();self.assertEqual(first.returncode,0)
        hashes={a['path']:digest(self.target/a['path']) for a in self.manifest}
        second,r,log=self.run_installer();self.assertEqual(second.returncode,0,log.read_text())
        for name,value in hashes.items():self.assertEqual(digest(self.target/name),value)
        self.assertEqual(r['changed_files'],1) # only the timestamped receipt changes
        self.assert_preserved()

    def test_reject_qt6_or_wrong_host_without_writes(self):
        (self.target/'CHANGELOG.md').write_text('CloudCompare\nv2.14 alpha\n')
        before=self.snapshot();result,report,_=self.run_installer();self.assertNotEqual(result.returncode,0)
        self.assertFalse(report['success']);self.assertEqual(self.snapshot(),before)
        self.assertFalse((self.target/'ALiS-Backups').exists())

    def test_reject_x86_host(self):
        exe=self.target/'CloudCompare.exe';data=bytearray(exe.read_bytes());offset=struct.unpack_from('<I',data,60)[0];struct.pack_into('<H',data,offset+4,0x14c);exe.write_bytes(data)
        before=self.snapshot();result,report,_=self.run_installer();self.assertNotEqual(result.returncode,0);self.assertEqual(self.snapshot(),before)

    def test_missing_host_has_persistent_error(self):
        missing=self.root/'not-a-host';result,report,log=self.run_installer(target=missing)
        self.assertNotEqual(result.returncode,0);self.assertTrue(log.exists());self.assertFalse(report['success']);self.assertFalse(missing.exists())

    def test_reject_downgrade(self):
        folder=self.target/'doc/ALiS';folder.mkdir(parents=True);(folder/'INSTALL_RECEIPT.json').write_text(json.dumps({'version':'0.1.0-alpha.99.0'}))
        before=self.snapshot();result,report,_=self.run_installer();self.assertNotEqual(result.returncode,0);self.assertIn('Downgrade',report['error']);self.assertEqual(self.snapshot(),before)

    def test_locked_old_dll_rolls_back_prior_changes(self):
        create=ctypes.WinDLL('kernel32',use_last_error=True).CreateFileW
        create.argtypes=[wintypes.LPCWSTR,wintypes.DWORD,wintypes.DWORD,ctypes.c_void_p,wintypes.DWORD,wintypes.DWORD,wintypes.HANDLE];create.restype=wintypes.HANDLE
        close=ctypes.WinDLL('kernel32',use_last_error=True).CloseHandle;close.argtypes=[wintypes.HANDLE]
        handle=create(str(self.target/'plugins/ALIS_PLUGIN.dll'),0x80000000,1,None,3,0x80,None)
        self.assertNotEqual(handle,ctypes.c_void_p(-1).value)
        try:result,report,log=self.run_installer()
        finally:close(handle)
        self.assertNotEqual(result.returncode,0);self.assertTrue(report['rollback_complete'],log.read_text())
        self.assertGreater(report['changed_files'],1);self.assertEqual(self.snapshot(),self.before)
        self.assertFalse(list(self.target.rglob('*.alis-new-*')))

    def test_selftest_verifies_embedded_payload(self):
        log=self.root/'self-test.log'
        result=subprocess.run([str(self.exe),'--self-test','--log',str(log)],timeout=90)
        self.assertEqual(result.returncode,0);self.assertIn('SELFTEST PASS',log.read_text());self.assertEqual(self.snapshot(),self.before)

    def test_known_official_host_without_changelog(self):
        (self.target/'CHANGELOG.md').unlink()
        result,report,log=self.run_installer();self.assertEqual(result.returncode,0,log.read_text());self.assertTrue(report['success']);self.assertFalse((self.target/'CHANGELOG.md').exists())

    def test_markdown_release_heading_after_long_preamble(self):
        (self.target/'CHANGELOG.md').write_text('\n'.join(['CloudCompare documentation']*30)+'\n## v2.13.2 (Kharkiv)\n\nv2.12 older history\n')
        result,report,log=self.run_installer();self.assertEqual(result.returncode,0,log.read_text());self.assertTrue(report['success'])

    def test_newer_heading_not_overridden_by_old_history(self):
        (self.target/'CHANGELOG.md').write_text('# v2.14 alpha\n\n## v2.13.2 (Kharkiv)\n')
        before=self.snapshot();result,report,log=self.run_installer();self.assertNotEqual(result.returncode,0);self.assertEqual(self.snapshot(),before)

    def test_unknown_binary_not_accepted_from_changelog_alone(self):
        path=self.target/'CloudCompare.exe';path.write_bytes(path.read_bytes()+b'not-the-pinned-build')
        before=self.snapshot();result,report,log=self.run_installer();self.assertNotEqual(result.returncode,0);self.assertIn('SHA256',report['error']);self.assertEqual(self.snapshot(),before)

    def test_tampered_payload_is_rejected(self):
        original=self.exe.read_bytes();with_payload=Path(os.environ['ALIS_UPDATE_PAYLOAD']).read_bytes()
        start=original.find(with_payload);self.assertGreaterEqual(start,0)
        corrupt=bytearray(original);corrupt[start+200]^=1;path=self.root/'tampered.exe';path.write_bytes(corrupt)
        before=self.snapshot();result,report,log=self.run_installer(exe=path)
        self.assertNotEqual(result.returncode,0);self.assertIn('Checksum',report['error']);self.assertEqual(self.snapshot(),before)

if __name__=='__main__':unittest.main(verbosity=2)

