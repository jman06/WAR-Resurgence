"""No game files needed. Loopback is the only address used by tests."""
from contextlib import ExitStack
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
import lan

class LanTests(unittest.TestCase):
    def test_validation_and_queue_bounds(self):
        for ip in ('0.0.0.0','1.1.1.1','localhost','::1'):
            with self.assertRaises(ValueError):lan.address(ip)
        with self.assertRaises(ValueError):lan.check('host','A','127.0.0.1','123')
        memory=bytearray(2*lan.SLOTS*lan.STRIDE)
        src=lan.Ring(memory,0)
        dst=lan.Ring(memory,0)
        for size in (13,1515):
            with self.assertRaises(ValueError):src.push(b'X'*size)
        for i in range(lan.SLOTS):self.assertTrue(src.push(bytes([i])*80))
        self.assertFalse(src.push(b'X'*80))
        for i in range(lan.SLOTS):self.assertEqual(dst.pop(),bytes([i])*80)
        self.assertIsNone(dst.pop())

    def start(self,stack,host=None,group='A',key='1',notify=lambda line:None):
        return stack.enter_context(lan.Link('join' if host else 'host',group,'127.0.0.1',key*20,notify,host.port if host else 0))

    def test_mismatches(self):
        for group,key in [('A','2'),('D','1')]:
            with ExitStack() as stack:
                host=self.start(stack)
                errors=[]
                client=self.start(stack,host,group,key,errors.append)
                self.assertFalse(client.connected.wait(.5))
                self.assertFalse(host.connected.is_set())
                self.assertTrue(any('Retrying' in line for line in errors))

    def test_late_join_and_reconnect(self):
        with ExitStack() as stack:
            host=self.start(stack)
            self.assertFalse(host.connected.is_set())
            for count in (1,2):
                with ExitStack() as second:
                    client=self.start(second,host)
                    self.assertTrue(client.connected.wait(4))
                    self.assertTrue(host.connected.wait(4))
                    for sender,receiver in ((host,client),(client,host)):
                        src=lan.Ring(sender.memory,0)
                        dst=lan.Ring(receiver.memory,lan.SLOTS)
                        if sender is host:src.index=count-1
                        if receiver is host:dst.index=count-1
                        self.assertTrue(src.push(b'a'*61))
                        for _ in range(200):
                            frame=dst.pop()
                            if frame:break
                            time.sleep(.01)
                        self.assertEqual(frame,b'a'*61)
                for _ in range(200):
                    if not host.connected.is_set():break
                    time.sleep(.01)
                self.assertFalse(host.connected.is_set())
                self.assertEqual(host.stats['connections'],count)

    @unittest.skipUnless(os.name=='nt' and shutil.which('gcc'),'requires Windows with MinGW GCC')
    def test_device(self):
        source=root/'source'
        spec=json.loads((source/'build-host.json').read_bytes())
        unit=next(u for u in spec['units'] if u['source'].endswith('/vegas_bus.c'))
        with tempfile.TemporaryDirectory() as folder,ExitStack() as stack:
            exe=Path(folder)/'board.exe'
            subprocess.run(['gcc','-std=c11','-O2','-fwhole-program','-ffunction-sections','-Wl,--gc-sections',
                *['-I'+str(source/name) for name in unit['includes']],str(root/'tests/test_lan_device.c'),'-o',str(exe)],check=True)
            host=self.start(stack)
            client=self.start(stack,host)
            self.assertTrue(host.connected.wait(4) and client.connected.wait(4))
            procs=[stack.enter_context(subprocess.Popen([str(exe),str(i)],env=dict(os.environ,WAR_LAN_MAP=link.name)))
                   for i,link in enumerate((host,client),1)]
            self.assertEqual([p.wait(timeout=20) for p in procs],[0,0])
            for link in (host,client):
                self.assertEqual([link.stats[x] for x in ('sent','received','dropped')],[130,130,0])
