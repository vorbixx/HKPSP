"""MonoBehaviour type trees for UnityPy without the native TypeTreeGeneratorAPI library.

TypeTreeGeneratorAPI 0.0.10 (NativeAOT) crashes with a segmentation fault in TypeTreeGenerator_init on Google
Colab CPUs (Intel Xeon @ 2.20 GHz, 2026-11-30), so the False Knight art and battle enemy exports could not run
there. The type trees they read for the supported Steam build 22529139 are stored in
typetrees_22529139.py (recorded from the native generator); a type missing there still asks the native
generator. HKPSP_TYPETREE_NATIVE=1 always uses the native generator (for comparisons).
"""
import os

from typetrees_22529139 import TYPE_TREES

UNITY_VERSION = '6000.0.61f1'


def record_missing(key, node):
    """HKPSP_TYPETREE_RECORD=<file>: append a type the snapshot lacks (before alignment) as one JSON line,
    so typetrees_22529139.py can be extended; HKPSP_TYPETREE_FORBID_NATIVE=1 fails instead (Colab check)."""
    import json, os
    if os.environ.get('HKPSP_TYPETREE_FORBID_NATIVE') == '1':
        raise RuntimeError(f'type tree {key} is not in typetrees_22529139.py (native reader forbidden)')
    path = os.environ.get('HKPSP_TYPETREE_RECORD')
    if path:
        rows = [[n.m_Level, n.m_Type, n.m_Name, n.m_MetaFlag] for n in node.traverse()]
        with open(path, 'a', encoding='utf-8') as stream:
            stream.write(json.dumps({key: rows}) + '\n')
    return node


class SnapshotGenerator:
    """The part of UnityPy's TypeTreeGenerator that ObjectReader uses (get_nodes_up)."""

    def __init__(self, managed, rows=TYPE_TREES):
        self.managed = managed
        self.rows = rows
        self.cache = {}
        self.native = None

    def get_nodes_up(self, assembly, fullname):
        if not assembly.endswith('.dll'):
            assembly = f'{assembly}.dll'
        key = f'{assembly}|{fullname}'
        if key not in self.cache:
            rows = self.rows.get(key)
            if rows is None:
                self.cache[key] = record_missing(key, self._native().get_nodes_up(assembly, fullname))
            else:
                from UnityPy.helpers.TypeTreeNode import TypeTreeNode
                node = TypeTreeNode.from_list(
                    [TypeTreeNode(level, kind, name, 0, 0, m_MetaFlag=meta) for level, kind, name, meta in rows])
                # Converters that swap in watcher_unity.AlignedGenerator get its corrections on stored trees too.
                import importlib
                swapped = importlib.import_module('UnityPy.helpers.TypeTreeGenerator').TypeTreeGenerator
                if getattr(swapped, 'ALIGN_SNAPSHOT', False):
                    from watcher_unity import align_node
                    node = align_node(node)
                self.cache[key] = node
        return self.cache[key]

    def _native(self):
        if self.native is None:
            self.native = native_generator(self.managed)
        return self.native


def native_generator(managed):
    import importlib
    from managed_dlls import load_managed
    # A converter may have swapped watcher_unity.AlignedGenerator into UnityPy; its base is the native class.
    cls = importlib.import_module('UnityPy.helpers.TypeTreeGenerator').TypeTreeGenerator
    while getattr(cls, 'ALIGN_SNAPSHOT', False):
        cls = cls.__mro__[1]
    generator = cls(UNITY_VERSION)
    load_managed(generator, managed)
    return generator


def generator(managed):
    """A type tree generator for the game's Managed folder."""
    if os.environ.get('HKPSP_TYPETREE_NATIVE') == '1':
        return native_generator(managed)
    return SnapshotGenerator(managed)
