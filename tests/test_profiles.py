"""Synthetic tests only. No game, sockets or user files."""
import unittest,sys,tempfile
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import hardware_profile as hp
from lobby_model import Lobby

def row(name,play=1.,**kw):
    return dict(dict(id=name,mode=name[0],valid=True,exact=True,play=play,intro=1.,p95=.1),**kw)
class Tests(unittest.TestCase):
    def setUp(self):
        self.controls=[row('B1'),row('B2')]
        self.fast=[row('A1',.86),row('A2',.9)]
    def test_two_passing_runs(self):
        self.assertEqual('A',hp.select(self.controls+self.fast)[0])
    def test_single_trial(self):
        self.assertEqual('B',hp.select(self.controls+self.fast[:1])[0])
    def test_repeat_id(self):
        self.assertEqual('B',hp.select(self.controls+self.fast[:1]*2)[0])
    def test_rejections(self):
        for bad in [dict(valid=False),dict(exact=False),dict(p95=.11),dict(intro=1.1),dict(p95=float('nan')),dict(play=.97)]:
            rows=self.controls+self.fast
            with self.subTest(bad=bad):self.assertEqual('B',hp.select(rows[:-1]+[dict(rows[-1],**bad)])[0])
    def test_control_drift(self):
        self.assertEqual('B',hp.select([row('B1'),row('B2',1.3)]+self.fast)[0])
    def test_display_requires_live(self):
        self.assertEqual('B',hp.select(self.controls+[row('D1',.5),row('D2',.6)])[0])
    def test_cache(self):
        host=dict(cpu='generic',graphics=[['integrated','v1']],logical=8,mask='ff',ac=1,runtime='old',workload='1')
        with tempfile.TemporaryDirectory() as d:
            path=Path(d)/'profile.json'
            hp.save(path,host,self.controls+self.fast)
            self.assertEqual('A',hp.read(path,host))
            for k in host:self.assertEqual('B',hp.read(path,dict(host,**{k:'new'})))
            path.write_text('bad')
            self.assertEqual('B',hp.read(path,host))
    def test_slots(self):
        for mode,cap in [('classic4',4),('arena8',8)]:
            lobby=Lobby(mode,'one')
            for n in range(cap):lobby.join(str(n),n,mode,'one')
            with self.assertRaises(ValueError):lobby.join('extra',cap,mode,'one')
            with self.assertRaises(ValueError):lobby.join('dup',1,mode,'one')
            self.assertEqual(1,lobby.leave('1'))
            with self.assertRaises(ValueError):lobby.join('0',1,mode,'one')
            with self.assertRaises(ValueError):lobby.join('1',1,mode,'two')
            with self.assertRaises(ValueError):lobby.join('1',1,'classic4' if cap==8 else 'arena8','one')
            lobby.join('1',1,mode,'one')
            self.assertEqual(cap,len(lobby.players))
