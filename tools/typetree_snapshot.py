"""MonoBehaviour type trees for UnityPy without the native TypeTreeGeneratorAPI library.

TypeTreeGeneratorAPI 0.0.10 (NativeAOT) crashes with a segmentation fault in TypeTreeGenerator_init on Google
Colab CPUs (Intel Xeon @ 2.20 GHz, 2026-11-30), so the False Knight art and battle enemy exports could not run
there. The type trees they read for the supported Steam build 22529139 are stored in
psp/typetrees-22529139.json (recorded from the native generator); a type missing there still asks the native
generator. HKPSP_TYPETREE_NATIVE=1 always uses the native generator (for comparisons).
"""
import json
import os
from pathlib import Path

SNAPSHOT = Path(__file__).resolve().parent / 'psp/typetrees-22529139.json'
UNITY_VERSION = '6000.0.61f1'


class SnapshotGenerator:
    """The part of UnityPy's TypeTreeGenerator that ObjectReader uses (get_nodes_up)."""

    def __init__(self, managed, snapshot=SNAPSHOT):
        self.managed = managed
        self.rows = json.loads(Path(snapshot).read_text(encoding='utf-8')) if Path(snapshot).is_file() else {}
        self.cache = {}
        self.native = None

    def get_nodes_up(self, assembly, fullname):
        if not assembly.endswith('.dll'):
            assembly = f'{assembly}.dll'
        key = f'{assembly}|{fullname}'
        if key not in self.cache:
            rows = self.rows.get(key)
            if rows is None:
                self.cache[key] = self._native().get_nodes_up(assembly, fullname)
            else:
                from UnityPy.helpers.TypeTreeNode import TypeTreeNode
                self.cache[key] = TypeTreeNode.from_list(
                    [TypeTreeNode(level, kind, name, 0, 0, m_MetaFlag=meta) for level, kind, name, meta in rows])
        return self.cache[key]

    def _native(self):
        if self.native is None:
            self.native = native_generator(self.managed)
        return self.native


def native_generator(managed):
    from UnityPy.helpers.TypeTreeGenerator import TypeTreeGenerator
    from managed_dlls import load_managed
    generator = TypeTreeGenerator(UNITY_VERSION)
    load_managed(generator, managed)
    return generator


def generator(managed):
    """A type tree generator for the game's Managed folder."""
    if os.environ.get('HKPSP_TYPETREE_NATIVE') == '1':
        return native_generator(managed)
    return SnapshotGenerator(managed)
