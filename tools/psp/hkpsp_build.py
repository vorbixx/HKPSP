"""One-step HKPSP game builder for players (docs/tasks/psp-user-builder.md).

Finds the player's Steam copy of Hollow Knight, checks the version, disk space
and work path before any work, then runs the build. `--check` stops after the
checks. Every failure ends with one message saying what to do.
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import stat
import subprocess
import sys
import threading
import time
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

APP_ID = '367520'
GAME_FOLDER = 'Hollow Knight'
# Steam build IDs whose files the converters were verified on.
SUPPORTED_BUILDS = {
    '22529139': 'Steam 1.5.12620 (Windows)',
}
# SHA-256 of game files that identify a build when the Steam manifest is missing or wrong (issue #6:
# a manifest rebuilt by a library-rescue tool says buildid 1 for an unchanged 1.5.12620 install).
BUILD_FILES = {
    '22529139': {
        'globalgamemanagers.assets': '739eb09392ba3a397a7716886b7a19b3acefff232a8fc047da58376808ffacee',
        'Managed/Assembly-CSharp.dll': 'e9048ef6a633970f735e01ec166d3959f610eaea7a88d827d48d67b1e5fb87bd',
        'level1': 'd703af02904de33bdf67f7acd71bdbb813b9129a027ba403fecdfa030ad161f2',
    },
}
# Files the converters read; a copy without them is not a complete install.
REQUIRED_FILES = ('globalgamemanagers.assets', 'resources.assets', 'resources.assets.resS',
                  'Managed/Assembly-CSharp.dll', 'level1', 'level6', 'sharedassets0.assets',
                  'sharedassets1.assets', 'sharedassets1.assets.resS')
# [H] Full build with the developer cache measured about 40 GB (2026-11-25).
# Player mode (no regen cache, 3DS textures cut to their header, the Steam install read in place):
# 2026-11-25 developer build measured 56 GB unique, of it 13 GB cache history and 17 GB .t3x;
# about 26 GB stays [H, to be measured in an end-to-end bundle run], plus headroom.
REQUIRED_FREE_GB = 32
# Work files a player build leaves; removed after success unless --keep. Everything else in
# _private/ and build/psp/ is kept: the bundled tools and the finished package.
KEEP_PRIVATE = {'tools'}
KEEP_BUILD_PSP = {'package-game', 'steam-build'}


class BuildError(Exception):
    """A problem the player can fix; the message says how."""


def parse_vdf(text):
    """Parse Valve KeyValues text (libraryfolders.vdf, appmanifest_*.acf)."""
    tokens = re.findall(r'"((?:[^"\\]|\\.)*)"|([{}])', text)
    stack = [{}]
    key = None
    for quoted, brace in tokens:
        if brace == '{':
            if key is None:
                raise ValueError('VDF block without a key')
            child = {}
            stack[-1][key] = child
            stack.append(child)
            key = None
        elif brace == '}':
            if len(stack) == 1:
                raise ValueError('Unbalanced VDF braces')
            stack.pop()
        elif key is None:
            key = quoted.replace('\\\\', '\\')
        else:
            stack[-1][key] = quoted.replace('\\\\', '\\')
            key = None
    if len(stack) != 1:
        raise ValueError('Unclosed VDF block')
    return stack[0]


def steam_roots(platform=sys.platform, home=None, env=None):
    """Steam installation folders to search, most likely first."""
    env = os.environ if env is None else env
    home = Path(home or Path.home())
    roots = []
    if platform.startswith('win'):
        try:
            import winreg
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r'Software\Valve\Steam') as key:
                roots.append(Path(winreg.QueryValueEx(key, 'SteamPath')[0]))
        except OSError:
            pass
        for variable in ('ProgramFiles(x86)', 'ProgramFiles'):
            if env.get(variable):
                roots.append(Path(env[variable]) / 'Steam')
    else:
        roots += [home / '.steam/steam', home / '.local/share/Steam', home / '.steam/root',
                  home / '.var/app/com.valvesoftware.Steam/.local/share/Steam',
                  home / 'snap/steam/common/.local/share/Steam']
        if platform == 'darwin':
            roots.append(home / 'Library/Application Support/Steam')
    unique = []
    for root in roots:
        if root not in unique:
            unique.append(root)
    return unique


def steam_libraries(root):
    """steamapps folders of one Steam installation, including extra libraries."""
    libraries = [root / 'steamapps']
    vdf = root / 'steamapps/libraryfolders.vdf'
    if vdf.is_file():
        data = parse_vdf(vdf.read_text(encoding='utf-8', errors='replace'))
        for entry in data.get('libraryfolders', {}).values():
            path = entry.get('path') if isinstance(entry, dict) else entry
            if path:
                libraries.append(Path(path) / 'steamapps')
    return libraries


def find_installs(roots):
    """(game folder, appmanifest) for every Steam library that has the game."""
    found = []
    for root in roots:
        for library in steam_libraries(root) if root.is_dir() else []:
            manifest = library / f'appmanifest_{APP_ID}.acf'
            if not manifest.is_file():
                continue
            state = parse_vdf(manifest.read_text(encoding='utf-8', errors='replace')).get('AppState', {})
            game = library / 'common' / state.get('installdir', GAME_FOLDER)
            if game.is_dir() and (game, manifest) not in found:
                found.append((game, manifest))
    return found


def manifest_for(game):
    """appmanifest next to a game folder given by hand (steamapps/common/<game>)."""
    for folder in (game.parent.parent, game.parent):
        candidate = folder / f'appmanifest_{APP_ID}.acf'
        if candidate.is_file():
            return candidate
    return None


def game_data(game):
    """The Unity data folder; Linux and Windows builds use the same name."""
    return game / 'hollow_knight_Data'


def check_game(game, manifest):
    """Return (build id, label) or raise with what the player should do."""
    data = game_data(game)
    missing = [name for name in REQUIRED_FILES if not (data / name).is_file()]
    if missing:
        raise BuildError(f'The game folder {game} is incomplete (missing {", ".join(missing)}). '
                         'In Steam use Properties > Installed Files > Verify integrity, then run again.')
    build = manifest_build(manifest)
    if build in SUPPORTED_BUILDS:
        return build, SUPPORTED_BUILDS[build]
    # The manifest is missing or names another build: the game files decide (issue #6).
    known = files_build(data)
    if known:
        said = f'build {build}' if build else ('no build id' if manifest else 'missing')
        return known, f'{SUPPORTED_BUILDS[known]}, identified by its game files (Steam manifest: {said})'
    supported = ', '.join(f'{b} ({label})' for b, label in SUPPORTED_BUILDS.items())
    raise BuildError(f'This Hollow Knight copy is Steam build {build or "unknown"} and its game files match no '
                     f'supported version; the builder supports {supported}. Update the game in Steam '
                     '(no beta branch), verify its files, or use a newer HKPSP release.')


def manifest_build(manifest):
    """buildid of a Steam appmanifest, '' when there is none."""
    if manifest is None:
        return ''
    state = parse_vdf(manifest.read_text(encoding='utf-8', errors='replace')).get('AppState', {})
    return state.get('buildid', '')


def files_build(data):
    """The supported build whose identifying files all match the game data folder, else None."""
    for build, files in BUILD_FILES.items():
        if all(sha256(data / name) == digest for name, digest in files.items()):
            return build
    return None


def sha256(path):
    digest = hashlib.sha256()
    try:
        with open(path, 'rb') as stream:
            for block in iter(lambda: stream.read(1 << 20), b''):
                digest.update(block)
    except OSError:
        return None
    return digest.hexdigest()


def build_manifest(manifest, build, work):
    """A manifest the build can use: the Steam one when it names `build`, else a copy saying `build`
    in work/_private/original (the exporters read the build id from there)."""
    if manifest is not None and manifest_build(manifest) == build:
        return manifest
    text = manifest.read_text(encoding='utf-8', errors='replace') if manifest else ''
    if re.search(r'"buildid"\s+"[^"]*"', text):
        text = re.sub(r'("buildid"\s+)"[^"]*"', lambda m: m[1] + f'"{build}"', text, count=1)
    else:
        text = f'"AppState"\n{{\n\t"appid"\t\t"{APP_ID}"\n\t"installdir"\t\t"{GAME_FOLDER}"\n\t"buildid"\t\t"{build}"\n}}\n'
    target = work / f'_private/original/appmanifest_{APP_ID}.acf'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(text, encoding='utf-8')
    return target


def mod_warning(game):
    """A note when the Hollow Knight Modding API is installed (issue #2), else None."""
    managed = game_data(game) / 'Managed'
    if (managed / 'Mods').is_dir() or any(managed.glob('MMHOOK_*.dll')):
        return ('Mods are installed in this Hollow Knight copy (Managed/Mods or MMHOOK). The build skips '
                'mod files it cannot read; if it still fails, verify the game files in Steam '
                '(Properties > Installed Files > Verify integrity) and run again.')
    return None


def work_data_gb(work):
    """GB already written by an earlier run (_private, build/psp); links into the game are skipped.
    os.scandir entries carry their size on Windows, so no extra stat call per file."""
    total, stack = 0, [work / '_private', work / 'build/psp']
    while stack:
        try:
            entries = os.scandir(stack.pop())
        except OSError:
            continue
        with entries:
            for entry in entries:
                try:
                    if entry.is_symlink() or entry.is_junction():
                        continue
                    if entry.is_dir(follow_symlinks=False):
                        stack.append(entry.path)
                    else:
                        total += entry.stat(follow_symlinks=False).st_size
                except OSError:
                    pass
    return total / 2**30


def defender_warning(work, run=subprocess.run, state=None):
    """Windows: Microsoft Defender scans every file the build reads and writes; with real-time protection on
    and no exclusion the resources step ran several times slower on a test Windows machine (2026-12-01). Only a hint:
    a user without administrator rights cannot read the exclusion list, so an unreadable list still warns."""
    if os.name != 'nt':
        return None
    powershell = Path(os.environ.get('SystemRoot', r'C:\Windows')) / 'System32/WindowsPowerShell/v1.0/powershell.exe'
    script = ('$s=Get-MpComputerStatus -ErrorAction Stop; $p=Get-MpPreference -ErrorAction Stop; '
              '[pscustomobject]@{rt=[bool]$s.RealTimeProtectionEnabled; ex=@($p.ExclusionPath)} | ConvertTo-Json -Compress')
    try:
        result = run([str(powershell), '-NoProfile', '-NonInteractive', '-Command', script],
                     capture_output=True, text=True, timeout=60)
        info = json.loads(result.stdout)
    except (OSError, subprocess.SubprocessError, ValueError):
        info = None
    # Issue #8 (2026-12-02): a 20-hour build's summary had no Defender line, so it was unknown whether
    # Defender was off, the folder excluded or the status unreadable. The support summary now says which.
    if not isinstance(info, dict):
        if state is not None:
            state.append('Defender status: unavailable (another antivirus, or Defender status could not be read)')
        return None  # nothing to suggest
    if not info.get('rt'):
        if state is not None:
            state.append('Defender status: real-time protection off')
        return None
    folder = os.path.normcase(os.path.abspath(work)).rstrip(os.sep)
    exclusions = info.get('ex') or []
    if isinstance(exclusions, str):  # one exclusion may serialize as a plain string
        exclusions = [exclusions]
    for path in exclusions:
        if not isinstance(path, str) or not path or path.startswith('N/A'):
            continue
        excluded = os.path.normcase(os.path.abspath(path)).rstrip(os.sep)
        if folder == excluded or folder.startswith(excluded + os.sep):
            if state is not None:
                state.append('Defender status: build folder excluded')
            return None
    if state is not None:
        state.append('Defender status: real-time protection on, build folder not excluded')
    return ('Microsoft Defender real-time protection is on and this folder is not in its exclusions (or the '
            'list cannot be read without administrator rights). Defender scans every file the build reads and '
            'writes, which can make the build several times slower. To avoid this, run in PowerShell as '
            f'administrator: Add-MpPreference -ExclusionPath "{os.path.abspath(work)}"')


def check_work_dir(work, required_gb=REQUIRED_FREE_GB):
    """Return warnings; raise when the build cannot fit."""
    work.mkdir(parents=True, exist_ok=True)
    probe = work / '.write-test'
    try:
        probe.write_bytes(b'ok')
        probe.unlink()
    except OSError as error:
        raise BuildError(f'Cannot write to {work} ({error}). Unpack HKPSP in a folder you can write to.')
    free = shutil.disk_usage(work).free / 2**30
    # A resumed build already holds part of its data; only the rest must still fit.
    required_gb = max(4.0, required_gb - work_data_gb(work))
    if free < required_gb:
        raise BuildError(f'The build needs about {required_gb} GB free in {work}; {free:.1f} GB is free. '
                         'Free some space, or unpack HKPSP on another drive and run it from there.')
    warnings = []
    if not str(work.resolve()).isascii():
        warnings.append(f'The work folder path {work} has non-English letters. If a step fails, '
                        'move the HKPSP folder to a plain path such as C:\\HKPSP.')
    return warnings


# Third-party tools inside the release bundle (docs/tasks/psp-user-builder.md, decision 3.1).
# bundle.json at the bundle root maps each name to a path relative to that root; developers pass
# their own copy with --tools. Required on Windows today; Linux steps come later.
TOOLS = {
    'pwsh': 'PowerShell 7 (runs the build steps)',
    'python': 'Python 3.12 with the pinned packages',
    'assetripper': 'AssetRipper (exports the game files)',
    'ilspy': 'ilspycmd (reads the game code)',
    'freetype': 'FreeType library (renders the game fonts)',
}


def load_tools(path):
    """Tool name -> absolute path from a bundle.json; raise with what to do when one is missing."""
    if not path.is_file():
        raise BuildError(f'{path} is missing. Download the HKPSP release again and unpack all of it.')
    try:
        entries = json.loads(path.read_text(encoding='utf-8'))
    except (OSError, ValueError) as error:
        raise BuildError(f'{path} is damaged ({error}). Download the HKPSP release again.')
    tools, missing = {}, []
    for name, label in TOOLS.items():
        value = entries.get(name)
        if value and value.startswith('system:'):
            # Linux: a library every desktop system has (FreeType); found, not shipped.
            tool = find_system_library(value.removeprefix('system:'))
            if tool is None:
                missing.append(f'{label}: install your system package for {value.removeprefix("system:")} '
                               '(Debian/Ubuntu libfreetype6, Fedora freetype, Arch freetype2)')
                continue
        else:
            tool = (path.parent / value).resolve() if value else None
        if tool is None or not tool.is_file():
            missing.append(f'{label} ({value or "not listed"})')
        else:
            tools[name] = tool
    # Prebuilt EBOOT and replay host (player bundle); a developer copy builds its own.
    if entries.get('prebuilt'):
        folder = (path.parent / entries['prebuilt']).resolve()
        if (folder / 'prebuilt.json').is_file():
            tools['prebuilt'] = folder
        else:
            missing.append(f"the prebuilt game program ({entries['prebuilt']})")
    if missing:
        raise BuildError('The HKPSP release is incomplete: ' + '; '.join(missing) +
                         '. Download it again and unpack all of it; some antivirus programs remove '
                         'tools, so check its quarantine.')
    return tools


LIBRARY_DIRS = ('/usr/lib/x86_64-linux-gnu', '/lib/x86_64-linux-gnu', '/usr/lib64', '/usr/lib', '/lib64', '/lib')


def find_system_library(name, ldconfig_text=None, dirs=LIBRARY_DIRS):
    """Path of a shared library of this Linux system, or None."""
    if ldconfig_text is None:
        try:
            ldconfig_text = subprocess.run(['ldconfig', '-p'], capture_output=True, text=True).stdout
        except OSError:
            ldconfig_text = ''
    for line in ldconfig_text.splitlines():
        parts = line.strip().split(' => ')
        if len(parts) == 2 and parts[0].split(' ')[0] == name and 'x86-64' in parts[0] and Path(parts[1]).is_file():
            return Path(parts[1])
    for folder in dirs:
        if (Path(folder) / name).is_file():
            return Path(folder) / name
    return None


def bundle_env(bundle_file, tools, base=None):
    """Environment for the build: bundled Python, tex3ds and .NET runtime (ilspycmd is
    framework-dependent) when bundle.json lists them. Player mode: no shared regen cache (its
    history was 13 GB of a developer build) and header-only 3DS textures (tools/tex3ds_cache.py)."""
    env = dict(os.environ if base is None else base, HKPSP_PYTHON=str(tools['python']),
               HK3DS_REGEN_CACHE='0', HKPSP_TRIM_3DS_TEXTURES='1',
               HKPSP_FAST_CHECKPOINT='1',
               HKPSP_STUB_3DS_TEXTURES='1')
    # .NET (pwsh, AssetRipper, ilspycmd) writes the terminal's keypad codes (ESC =) straight to a notebook's
    # terminal on every start; Colab drew them as a row of boxes and '=' (user 2026-11-29). No terminal codes.
    if sys.platform != 'win32':
        env['TERM'] = 'dumb'
    try:
        entries = json.loads(bundle_file.read_text(encoding='utf-8'))
    except (OSError, ValueError):
        entries = {}
    if entries.get('tex3ds'):
        env['HKPSP_TEX3DS'] = (bundle_file.parent / entries['tex3ds']).resolve().as_posix()
    # Steps find these by name on PATH: ffmpeg (transcode_audio.py and four converters' fallback)
    # and pwsh (regen-assets.ps1, stage-data.ps1, extract_tutorial_prompts.py).
    folders = [str(tools['pwsh'].parent)]
    if entries.get('ffmpeg') and not entries['ffmpeg'].startswith('system:'):
        folders.insert(0, str((bundle_file.parent / entries['ffmpeg']).resolve().parent))
    env['PATH'] = os.pathsep.join(folders + [env.get('PATH', '')])
    if entries.get('dotnet-runtime'):
        env['DOTNET_ROOT'] = str((bundle_file.parent / entries['dotnet-runtime']).resolve().parent)
    return env


def build_command(tools, game, root=ROOT, manifest=None):
    """The build-steam.ps1 call for a full game build with the bundled tools."""
    return [str(tools['pwsh']), '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
            str(root / 'tools/psp/build-steam.ps1'), '-SteamGame', str(game), '-UseInstalledFiles', '-AllRooms',
            '-AssetRipperExe', str(tools['assetripper']), '-IlspyExe', str(tools['ilspy']),
            '-FreeTypeDll', str(tools['freetype'])] + (
            ['-Prebuilt', str(tools['prebuilt'])] if 'prebuilt' in tools else []) + (
            ['-SteamManifest', str(manifest)] if manifest else [])


# Lines worth showing the player; everything goes to the log. Room package lines ('<scene>: 12 pages')
# show the last step's progress too (issue #2: players asked for a progress display).
PROGRESS = re.compile(r'^(Starting \w+|\[\d+/\d+\]|Game package:|ERROR|Exception|\w+: (unchanged, )?\d+ pages)')
# Steps a full player build announces with 'Starting', in order, with their measured length in minutes
# (2-CPU Colab-like run 2026-11-28) for an approximate overall percentage (issue #2).
STAGE_MINUTES = {'managed-exports': 3, 'base-exports': 10, 'geo-font': 1, 'title': 2, 'route-exports': 30,
                 'extra-exports': 25, 'resources': 84, 'psp': 24, 'package': 84}
STAGE_ORDER = list(STAGE_MINUTES)
STAGES = len(STAGE_ORDER)
STAGE_LINE = re.compile(r'^Starting (?:export )?([\w-]+)')
COUNT_LINE = re.compile(r'^\[(\d+)/(\d+)\]')


def stage_key(name):
    return 'title' if name.startswith('title-') else name


def progress_line(line, stage):
    """The line shown to the player and the new stage index (-1 before the first step).

    'Starting' lines get 'Stage N of 9, about P% done'; '[n/m]' counter lines get the step's and the
    overall percentage. Earlier steps count as done when a later one starts, so a resumed build that
    skips finished exports still shows the right share."""
    total = sum(STAGE_MINUTES.values())
    match = STAGE_LINE.match(line)
    if match and stage_key(match[1]) in STAGE_MINUTES:
        stage = STAGE_ORDER.index(stage_key(match[1]))
        done = sum(STAGE_MINUTES[k] for k in STAGE_ORDER[:stage])
        return f'Stage {stage + 1} of {STAGES}, about {100 * done // total}% done: {line}', stage
    match = COUNT_LINE.match(line)
    if match and stage >= 0 and int(match[2]) > 0:
        part = min(1.0, int(match[1]) / int(match[2]))
        done = sum(STAGE_MINUTES[k] for k in STAGE_ORDER[:stage]) + STAGE_MINUTES[STAGE_ORDER[stage]] * part
        return f'{line} (step {int(100 * part)}%, overall about {min(99, int(100 * done / total))}%)', stage
    if line.startswith('Game package:'):
        return f'{line} (100%)', stage
    return line, stage


def heartbeat_line(started, folder, now=None, skip=''):
    """One reassuring line: elapsed time and the newest step log, so a silent step looks alive."""
    now = time.time() if now is None else now
    minutes = int(now - started) // 60
    line = f'Still working ({minutes // 60} h {minutes % 60:02d} min).'
    folders = folder if isinstance(folder, (list, tuple)) else [folder]
    logs = [p for f in folders for p in Path(f).glob('*.log') if p.is_file() and p.name != skip]
    if logs:
        newest = max(logs, key=lambda p: p.stat().st_mtime)
        idle = int(now - newest.stat().st_mtime) // 60
        line += f' Latest log: {newest.name}, updated {idle} min ago.'
    return line


def run_build(command, log_path, env, echo=print, heartbeat=300, poll=30):
    """Run the build, keep the full output in log_path, show progress lines; return the exit code.

    Some steps (the AssetRipper exports) print nothing for an hour, so every `heartbeat`
    seconds a line shows the elapsed time and the newest step log (players 2026-11-26)."""
    log_path.parent.mkdir(parents=True, exist_ok=True)
    started, done = time.time(), threading.Event()

    state = {'stage': -1, 'log': None, 'count': None}
    lock = threading.Lock()

    def step_count():
        # build-steam.ps1 sends each step's output to its own log ('Starting x. Log at <path>'), so the
        # '[n/N]' counters never reach this pipe (test PC 2026-11-29: the percentage stood still for a
        # whole step). Read the newest counter line from the end of the step log instead.
        path = state['log']
        if not path:
            return None
        try:
            with open(path, 'rb') as f:
                f.seek(0, os.SEEK_END)
                f.seek(max(0, f.tell() - 65536))
                tail = f.read().decode('utf-8', 'replace').splitlines()
        except OSError:
            return None
        return next((l.strip() for l in reversed(tail) if COUNT_LINE.match(l.strip())), None)

    def beat():
        waited = 0
        while not done.wait(poll):
            waited += poll
            with lock:
                count = step_count()
                if count and count != state['count']:
                    state['count'] = count
                    echo(progress_line(count, state['stage'])[0])
            if waited >= heartbeat:
                waited = 0
                # The resources step writes one log per converter under build/regen/logs (test PC 2026-11-27:
                # steam-build looked idle for 20 min while converters ran).
                echo(heartbeat_line(started, [log_path.parent, ROOT / 'build/regen/logs'], skip=log_path.name))

    with open(log_path, 'w', encoding='utf-8', errors='replace') as log:
        with subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              env=env, text=True, encoding='utf-8', errors='replace') as process:
            ticker = threading.Thread(target=beat, daemon=True)
            ticker.start()
            try:
                for line in process.stdout:
                    log.write(line)
                    log.flush()
                    if PROGRESS.match(line.strip()):
                        with lock:
                            shown, state['stage'] = progress_line(line.strip(), state['stage'])
                            if line.startswith('Starting '):
                                where = re.search(r'Log at (.+?)\.?\s*$', line.strip())
                                state['log'], state['count'] = (where[1] if where else None), None
                        echo(shown)
            finally:
                done.set()
                ticker.join()
        return process.returncode


