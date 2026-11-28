"""Load the game's managed assemblies into a UnityPy TypeTreeGenerator, tolerating mod DLLs.

UnityPy's load_local_dll_folder loads every *.dll in hollow_knight_Data/Managed and stops at the first one the
generator rejects. A Steam copy with the Hollow Knight Modding API (issue #2: Managed/Mods, MMHOOK_*.dll, MonoMod)
holds DLLs the generator cannot read, and the False Knight export failed with AssertionError('failed to load dll').
Serialized game types live in the assemblies below; any other DLL that does not load is skipped.
"""
import os
import sys

REQUIRED = ('Assembly-CSharp.dll', 'PlayMaker.dll')


def load_managed(generator, folder):
    """Load every top-level DLL of folder; skip ones that fail unless they are REQUIRED. Returns skipped names."""
    skipped = []
    names = sorted(f for f in os.listdir(folder) if f.lower().endswith('.dll'))
    for name in names:
        with open(os.path.join(folder, name), 'rb') as handle:
            data = handle.read()
        try:
            generator.load_dll(data)
        except (AssertionError, OSError, RuntimeError) as error:
            if name in REQUIRED:
                raise RuntimeError(
                    f'{name} in {folder} cannot be read ({error}). If Hollow Knight has mods installed, '
                    'verify the game files in Steam (Properties > Installed Files > Verify integrity) '
                    'to restore the original files, then run the build again.') from error
            skipped.append(name)
    missing = [name for name in REQUIRED if name not in names]
    if missing:
        raise RuntimeError(f'{folder} has no {", ".join(missing)}; verify the game files in Steam.')
    if skipped:
        print(f'Skipped {len(skipped)} managed DLL(s) the type reader cannot load (mods?): '
              + ', '.join(skipped[:8]) + (' ...' if len(skipped) > 8 else ''), file=sys.stderr, flush=True)
    return skipped
