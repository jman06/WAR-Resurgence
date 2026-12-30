"""No game assets required. Exercise the installer, shortcuts and scheduling."""
from pathlib import Path
import sys,tempfile,unittest,zipfile
from types import SimpleNamespace
from unittest.mock import patch
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root))
import launcher_gui as gui
import war_pc,install,campaign

class InstallTests(unittest.TestCase):
    def setUp(self):
        t=tempfile.TemporaryDirectory()
        self.addCleanup(t.cleanup)
        self.folder=Path(t.name).resolve()

    def test_empty_or_new_folder_only(self):
        dest=self.folder/'my game'
        self.assertEqual(install.target(dest),dest)
        dest.mkdir()
        self.assertEqual(install.target(dest),dest)
        keep=dest/'keep.txt'
        keep.write_text('original')
        with self.assertRaises(ValueError):install.target(dest)
        self.assertEqual(keep.read_text(),'original')
        with self.assertRaises(ValueError):install.target(root/'unexpected')

    def test_invalid_inputs_do_not_start_installation(self):
        bad=self.folder/'file.chd'
        bad.write_bytes(b'wrong revision')
        with self.assertRaises(ValueError):install.install_media(self.folder/'dest',bad,self.folder/'rom.zip')
        self.assertFalse((self.folder/'dest').exists())

    def test_import_plan_uses_local_media_and_data(self):
        disk,rom,gcc=[self.folder/name for name in ('test.chd','test.zip','gcc.exe')]
        for f in (disk,rom,gcc):f.write_bytes(b'fixture')
        dest=self.folder/'installed'
        with patch.object(gui,'RUNTIME',self.folder/'missing'):
            jobs=gui.plan(dest,disk,rom,gcc,installing=True)
        self.assertIn(dest/'Media/disk.chd',jobs[0][1])
        self.assertIn(dest/'Media/roms.zip',jobs[0][1])
        self.assertTrue(all(dest/'Game' in args for _,args in jobs))

    def test_disk_zip_picker_and_install_plan(self):
        disk,rom,gcc=[self.folder/name for name in ('disks.ZIP','rom.zip','gcc.exe')]
        for path in (disk,rom,gcc):path.write_bytes(b'fixture')
        chosen=[]
        with patch.object(gui.filedialog,'askopenfilename',return_value=str(disk)) as pick:
            gui.Launcher.browse(SimpleNamespace(root=None),SimpleNamespace(set=chosen.append),'chd')
            self.assertEqual(pick.call_args.kwargs['filetypes'][0][1],'*.zip')
            self.assertEqual(chosen,[str(disk)])
        with patch.object(gui,'RUNTIME',self.folder/'missing'):
            jobs=gui.plan(self.folder/'install',disk,rom,gcc,installing=True)
        self.assertIn(self.folder/'install/Media/disk.chd',jobs[0][1])

    def test_disk_zip_matches_by_contents(self):
        archive=self.folder/'disks.zip'
        with zipfile.ZipFile(archive,'x') as z:
            z.writestr('unrelated.txt','unused')
            z.writestr('wrong.chd','nope')
            z.writestr('versions/disk.CHD','good')
        def validate(file):
            if file.read_bytes()!=b'good':raise ValueError()
        with patch.object(install,'DISK_SIZE',4),patch.object(install.media,'validate_chd',validate):
            install.copy_disk(archive,self.folder/'disk.chd')
        self.assertEqual((self.folder/'disk.chd').read_bytes(),b'good')
        self.assertEqual(len(list(self.folder.iterdir())),2)

    def test_invalid_disk_zip_no_partial_install(self):
        archive=self.folder/'disks.zip'
        rom=self.folder/'roms.zip'
        rom.write_bytes(b'rom fixture')
        dest=self.folder/'installation'
        for name in ('../escape.chd','none.txt','bad.chd',None):
            if name:
                with zipfile.ZipFile(archive,'w') as z:z.writestr(name,'unsupported')
            else:archive.write_bytes(b'corrupt')
            with patch.object(install.media,'validate_zip'),self.assertRaises(ValueError):
                install.install_media(dest,archive,rom)
            self.assertFalse(dest.exists())
            self.assertFalse((self.folder/'escape.chd').exists())

    def test_hotkeys_only_on_mission_screen(self):
        calls=[]
        ui=SimpleNamespace(busy=False,current='play',missions={k:SimpleNamespace(invoke=lambda k=k:calls.append(k)) for k in ['N',*campaign.LEVELS]})
        keys='ndoagfmhb'
        for screen in ('import','help','play'):
            ui.current=screen
            for key in keys:gui.Launcher.hotkey(ui,SimpleNamespace(widget=None,state=0,char=key))
        gui.Launcher.hotkey(ui,SimpleNamespace(widget=None,state=4,char='b'))
        ui.busy=True
        gui.Launcher.hotkey(ui,SimpleNamespace(widget=None,state=0,char='b'))
        self.assertEqual(''.join(calls),keys.upper())

    def test_original_never_changed(self):
        original=self.folder/'input'
        original.write_bytes(b'an unsupported version')
        self.assertEqual(campaign.scenario('N',original,self.folder),original)
        for key in ('?',*campaign.LEVELS):
            with self.assertRaises(ValueError):campaign.scenario(key,original,self.folder)
        self.assertEqual(original.read_bytes(),b'an unsupported version')
        self.assertFalse((self.folder/'scenario.bin').exists())

    def test_scheduling_values_are_allowlisted(self):
        f=self.folder/'cpu-choice.txt'
        self.assertEqual(war_pc.cpu_mode(f),'auto')
        for name in ('auto','os','performance','four'):
            f.write_text(name)
            self.assertEqual(war_pc.cpu_mode(f),name)
        f.write_text('four --extra')
        self.assertEqual(war_pc.cpu_mode(f),'auto')

if __name__=='__main__':unittest.main()
