"""Every FSM enemy kind names an original tk2d library that has all its listed clips.

2026-12-24 release build: four kinds (mega-fat-bee, gruz-mother, zombie-guard, broken-vessel) named a wrong
library or clips it lacks; transcode_anim_libraries.py stopped the clean build. Needs the original game files.
"""
import runpy
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools/psp'), str(ROOT / 'tools')]
GAME = ROOT / '_private/original/Hollow Knight/hollow_knight_Data'


@unittest.skipUnless((GAME / 'globalgamemanagers').is_file(), 'needs the original game files')
class FsmKindLibraries(unittest.TestCase):
    def test_kind_libraries_have_their_clips(self):
        import transcode_anim_libraries as anim
        source = anim.Original(ROOT)
        loaded, problems = {}, []

        def clips(asset, path_id):
            library = loaded.get(asset) or loaded.setdefault(asset, source.load(asset))
            if path_id not in library.objects:
                return None
            return {clip['name'] for clip in library.objects[path_id].read_typetree()['clips']}

        for path in sorted((ROOT / 'tools/psp/fsm_kinds').glob('*.py')):
            kind = runpy.run_path(str(path))['KIND']
            if kind.get('asset'):
                found = clips(kind['asset'], kind['object'])
                if found is None or not set(kind['clips']) <= found:
                    problems.append(f"{kind['stem']}: {kind['asset']} {kind['object']}")
            for asset, path_id, names in kind.get('libraries', ()):
                found = clips(asset, path_id)
                if found is None or not set(names) <= found:
                    problems.append(f"{kind['stem']}: {asset} {path_id}")
        self.assertEqual(problems, [])


if __name__ == '__main__':
    unittest.main()
