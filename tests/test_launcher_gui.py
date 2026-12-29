"""Media-free checks for routing, menu state and local generation boundaries."""
from pathlib import Path
import sys, tempfile, unittest
from unittest.mock import patch
from contextlib import nullcontext
import io

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
import launcher_gui as gui
import prepare_native

class MenuTests(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path=Path(tmp.name).resolve()
        self.inputs=[self.path/x for x in ('disk test.chd','rom test.zip','gcc.exe')]
        for f in self.inputs:f.write_bytes(b'placeholder')
        self.data=self.path/'local data'

    def test_forwards_only_selected_inputs_to_import(self):
        steps=gui.plan(self.data,*self.inputs)
        self.assertEqual([a[1] for _,a in steps],['prepare','generate','bootstrap','profile','specialized','check'])
        for i,(_,args) in enumerate(steps):
            self.assertEqual(args[args.index('--data')+1],self.data)
            self.assertEqual('--toolchain' in args,i in (2,4))
            self.assertNotIn('--raw-image',args)
            self.assertNotIn('play',args)
            for p in self.inputs[:2]: self.assertEqual(p in args,i==0)

    def test_refuses_repo_data_duplicate_import_or_wrong_type(self):
        for path in (ROOT, ROOT/'test-data',self.path):
            with self.assertRaises(ValueError):gui.plan(path,*self.inputs)
        disk,rom,cc=self.inputs
        with self.assertRaises(ValueError):gui.plan(self.data,rom,disk,cc)
        with self.assertRaises(ValueError):gui.plan(self.data,disk,rom,rom)
        self.assertFalse(self.data.exists())

    def test_failed_import_never_proceeds_to_build(self):
        class Child:
            stdout=io.StringIO('Unsupported disk\n')
            def wait(self):return 1
        with patch.object(gui.subprocess,'Popen',return_value=nullcontext(Child())) as run, \
             patch.object(gui.importlib,'import_module'):
            with self.assertRaisesRegex(RuntimeError,'Unsupported disk'):
                gui.run_steps(gui.plan(self.data,*self.inputs),lambda *_:None)
            self.assertEqual(run.call_count,1)
            self.assertFalse(run.call_args.kwargs.get('shell',False))

    def test_remembers_only_private_game_path(self):
        self.data.mkdir()
        with patch.object(gui,'SETTINGS',self.path/'test-config.json'):
            gui.remember(self.data)
            self.assertEqual(gui.remembered(),self.data)
            self.assertEqual(set(gui.json.loads(gui.SETTINGS.read_text())),{'data'})
            gui.SETTINGS.write_text('invalid')
            self.assertEqual(gui.remembered(),gui.DEFAULT)

    def test_main_navigation_and_picker(self):
        try:root=gui.tk.Tk()
        except gui.tk.TclError:self.skipTest('No window service')
        root.withdraw()
        self.addCleanup(root.destroy)
        app=gui.Launcher(root,self.data)
        self.assertEqual(app.current,'import')
        for key in ('play','help','import'):
            app.tabs[key].invoke()
            self.assertEqual(app.current,key)
        app.tabs['play'].invoke()
        app.import_button.invoke()
        self.assertEqual(app.current,'import')
        app.destination.set(str(self.path/'new install'))
        self.assertEqual(app.data.get(),str(self.data))
        with patch.object(gui.filedialog,'askopenfilename',side_effect=[str(p) for p in self.inputs]):
            for pick in app.actions[:3]:pick.invoke()
        self.assertEqual([app.chd.get(),app.rom.get(),app.gcc.get()],[str(p) for p in self.inputs])
        with patch.object(gui,'Thread') as t:
            app.begin('import')
            app.begin('import')
            self.assertEqual(t.call_count,1)
            self.assertTrue(app.busy)
        app.messages.put(('done',6,'import'))
        with patch.object(gui,'remember') as save:app.poll()
        self.assertEqual(app.current,'play')
        self.assertEqual(app.data.get(),str(self.path/'new install'))
        save.assert_called_once_with(app.data.get())

    def test_dispatch_splits_are_contiguous_and_unique(self):
        for start,entry,end in [(0x80019CC0,0x80019E04,0x80019E58),
                                (0x80019E58,0x8001A0C4,0x8001A11C),
                                (0x80031914,0x80031FC4,0x80032300)]:
            spans=[(a,b) for _,a,b in prepare_native.CACHED if a<end and b>start]
            self.assertEqual(spans,[(start,entry),(entry,end)])

    def test_options_help_and_early_world_input(self):
        view=(ROOT/'source/inputs/include-010/war_live_view.c').read_text()
        self.assertIn('WAR_HELP_CONTROLS,"&How to Play...',view)
        self.assertIn('if (id==WAR_HELP_CONTROLS)',view)
        host=(ROOT/'source/inputs/include-000/native_diagnostic.c').read_text()
        world=host.split('if (war_manual_world(',1)[1].split('return;',1)[0]
        reset='win32_input_set_positional_mouse(&machine.live_view.input,false);'
        enable='win32_input_set_positional_mouse(&machine.live_view.input,true);'
        self.assertLess(world.index(reset),world.index(enable))
        self.assertIn('if (machine.live_enabled && !machine.manual_session.world_seen)',host)

if __name__=='__main__':unittest.main()