def support_zip(target, files, summary):
    """One zip to attach to a bug report: the summary plus the given logs that exist."""
    with zipfile.ZipFile(target, 'w', zipfile.ZIP_DEFLATED) as archive:
        archive.writestr('summary.txt', summary)
        for path in files:
            if path.is_file():
                archive.write(path, path.name)
    return target


def is_link(path):
    """Symlink or Windows junction: removed as a link, never followed."""
    return path.is_symlink() or (hasattr(os.path, 'isjunction') and os.path.isjunction(path))


def _writable_retry(remove, path):
    """Windows refuses to delete a read-only file or folder (WinError 5; issue #8, a read-only
    decompiled .cs stopped the final cleanup): clear the flag on this entry only and retry."""
    try:
        remove(path)
    except PermissionError:
        if os.name != 'nt':
            raise
        os.chmod(path, stat.S_IWRITE | stat.S_IREAD | (stat.S_IEXEC if path.is_dir() else 0))
        remove(path)


def _unlink_writable(file):
    _writable_retry(Path.unlink, Path(file))


def remove_tree(path):
    """Delete a folder without following links inside it (the Steam game is reached through a
    junction in _private/original); return the bytes freed. Links are removed as links, so a
    read-only flag is only ever cleared on the player's own work files."""
    if is_link(path):
        os.rmdir(path) if os.name == 'nt' and path.is_dir() else path.unlink()
        return 0
    if not path.is_dir():
        size = path.stat().st_size
        _writable_retry(Path.unlink, path)
        return size
    # 2026-12-02: deleting 27.5 GB of work files one by one took 22 min of a 111 min Windows build.
    # List the tree once (scandir already holds each file's size), then delete the files from several
    # threads (the delete itself waits on the file system, not on Python) and the folders deepest first.
    files, links, folders, freed = [], [], [], 0
    pending = [os.fspath(path)]
    while pending:
        folder = pending.pop()
        folders.append(folder)
        with os.scandir(folder) as entries:
            for entry in entries:
                if entry.is_symlink() or (hasattr(entry, 'is_junction') and entry.is_junction()):
                    links.append(entry)
                elif entry.is_dir(follow_symlinks=False):
                    pending.append(entry.path)
                else:
                    freed += entry.stat(follow_symlinks=False).st_size
                    files.append(entry.path)
    for entry in links:
        link = Path(entry.path)
        os.rmdir(link) if os.name == 'nt' and link.is_dir() else link.unlink()
    if len(files) > 64:
        from concurrent.futures import ThreadPoolExecutor
        with ThreadPoolExecutor(max_workers=8) as pool:
            list(pool.map(_unlink_writable, files, chunksize=256))
    else:
        for file in files:
            _unlink_writable(file)
    for folder in reversed(folders):  # Every folder is listed after its parent.
        _writable_retry(Path.rmdir, Path(folder))
    return freed


