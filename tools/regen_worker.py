"""Run one offline converter, recording its checkout file accesses for graph guards."""
import json
import importlib.machinery
import os
from pathlib import Path
import runpy
import sys
import traceback
import converted_files
from regen_memory import process_peak_bytes


def main():
    scenes = sys.argv[1] == '--scenes' and os.environ.get('HKPSP_FAST_CHECKPOINT') == '1'
    root = Path(sys.argv[2 if scenes else 1]).absolute()
    reads, writes = set(), set()
    active = False
    sys.dont_write_bytecode = True
    # Worktrees share snapshots/tools via junctions. Attribute physical accesses
    # back to the checkout even if a compiler resolves one of those junctions.
    aliases = []
    private = root / '_private'
    if private.is_dir():
        for child in private.iterdir():
            resolved = child.resolve()
            if resolved != child:
                aliases.append((resolved, child))

    class SourceLoader(importlib.machinery.SourceFileLoader):
        def get_code(self, fullname):
            # Content hashes may change while size/mtime stay unchanged. Never let
            # Python's timestamp-based .pyc cache execute the old compiler bytes.
            return self.source_to_code(self.get_data(self.path), self.path)

    class SourceFinder:
        def find_spec(self, fullname, path=None, target=None):
            spec = importlib.machinery.PathFinder.find_spec(fullname, path, target)
            if (spec and spec.origin and spec.origin.endswith('.py') and Path(spec.origin).is_relative_to(root)
                    and not bundled(Path(spec.origin))):
                spec.loader = SourceLoader(fullname, spec.origin)
                return spec

    # The player bundle keeps its interpreter inside the checkout (runtime/python).
    # Its standard library and packages belong to the interpreter, not to the
    # converter inputs (found on Linux, where the library is plain .py files).
    interpreter = [Path(os.path.abspath(prefix)) for prefix in {sys.prefix, sys.base_prefix}]

    def bundled(path):
        return any(path.is_relative_to(prefix) for prefix in interpreter if prefix != root)

    sys.meta_path.insert(0, SourceFinder())

    checkout = str(root) + os.sep
    direct = scenes and not any(prefix != root and prefix.is_relative_to(root / '_private')
                                for prefix in interpreter)

    def audit(event, args):
        if not active or converted_files.is_internal_access():
            return
        if event == 'socket.connect':
            raise RuntimeError('Asset regeneration must use saved exports, without network access')
        if event != 'open' or not isinstance(args[0], (str, bytes, os.PathLike)):
            return
        raw_path = os.fsdecode(args[0])
        if os.path.normcase(raw_path) == os.path.normcase(os.devnull):
            return
        # Normalize .. lexically, retaining checkout junction attribution.
        absolute = os.path.abspath(raw_path)
        if (direct and absolute.startswith(checkout + '_private' + os.sep) and absolute.endswith('.json')
                and not args[2] & (os.O_WRONLY | os.O_RDWR | os.O_CREAT | os.O_TRUNC | os.O_APPEND)):
            if os.path.isfile(absolute):
                reads.add(absolute[len(checkout):].replace(os.sep, '/'))
            return
        path = Path(absolute)
        for resolved, lexical in aliases:
            if path.is_relative_to(resolved):
                path = lexical / path.relative_to(resolved)
                break
        if not path.is_relative_to(root) or path.suffix == '.pyc' or bundled(path):
            return
        relative = path.relative_to(root).as_posix()
        mode, flags = args[1:3]
        if flags & (os.O_WRONLY | os.O_RDWR | os.O_CREAT | os.O_TRUNC | os.O_APPEND):
            writes.add(relative)
            if relative.startswith('_private/research/'):
                raise RuntimeError('Asset regeneration cannot modify saved research: ' + relative)
        elif path.is_file():
            # Optional package probes for absent files are not converter inputs.
            reads.add(relative)

    sys.addaudithook(audit)
    initial_path = sys.path.copy()

    def convert(report, script, *arguments):
        nonlocal active
        report = Path(report)
        reads.clear()
        writes.clear()
        sys.argv = [script, *arguments]
        sys.path[:] = [str((root / script).parent), *initial_path]
        active = True
        try:
            runpy.run_path(str(root / script), run_name='__main__')
        finally:
            active = False
            report.parent.mkdir(parents=True, exist_ok=True)
            report.write_text(json.dumps(dict(reads=sorted(reads), writes=sorted(writes),
                                              peakMemoryBytes=process_peak_bytes()), indent=2), encoding='utf-8')

    if not scenes:
        return convert(*sys.argv[2:])
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    sys.stderr.reconfigure(encoding='utf-8', errors='replace')
    for request in sys.stdin:
        if not request.strip():
            break
        try:
            convert(*json.loads(request))
        except BaseException:
            traceback.print_exc()
            print('\nHKPSP_SCENE_EXIT 1', flush=True)
            return
        if 'scene_activation' in sys.modules:
            activation = sys.modules['scene_activation']
            activation._player_record.cache_clear()
            activation._VERIFIED_READS.clear()
            activation._DIRECTORY_NAMES.clear()
            activation.owner_id.cache_clear()
        if 'export_room_objects' in sys.modules:
            objects = sys.modules['export_room_objects']
            objects._JSON.clear()
            objects._PREFIXES.clear()
            objects._SCANS.clear()
        print('\nHKPSP_SCENE_EXIT 0', flush=True)


if __name__ == '__main__':
    main()
