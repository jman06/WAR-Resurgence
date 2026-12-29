"""Negative boundaries for private, payload-derived register-tail generation."""
import struct
import unittest
from pathlib import Path
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import fuse_register_tail as tail
import prepare_native

class TailTests(unittest.TestCase):
    def test_rejects_memory_trapping_and_bad_alignment(self):
        for word in (0x8c220000,0x00221820,0xffffffff,0):
            with self.subTest(word=word), self.assertRaises(ValueError):
                tail.decode(struct.pack('<I',word),tail.BASE)
        with self.assertRaises(ValueError):tail.decode(b'12345678',tail.BASE+1)

    def test_no_mutation_when_source_has_no_matching_loop(self):
        self.assertEqual(tail.transform('other source',b'1234',None),('other source',0))

    def test_rejects_duplicate_and_unbounded_paths(self):
        for pcs in ((tail.BASE,tail.BASE),tuple(range(65)),()):
            with self.subTest(pcs=pcs), self.assertRaises(ValueError):
                tail.generate(b'12345678',pcs,tail.BASE,tail.BASE+4)

    def test_all_repaired_callbacks_are_distinct_entries(self):
        ranges={a:b for _,a,b in prepare_native.CACHED}
        for a,b in ((0x800293A0,0x800295D8),(0x80029A34,0x80029C00),
                    (0x8002B920,0x8002BAB4),(0x80031304,0x80031648),
                    (0x80031648,0x80031914)):
            self.assertEqual(ranges[a],b)
        ordered=sorted(prepare_native.CACHED,key=lambda r:r[1])
        for (_,a,b),(_,c,d) in zip(ordered,ordered[1:]):self.assertLessEqual(b,c)

if __name__=='__main__':unittest.main()