def clean_work(root=ROOT):
    """Remove the player build's work files, keep the package and logs; return bytes freed."""
    freed = 0
    for folder, keep in ((root / '_private', KEEP_PRIVATE), (root / 'build/psp', KEEP_BUILD_PSP)):
        if folder.is_dir() and not is_link(folder):
            for item in sorted(folder.iterdir()):
                if item.name not in keep:
                    freed += remove_tree(item)
    if (root / 'build/regen').exists():
        freed += remove_tree(root / 'build/regen')
    # 2026-11-28: extras-done stamps outlived the _private outputs they vouch for, so a later run skipped
    # the extra exports and a converter failed on a missing source (greenpath-enemies-source/manifest.json).
    stamps = root / 'build/psp/steam-build/extras-done'
    if stamps.exists() and not is_link(stamps):
        freed += remove_tree(stamps)
    return freed


def select_game(argument, roots):
    if argument:
        game = Path(argument).expanduser().resolve()
        if not game.is_dir():
            raise BuildError(f'{game} is not a folder. Pass the folder Steam opens with Manage > Browse local files.')
        return game, manifest_for(game)
    installs = find_installs(roots)
    if not installs:
        raise BuildError('Hollow Knight was not found in Steam. Install it in Steam, or pass the game folder '
                         'with --game "<folder Steam opens with Manage > Browse local files>".')
    return installs[0]


