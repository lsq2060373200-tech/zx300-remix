"""Space accounting for authenticated delta updates (no device writes)."""
import sys
from pathlib import Path
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import native_recovery as recovery

class NativeSpace(unittest.TestCase):
    def row(self, path='contents/.astrapod-zx300/test', size=100, old=90, equal=False):
        return dict(path=path,size=size,before_size=old,before='a'*64,
                    after=('a' if equal else 'b')*64,mode=0o644,before_mode=0o644)

    def test_unchanged_assets_are_not_staged_or_backed_up(self):
        self.assertTrue(hasattr(recovery,'install_files'),'Missing authenticated delta selection')
        rows=[self.row(equal=True),self.row('system/vendor/rockbox-zx300/launcher')]
        self.assertEqual(recovery.install_files(rows),rows[1:])
        rows[0]['path']='system/vendor/rockbox-zx300/same'
        rows[0]['before_mode']=0o755
        self.assertEqual(recovery.install_files(rows),rows,'Mode differences must still be installed')

    def test_budget_counts_backup_growth_and_full_system_option(self):
        self.assertTrue(hasattr(recovery,'space_budget'),'Missing derived peak budget')
        rows=[self.row(size=20*1024**2,old=10*1024**2)]
        b=recovery.space_budget(rows,1024**2,2000)
        self.assertEqual(b['full_bytes']-b['skip_bytes'],838860800)
        self.assertGreaterEqual(b['backup_bytes'],10*1024**2)
        self.assertGreaterEqual(b['growth_bytes'],10*1024**2)
        self.assertLess(b['skip_bytes'],1024**3)
        self.assertGreaterEqual(b['skip_bytes'],b['upg_bound_bytes']+b['peak_work_bytes'])

    def test_missing_old_size_is_rejected_not_assumed_equal(self):
        self.assertTrue(hasattr(recovery,'space_budget'),'Missing derived peak budget')
        row=self.row();del row['before_size']
        with self.assertRaises(ValueError):recovery.space_budget([row],1000,1000)
        for value in (-1,True,2**40):
            row['before_size']=value
            with self.subTest(value=value),self.assertRaises(ValueError):recovery.space_budget([row],1000,1000)

    def test_large_old_file_and_rollback_need_are_counted(self):
        self.assertTrue(hasattr(recovery,'space_budget'),'Missing derived peak budget')
        small=recovery.space_budget([self.row(size=10,old=10)],1000,1000)
        big=recovery.space_budget([self.row(size=10,old=100*1024**2)],1000,1000)
        self.assertGreaterEqual(big['skip_bytes']-small['skip_bytes'],190*1024**2)

if __name__=='__main__':unittest.main()
