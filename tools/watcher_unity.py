"""Type-tree corrections for the pinned copied-original Watcher export."""
from UnityPy.helpers.TypeTreeGenerator import TypeTreeGenerator
from UnityPy.helpers import TypeTreeHelper
TypeTreeHelper.read_typetree_boost = None

def align_node(node):
    """The corrections AlignedGenerator applies to a generated MonoBehaviour node (also used on stored type trees)."""
    def arrays(n):
            children=n.m_Children
            for child in children: arrays(child)
            if children and children[0].m_Type=='Array' and n.m_Type in TypeTreeHelper.FUNCTION_READ_MAP:
                if not (n.m_Type=='string' and children[0].m_Children[1].m_Type=='char'):
                    n.m_Type='vector'
            n.m_Children=children
    arrays(node)
    # Serialized MonoBehaviour header has three padding bytes after enabled.
    # API 0.0.10 omits its alignment flag (raw source header proves offset16).
    children=node.m_Children
    for child in children:
        if child.m_Name=='m_Enabled': child.m_MetaFlag|=0x4000
    node.m_Children=children
    return node


class AlignedGenerator(TypeTreeGenerator):
    """Stored type trees (typetrees_22529139.py) with align_node applied; the native TypeTreeGeneratorAPI loads
    only for a type missing there. The native library crashes in TypeTreeGenerator_init on Google Colab CPUs
    (2026-11-30), and 15 converters build this class directly. HKPSP_TYPETREE_NATIVE=1 keeps the native path."""
    # typetree_snapshot.py applies align_node to stored type trees when a converter swapped this class in.
    ALIGN_SNAPSHOT = True

    def __init__(self, unity_version, *args, **kwargs):
        import os
        self.unity_version, self.cache, self._dlls, self._native = unity_version, {}, [], None
        self._stored = os.environ.get('HKPSP_TYPETREE_NATIVE') != '1'
        if not self._stored:
            super().__init__(unity_version, *args, **kwargs)

    def __del__(self):
        if not getattr(self, '_stored', True):
            super().__del__()

    def load_dll(self, dll):
        if self._stored:
            self._dlls.append(dll)
        else:
            super().load_dll(dll)

    def get_nodes_up(self,assembly,fullname):
        if not self._stored:
            return align_node(super().get_nodes_up(assembly,fullname))
        if not assembly.endswith('.dll'):
            assembly = f'{assembly}.dll'
        key = f'{assembly}|{fullname}'
        if key not in self.cache:
            from typetrees_22529139 import TYPE_TREES
            rows = TYPE_TREES.get(key)
            if rows is None:
                from typetree_snapshot import record_missing
                node = record_missing(key, self._native_generator().get_nodes_up(assembly, fullname))
            else:
                from UnityPy.helpers.TypeTreeNode import TypeTreeNode
                node = TypeTreeNode.from_list(
                    [TypeTreeNode(level, kind, name, 0, 0, m_MetaFlag=meta) for level, kind, name, meta in rows])
            self.cache[key] = align_node(node)
        return self.cache[key]

    def _native_generator(self):
        if self._native is None:
            native = TypeTreeGenerator(self.unity_version)  # the UnityPy class imported above, not a swapped one
            for dll in self._dlls:
                try:
                    native.load_dll(dll)
                except (AssertionError, OSError, RuntimeError):
                    pass
            self._native = native
        return self._native
