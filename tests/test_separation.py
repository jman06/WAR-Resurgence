"""Focused boundary tests: no original media, game execution or network."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import unittest
import zipfile

PUBLIC = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(PUBLIC/'tools'))
import prepare_local as local
import import_owned_media as media


class SeparationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if 'WAR_SEPARATION_TEST_ROOT' in os.environ:
            cls.root = Path(os.environ['WAR_SEPARATION_TEST_ROOT']).absolute()
        else:
            import tempfile
            tmp = tempfile.TemporaryDirectory()
            cls.addClassCleanup(tmp.cleanup)
            cls.root = Path(tmp.name)/'boundary'
        cls.root.mkdir(exist_ok=False)
        cls.sites = local.read_json(PUBLIC/'source/dsp-sites.json')['sites']

    def test_relative_members_reject_escape(self):
        for name in ('../outside','/absolute','a//b','a/./b','a/../b','C:/outside','a:stream','a\\b','a;echo'):
            with self.subTest(name=name),self.assertRaises(ValueError):
                local.member(self.root,name)

    def test_legitimate_cpp_runtime_member(self):
        self.assertEqual(local.member(self.root,'translator/libstdc++-6.dll'),
                         self.root/'translator/libstdc++-6.dll')

    def test_paths_reject_traversal_remote_and_streams(self):
        for name in ('../outside','a/../outside','//server/share','\\\\server\\share',str(self.root/'a:stream')):
            with self.subTest(name=name),self.assertRaises(ValueError):
                local.local(name,missing=True)

    def test_duplicate_json_keys(self):
        path=self.root/'duplicate.json';path.write_text('{"version":1,"version":2}')
        with self.assertRaises(ValueError):local.read_json(path)

    def test_zip_traversal_and_unknown_entries(self):
        for index,name in enumerate(('../warsnd.106','C:/warsnd.106','unknown.bin')):
            path=self.root/f'bad-{index}.zip'
            with zipfile.ZipFile(path,'x') as archive:archive.writestr(name,b'not a ROM')
            with self.assertRaises(ValueError):media.validate_zip(path)

    def test_unsupported_chd(self):
        path=self.root/'unsupported.chd';path.write_bytes(b'not a CHD')
        with self.assertRaises(ValueError):media.validate_chd(path)

    def test_public_source_integrity(self):
        manifest=local.validate_public()
        self.assertGreater(len(manifest['files']),400)
        self.assertNotIn('war_startup.exe',manifest['files'])
        self.assertNotIn('media/payload.bin',manifest['files'])
        self.assertNotIn('war-nvram.bin',manifest['files'])

    def test_bootstrap_has_no_literal_firmware_tokens(self):
        template=(PUBLIC/'source/inputs/include-027/adsp_static327.inc.in').read_text()
        result=local.bootstrap_static(template,self.sites)
        self.assertNotIn('{{DSP_',result)
        self.assertIn('adsp_static327_body(c,op)',result)
        self.assertIn('local_dsp_observe674(c->ppc,op)',result)

    def test_specialization_uses_only_supplied_synthetic_profile(self):
        data=self.root/'synthetic';data.mkdir()
        values={key:0x1000+index for index,key in enumerate(self.sites)}
        rows=[dict(pc=pc,opcode=values[key],count=10,conflict=0)
              for key,pcs in self.sites.items() for pc in pcs]
        path=data/'synthetic-profile.json';path.write_text(json.dumps(dict(version=1,rows=rows)))
        (data/'ACTIVE-DSP-PROFILE.json').write_text(json.dumps(dict(version=1,file=path.name,sha256=local.fingerprint(path))))
        runtime=local.materialize(data,'specialized')
        text=(runtime/'inputs/include-027/adsp_static327.inc').read_text()
        self.assertNotIn('{{DSP_',text)
        for value in values.values():self.assertIn(f'0x{value:08x}',text)

    def test_specialization_rejects_unobserved_or_conflicting_words(self):
        for index,change in enumerate(('count','conflict','opcode','duplicate')):
            data=self.root/f'bad-profile-{index}';data.mkdir()
            rows=[dict(pc=pc,opcode=0x1000+n,count=10,conflict=0)
                  for n,pcs in enumerate(self.sites.values()) for pc in pcs]
            if change=='count':rows[0]['count']=0
            elif change=='conflict':rows[0]['conflict']=1
            elif change=='opcode':rows[0]['opcode']=0x1000000
            else:rows[1]['pc']=rows[0]['pc']
            path=data/'synthetic-profile.json';path.write_text(json.dumps(dict(version=1,rows=rows)))
            (data/'ACTIVE-DSP-PROFILE.json').write_text(json.dumps(dict(version=1,file=path.name,sha256=local.fingerprint(path))))
            with self.assertRaises(ValueError):local.materialize(data,'specialized')

    def test_missing_media_is_a_clear_headless_failure(self):
        result=subprocess.run([sys.executable,str(PUBLIC/'war_pc.py'),'check','--data',str(self.root/'missing')],
            capture_output=True,stdin=subprocess.DEVNULL,timeout=30,
            creationflags=subprocess.CREATE_NO_WINDOW if os.name=='nt' else 0)
        self.assertEqual(result.returncode,2)
        self.assertIn(b'own supported CHD and ROM ZIP',result.stderr)
        self.assertFalse((self.root/'missing').exists())

    def test_no_public_saved_state_or_translated_game_bodies(self):
        manifest=local.read_json(PUBLIC/'PUBLIC-MANIFEST.json')
        for name in manifest['files']:
            self.assertNotIn('funcs_',Path(name).name)
            self.assertNotIn('war-nvram',name)
            if Path(name).suffix in ('.c','.h','.inc'):
                self.assertNotIn(b'RECOMP_FUNC void guts_original_', (PUBLIC/name).read_bytes())

    def test_new_default_profile_is_lf_and_never_overwrites(self):
        sys.path.insert(0,str(PUBLIC))
        import war_pc
        path=self.root/'fresh-settings.ini'
        war_pc.create_default_settings(path)
        original=path.read_bytes()
        self.assertNotIn(b'\r',original)
        self.assertIn(b'fullscreen=1\n',original)
        self.assertIn(b'lan_server=0\n',original)
        with self.assertRaises(FileExistsError):war_pc.create_default_settings(path)
        self.assertEqual(path.read_bytes(),original)

    def test_decoder_failure_never_pads_with_replacement_data(self):
        import chd_extract
        decoder=object.__new__(chd_extract.CHDFile)
        decoder.hunk_count=1;decoder.hunk_bytes=512;decoder.logical_bytes=512
        def broken_read(index,cache):raise ValueError('synthetic decode failure')
        decoder.read_hunk=broken_read
        target=self.root/'failed-extract.img'
        with self.assertRaisesRegex(ValueError,'no replacement data'):
            decoder.extract(target)
        self.assertEqual(target.stat().st_size,0)

    def test_decoder_never_overwrites_existing_output(self):
        import chd_extract
        decoder=object.__new__(chd_extract.CHDFile)
        decoder.hunk_count=1;decoder.hunk_bytes=512;decoder.logical_bytes=512
        target=self.root/'preserved-extract.img';target.write_bytes(b'preserve')
        with self.assertRaises(FileExistsError):decoder.extract(target)
        self.assertEqual(target.read_bytes(),b'preserve')


if __name__=='__main__':unittest.main()

