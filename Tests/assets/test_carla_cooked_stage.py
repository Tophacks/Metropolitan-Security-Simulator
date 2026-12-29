import gzip
import io
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'Tools/assets'))
from carla_cooked_stage import stage, PREFIX


def archive(entries):
    out=io.BytesIO()
    with tarfile.open(fileobj=out,mode='w:gz') as tar:
        for name,body in entries:
            info=tarfile.TarInfo(name)
            info.size=len(body)
            tar.addfile(info,io.BytesIO(body))
    out.seek(0)
    return out

class StageTests(unittest.TestCase):
    def test_exact_allowlist(self):
        with tempfile.TemporaryDirectory() as root:
            p=Path(root)
            result=stage(archive([(PREFIX+'test.ucas',b'cat'),(PREFIX+'../bad',b'x'),('unrelated.txt',b'123')]),p,{'test.ucas':3})
            self.assertEqual(set(result),{'test.ucas'})
            self.assertEqual(list(p.iterdir()),[p/'test.ucas'])
            self.assertEqual((p/'test.ucas').read_bytes(),b'cat')
    def test_reject_size_and_duplicate(self):
        for entries in [[(PREFIX+'test.ucas',b'catx')],[(PREFIX+'test.ucas',b'cat'),(PREFIX+'test.ucas',b'cat')],[]]:
            with self.subTest(entries=entries), tempfile.TemporaryDirectory() as root:
                with self.assertRaises(ValueError): stage(archive(entries),Path(root),{'test.ucas':3})