def main(argv=None):
    # Through a pipe (the Colab cell's '| tee') Python holds output in 8 KB blocks, so progress lines came
    # in bursts minutes late. One line at a time.
    try:
        sys.stdout.reconfigure(line_buffering=True)
    except (AttributeError, ValueError):
        pass
    parser = argparse.ArgumentParser(description='Build HKPSP game data from your Steam copy of Hollow Knight.')
    parser.add_argument('--game', help='Hollow Knight folder (found in Steam automatically when omitted)')
    parser.add_argument('--tools', default=str(ROOT / 'bundle.json'),
                        help='bundle.json listing the third-party tools (the release has one)')
    parser.add_argument('--check', action='store_true', help='Only run the checks')
    parser.add_argument('--keep', action='store_true',
                        help='Keep the work files (about 25 GB) so a rebuild takes minutes, not hours')
    args = parser.parse_args(argv)
    # The build writes inside the HKPSP folder (build/, _private/): unpack the release on a drive
    # with enough space. A separate work folder needs build-steam.ps1 support first.
    work = ROOT
    logs = work / 'build/psp/steam-build'
    summary = []
    try:
        game, manifest = select_game(args.game, steam_roots())
        build, label = check_game(game, manifest)
        summary += [f'Game: {game}', f'Version: {label}, build {build}']
        if mod_warning(game):
            summary.append('WARNING: ' + mod_warning(game))
        for warning in check_work_dir(work):
            summary.append('WARNING: ' + warning)
        defender_state = []
        defender = defender_warning(work, state=defender_state)  # one PowerShell query (up to 60 s)
        summary += defender_state
        if defender:
            summary.append('WARNING: ' + defender)
        tools = load_tools(Path(args.tools))
        print('\n'.join(summary))
        print('Checks passed.')
        if args.check:
            return 0
        env = bundle_env(Path(args.tools), tools)
        started = time.time()
        print('Building; this takes a few hours. You can stop and run again later: finished steps are kept.')
        manifest = build_manifest(manifest, build, work)
        code = run_build(build_command(tools, game, manifest=manifest), logs / 'hkpsp-build.log', env)
        if code != 0:
            raise BuildError(f'A build step failed (exit {code}).')
        package = ROOT / 'build/psp/package-game/PSP'
        # Only an unpacked release cleans up: a developer checkout keeps its own data.
        if not args.keep and 'prebuilt' in tools:
            print(f'Removed {clean_work() / 2**30:.1f} GB of work files (use --keep to keep them).')
        print(f'Done in {(time.time() - started) / 3600:.1f} h. Copy the folder {package} '
              'to the root of the PSP memory stick.')
        return 0
    except BuildError as error:
        print('ERROR: ' + str(error), file=sys.stderr)
        if logs.is_dir():
            target = support_zip(work / 'hkpsp-support.zip', sorted(logs.glob('*.log')),
                                 '\n'.join(summary + ['ERROR: ' + str(error)]) + '\n')
            print(f'For a bug report attach {target}.', file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
