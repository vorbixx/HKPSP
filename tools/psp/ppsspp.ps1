# PPSSPP launcher for HKPSP (functional/visual checks only; PPSSPP timing says nothing about hardware).
#   tools/psp/ppsspp.ps1 -Check                      find PPSSPP, print version and memstick path
#   tools/psp/ppsspp.ps1 -Eboot psp/EBOOT.PBP [-TimeoutSec 60] [-Data <dir>]
#       copies EBOOT (and optional data dir) to <memstick>/PSP/GAME/HKPSP, runs it windowed with
#       --escape-exit and --log, kills it after the timeout, then copies the game's self-capture
#       folder <memstick>/PSP/GAME/HKPSP/out to build/psp/run-<stamp>/ with the emulator log.
#       The run ends when the game writes out/done.txt, the process exits, or the timeout hits.
#   -Perf [-Eboot <perf PBP>] uses HKPSPPERF/out and the sibling HKPSP/data.
#   -Gpu [-Eboot <GPU PBP>] uses HKPSPGPU/out and the sibling HKPSP/data.
#   -Diag [-DiagConfig <dir>] uses HKPSPDIAG/diag and the sibling HKPSP/data.
#   -Psp1000 emulates a PSP-1000 (32 MB, MEMSIZE ignored: the 24 MiB user partition) in its own portable copy;
#       user 2026-11-21: PSP-1000 is supported, so the shipped boot must also pass there.
#   -ExactPixels uses a private portable copy, native 1x software rasterization;
#       required for byte-exact render-target CLUT parity (Vulkan differs).
# Lookup: $env:PPSSPP_EXE, then F:/Tools/PPSSPP, C:/Tools/PPSSPP, C:/Program Files/PPSSPP.
# Memstick: $env:PPSSPP_MEMSTICK, else <exe dir>/memstick (portable zip layout; verify after install,
# docs/psp/ppsspp.md). Flags used are the documented 1.20 ones: --escape-exit, --windowed, --log=FILE.
param(
    [switch]$Check,
    [switch]$Play,
    [switch]$Perf,
    [switch]$Gpu,
    [switch]$Diag,
    [string]$DiagConfig,
    [switch]$ExactPixels,
    [switch]$Psp1000,
    [string]$Eboot,
    [string]$Data,
    [ValidateRange(1,100000)][int]$TestFrames,
    [ValidateRange(1,100000)][int]$CaptureInterval,
    [ValidateSet('break','damage','cast')][string]$CaptureEvent,
    [string]$RoomSurvey,
    [ValidatePattern('^survey-[0-9]+$')][string]$SurveyWorker,
    [string]$RouteTape,
    [string]$MenuTape,
    [switch]$RouteFixtureSave,
    [int]$TimeoutSec = 60,
    # -Play smoke check: keep the memstick lock, wait this long, report "play alive: True|False",
    # then stop the emulator. Without it -Play returns at once and releases the lock, so another
    # run's leftover cleanup may stop the game (play smoke "process not found", 2026-11-17).
    [int]$AliveSeconds = 0,
    # Run psp/EBOOT.PBP even though a C++ source is newer (bisecting an old build on purpose).
    [switch]$AllowStaleEboot
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
if ($Gpu -and ($Perf -or $Play)) { throw '-Gpu, -Perf and -Play are mutually exclusive' }
if ($Diag -and ($Gpu -or $Perf -or $Play)) { throw '-Diag cannot be combined with -Gpu, -Perf or -Play' }
if ($DiagConfig -and -not $Diag) { throw '-DiagConfig requires -Diag' }
if ($TestFrames -and (-not $Data -or $Play -or $Check -or $Diag -or $Perf -or $Gpu)) {
    throw '-TestFrames requires -Data and a regular game run.'
}
if ($CaptureEvent -and (-not $TestFrames -or $RoomSurvey -or $MenuTape)) {
    throw '-CaptureEvent requires -TestFrames without -RoomSurvey or -MenuTape.'
}
if ($CaptureInterval -and (-not $RouteFixtureSave -or $CaptureEvent -or $CaptureInterval -ge $TestFrames)) {
    throw '-CaptureInterval requires a route fixture and must be smaller than -TestFrames.'
}
if ($RoomSurvey -and (-not $TestFrames -or -not $Psp1000 -or -not (Test-Path -LiteralPath $RoomSurvey -PathType Leaf))) {
    throw '-RoomSurvey requires a survey file, -TestFrames and -Psp1000.'
}
if ($SurveyWorker -and (-not $RoomSurvey -or $env:PPSSPP_MEMSTICK -or $ExactPixels)) {
    throw '-SurveyWorker requires a room survey and its own portable memstick.'
}
if ($RouteTape -and (-not $TestFrames -or $RoomSurvey -or -not (Test-Path -LiteralPath $RouteTape -PathType Leaf))) {
    throw '-RouteTape requires a tape file and -TestFrames, without -RoomSurvey.'
}
if ($RouteTape -and $env:PPSSPP_MEMSTICK) { throw '-RouteTape requires an isolated portable memstick.' }
if ($MenuTape -and (-not $TestFrames -or -not $Psp1000 -or $RoomSurvey -or $RouteTape -or $env:PPSSPP_MEMSTICK -or -not (Test-Path -LiteralPath $MenuTape -PathType Leaf))) {
    throw '-MenuTape requires a tape file, -TestFrames, -Psp1000 and an isolated portable memstick.'
}
if ($RouteFixtureSave -and (-not $RouteTape -or -not (Test-Path -LiteralPath (Join-Path $Data 'replay-save.bin') -PathType Leaf))) {
    throw '-RouteFixtureSave requires -RouteTape and replay-save.bin in -Data.'
}

function Find-Ppsspp {
    $candidates = @($env:PPSSPP_EXE) + @('F:/Tools/PPSSPP', 'C:/Tools/PPSSPP', 'C:/Program Files/PPSSPP' |
        ForEach-Object { [IO.Path]::Combine($_, 'PPSSPPWindows64.exe') })  # Join-Path throws on a machine without F:
    foreach ($c in $candidates) { if ($c -and (Test-Path $c)) { return (Resolve-Path $c).Path } }
    throw 'PPSSPP not found: set PPSSPP_EXE or install it (docs/psp/ppsspp.md).'
}

$exe = Find-Ppsspp
$memstick = if ($env:PPSSPP_MEMSTICK) { $env:PPSSPP_MEMSTICK } else { Join-Path (Split-Path $exe) 'memstick' }
if ($ExactPixels) {
    # Framebuffer CLUT lookup on Vulkan is not byte-exact, even at 1x. Use the
    # native software rasterizer for parity, in a private portable installation.
    # Never rewrite the user's global PPSSPP settings or memory-stick contents.
    $exact=Join-Path $repo 'build/psp/ppsspp-exact'
    New-Item -ItemType Directory -Force $exact | Out-Null
    $exactExe=Join-Path $exact 'PPSSPPWindows64.exe'
    if ([IO.Path]::GetFullPath($exe) -ne [IO.Path]::GetFullPath($exactExe)) {
        Copy-Item -LiteralPath $exe -Destination $exactExe -Force
    }
    $assets=Join-Path $exact 'assets'
    if (-not (Test-Path -LiteralPath $assets)) {
        Copy-Item -LiteralPath (Join-Path (Split-Path $exe) 'assets') -Destination $assets -Recurse
    }
    $settings=Join-Path $exact 'memstick/PSP/SYSTEM'
    New-Item -ItemType Directory -Force $settings | Out-Null
    $original=Join-Path $memstick 'PSP/SYSTEM/ppsspp.ini'
    $ini=if (Test-Path -LiteralPath $original) { [IO.File]::ReadAllText($original) } else { "[Graphics]`n" }
    $ini=$ini -replace '(?m)^(SoftwareRenderer|InternalResolution)\s*=.*\r?\n',''
    if ($ini -notmatch '(?m)^\[Graphics\]\r?$') { $ini+="`n[Graphics]`n" }
    $ini=$ini -replace '(?m)^\[Graphics\]\r?$',"[Graphics]`nSoftwareRenderer = True`nInternalResolution = 1"
    [IO.File]::WriteAllText((Join-Path $settings 'ppsspp.ini'),$ini,[Text.UTF8Encoding]::new($false))
    $exe=$exactExe;$memstick=Join-Path $exact 'memstick'
}
elseif (-not $Play -and -not $env:PPSSPP_MEMSTICK) {
    # 2026-11-18 (user "how to speed up checks"): every checkout runs checks in its own portable copy
    # (exe + assets ~41 MB, own memstick and save) so agents no longer queue on one shared memstick
    # lock and never restore another run's tutorial.sav. -Play keeps the user's memstick.
    $portable=Join-Path $repo ($(if ($SurveyWorker) { "build/psp/ppsspp-portable-$SurveyWorker" } elseif ($MenuTape) { 'build/psp/ppsspp-portable-gate-reload' } elseif ($RouteTape) { 'build/psp/ppsspp-portable-gate-route' } elseif ($Psp1000) { 'build/psp/ppsspp-portable-1000' } else { 'build/psp/ppsspp-portable' }))
    New-Item -ItemType Directory -Force $portable | Out-Null
    $portableExe=Join-Path $portable 'PPSSPPWindows64.exe'
    if (-not (Test-Path -LiteralPath $portableExe) -or
        (Get-Item -LiteralPath $exe).LastWriteTimeUtc -ne (Get-Item -LiteralPath $portableExe).LastWriteTimeUtc) {
        Copy-Item -LiteralPath $exe -Destination $portableExe -Force
    }
    $assets=Join-Path $portable 'assets'
    if (-not (Test-Path -LiteralPath $assets)) {
        Copy-Item -LiteralPath (Join-Path (Split-Path $exe) 'assets') -Destination $assets -Recurse
    }
    $settings=Join-Path $portable 'memstick/PSP/SYSTEM'
    New-Item -ItemType Directory -Force $settings | Out-Null
    $original=Join-Path $memstick 'PSP/SYSTEM/ppsspp.ini'
    $copy=Join-Path $settings 'ppsspp.ini'
    if ((Test-Path -LiteralPath $original) -and -not (Test-Path -LiteralPath $copy)) { Copy-Item -LiteralPath $original -Destination $copy }
    if ($Psp1000) {
        # PPSSPP [SystemParam] PSPModel: 0 = PSP-1000 (32 MB), 1 = PSP-2000/3000 (64 MB).
        $ini=if (Test-Path -LiteralPath $copy) { [IO.File]::ReadAllText($copy) } else { '' }
        $ini=$ini -replace '(?m)^PSPModel\s*=.*\r?\n',''
        if ($ini -notmatch '(?m)^\[SystemParam\]\r?$') { $ini+="`n[SystemParam]`n" }
        $ini=$ini -replace '(?m)^\[SystemParam\]\r?$',"[SystemParam]`nPSPModel = 0"
        [IO.File]::WriteAllText($copy,$ini,[Text.UTF8Encoding]::new($false))
    }
    $exe=$portableExe;$memstick=Join-Path $portable 'memstick'
}
if (-not $Play) {
    # 2026-12-13: PPSSPP ignores bad memory accesses by default, so a crash that kills a real PSP passed checks
    # silently (third quit to title read a freed audio stream). Checks stop on the first bad access instead.
    $checkIni=Join-Path $memstick 'PSP/SYSTEM/ppsspp.ini'
    if (Test-Path -LiteralPath $checkIni) {
        $ini=[IO.File]::ReadAllText($checkIni)
        $ini=$ini -replace '(?m)^IgnoreBadMemAccess\s*=.*\r?\n',''
        if ($ini -notmatch '(?m)^\[General\]\r?$') { $ini="[General]`n"+$ini }
        $ini=$ini -replace '(?m)^\[General\]\r?$',"[General]`nIgnoreBadMemAccess = False"
        [IO.File]::WriteAllText($checkIni,$ini,[Text.UTF8Encoding]::new($false))
    }
}
if ($Check) {
    "exe:      $exe"
    "version:  $((Get-Item $exe).VersionInfo.ProductVersion)"
    "memstick: $memstick (exists: $(Test-Path $memstick))"
    exit 0
}
if ($Play) {
    if ($Perf) { throw '-Play and -Perf are mutually exclusive' }
    if (-not $Eboot) { $Eboot=Join-Path $repo 'build/psp/package/PSP/GAME/HKPSP/EBOOT.PBP' }
    if (-not $Data) { $Data=Join-Path $repo 'build/psp/package/PSP/GAME/HKPSP/data' }
    if (Test-Path -LiteralPath (Join-Path $Data 'test-mode.cfg')) { throw 'Play data contains test-mode.cfg' }
}
# 2026-11-18 (enemy-c, cornifer-dialogue): a check run on data without test-mode.cfg plays interactively,
# never writes out/done.txt and only ends at the timeout. Stage with tools/psp/stage-data.ps1 -Test, or use -Play.
# Only the game itself needs it: fixture EBOOTs (tests/psp/test_hud_runtime.py) write done.txt on their own.
if (-not ($Play -or $Perf -or $Gpu -or $Diag -or $Check) -and $Data -and $Eboot -and
    -not $TestFrames -and -not (Test-Path -LiteralPath (Join-Path $Data 'test-mode.cfg'))) {
    $game = @((Join-Path $repo 'psp/EBOOT.PBP'), (Join-Path $repo 'build/psp/package/PSP/GAME/HKPSP/EBOOT.PBP')) |
        ForEach-Object { [IO.Path]::GetFullPath($_) }
    if ([IO.Path]::GetFullPath($Eboot) -in $game) {
        throw "No test-mode.cfg in ${Data}: stage it with tools/psp/stage-data.ps1 -Test (or pass -Play for interactive play)"
    }
}
if ($Perf -and -not $Eboot) { $Eboot=Join-Path $repo 'build/psp/EBOOT-PERF.PBP' }
if ($Gpu -and -not $Eboot) { $Eboot=Join-Path $repo 'build/psp/EBOOT-GPU.PBP' }
if ($Diag -and -not $Eboot) { $Eboot=Join-Path $repo 'build/psp/EBOOT-DIAG.PBP' }
if (-not $Eboot) { throw 'Pass -Eboot <path>, -Play or -Check.' }

# HKPSP_HEADLESS=1: checks with -TestFrames run in headless PPSSPP inside WSL (see the run step below).
$headlessRun = $env:HKPSP_HEADLESS -eq '1' -and -not $Play -and -not $ExactPixels -and [bool]$TestFrames
# One run per PPSSPP memstick at a time (orchestrator 2026-11-15): all agents share this memstick, and
# concurrent runs deleted each other's HKPSP/data and out folders (flaky "file in use" / missing
# done.txt). Machine-wide mutex keyed by the memstick path; waits up to 30 min.
$lockKey = [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes(([IO.Path]::GetFullPath($memstick)).ToLower()))).Replace('-', '').Substring(0, 16)  # Windows PowerShell 5.1 has no HashData
$lock = [Threading.Mutex]::new($false, "Global\hkpsp-ppsspp-$lockKey")
try { if (-not $lock.WaitOne([TimeSpan]::FromMinutes(30))) { throw "PPSSPP memstick busy for 30 min: $memstick" } }
catch [Threading.AbandonedMutexException] { }  # a killed run left it; we own it now
try {
    # With the mutex held nobody may still run a game from this memstick: an emulator left by a
    # killed test (a -Play check orphaned at 08:50 locked HKPSP/EBOOT.PBP for 6 h on 2026-11-16) is
    # stopped. This also ends a manual -Play session on this memstick.
    $stick = [IO.Path]::GetFullPath($memstick).TrimEnd('\').ToLower()
    Get-CimInstance Win32_Process -Filter "Name like 'PPSSPP%'" -ErrorAction SilentlyContinue |
        Where-Object { $_.CommandLine -and $_.CommandLine.ToLower().Replace('/', '\').Contains("$stick\psp\game\") } |
        ForEach-Object {
            $leftover = Get-Process -Id $_.ProcessId -ErrorAction SilentlyContinue
            if ($leftover) {
                "stopping leftover PPSSPP pid $($leftover.Id) on this memstick"
                Stop-Process -InputObject $leftover -Force
                if (-not $leftover.WaitForExit(60000)) { throw 'Leftover PPSSPP did not exit; memstick remains in use' }
                $leftover.Dispose()
            }
        }
    # 2026-11-19 (recurring, 36 hits in one orchestrator session): a run killed during graphics start
    # leaves PSP/SYSTEM/FailedGraphicsBackends.txt; the next start then exits at once with no done.txt.
    # Only our own portable copies are cleaned, never the user's PPSSPP memstick.
    $failedBackends = Join-Path $memstick 'PSP/SYSTEM/FailedGraphicsBackends.txt'
    if ([IO.Path]::GetFullPath($memstick).StartsWith([IO.Path]::GetFullPath($repo), [StringComparison]::OrdinalIgnoreCase) -and
        (Test-Path -LiteralPath $failedBackends)) {
        "removing $failedBackends left by an interrupted run"
        Remove-Item -LiteralPath $failedBackends -Force
    }
    # 2026-11-19 (recurring): captures and boot checks were taken from an EBOOT older than the merged
    # sources. The game EBOOT must be newer than every C++ source and header it is built from.
    if ([IO.Path]::GetFullPath($Eboot) -eq [IO.Path]::GetFullPath((Join-Path $repo 'psp/EBOOT.PBP')) -and -not $AllowStaleEboot) {
        $built = (Get-Item -LiteralPath $Eboot).LastWriteTimeUtc
        $newer = @('psp/src', 'psp/include', 'src', 'include') | ForEach-Object { Join-Path $repo $_ } |
            Where-Object { Test-Path -LiteralPath $_ } |
            ForEach-Object { Get-ChildItem -LiteralPath $_ -Recurse -File -Include *.cpp, *.hpp, *.h, *.inc } |
            Where-Object { $_.LastWriteTimeUtc -gt $built } | Select-Object -First 3
        if ($newer) { throw "Stale EBOOT: $($newer.FullName -join ', ') newer than $Eboot. Rebuild (wsl bash tools/psp/wsl-make.sh psp) or pass -AllowStaleEboot." }
    }
    $gameName=if ($Diag) { 'HKPSPDIAG' } elseif ($Gpu) { 'HKPSPGPU' } elseif ($Perf) { 'HKPSPPERF' } else { 'HKPSP' }
    $game = Join-Path $memstick "PSP/GAME/$gameName"
    New-Item -ItemType Directory -Force $game | Out-Null
    Copy-Item $Eboot (Join-Path $game 'EBOOT.PBP') -Force
    if ($DiagConfig) {
        $diagTarget=Join-Path $game 'diag'
        if ([IO.Path]::GetFullPath($diagTarget) -ne [IO.Path]::GetFullPath("$memstick/PSP/GAME/HKPSPDIAG/diag")) { throw 'Unsafe diagnostic path' }
        if (Test-Path -LiteralPath $diagTarget) { Remove-Item -LiteralPath $diagTarget -Recurse -Force }
        New-Item -ItemType Directory -Force $diagTarget | Out-Null
        Copy-Item (Join-Path $DiagConfig '*') $diagTarget -Recurse -Force
    }
    if ($Data) {
        # Both EBOOTs use HKPSP/data; the profiler has only its own out folder.
        $targetData=[IO.Path]::GetFullPath((Join-Path $memstick 'PSP/GAME/HKPSP/data'))
        if ($targetData -ne [IO.Path]::GetFullPath("$memstick/PSP/GAME/HKPSP/data")) { throw 'Unsafe data path' }
        # Mirror, not delete-and-copy: the full-game data is ~1 GB and a room check runs the emulator twice
        # (2026-12-05, 185-room promotion). robocopy /MIR copies only changed files and removes extra ones, so the
        # memstick ends up identical to $Data; exit codes below 8 are success.
        New-Item -ItemType Directory -Force $targetData | Out-Null
        # 2026-12-13: every portable copy held its own 1.3 GB mirror (11 copies filled drive C:). Files are now hard
        # links to $Data when both sit on one volume, so a copy costs no space; per-run files below are removed
        # before they are written, which breaks the link instead of writing into $Data. Other volumes: robocopy.
        $sameVolume=[IO.Path]::GetPathRoot([IO.Path]::GetFullPath($Data)) -eq [IO.Path]::GetPathRoot($targetData)
        if ($headlessRun) {
            # Headless runs read the data from the WSL cache; this folder only carries the per-run files below.
            foreach ($name in @('test-mode.cfg','room-survey.txt','room-replay.hkir','menu-replay.hkir','replay-save.bin')) {
                Remove-Item -LiteralPath (Join-Path $targetData $name) -Force -ErrorAction SilentlyContinue
            }
        } elseif ($sameVolume) {
            $source=[IO.Path]::GetFullPath($Data).TrimEnd('\')
            $staleLinks=$targetData.TrimEnd('\')+'-stale-links'
            $wanted=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
            foreach ($file in [IO.Directory]::EnumerateFiles($source,'*',[IO.SearchOption]::AllDirectories)) {
                $relative=$file.Substring($source.Length+1); $null=$wanted.Add($relative)
                $target=Join-Path $targetData $relative
                $info=[IO.FileInfo]::new($file); $have=[IO.FileInfo]::new($target)
                if ($have.Exists -and $have.Length -eq $info.Length -and $have.LastWriteTimeUtc -eq $info.LastWriteTimeUtc) { continue }
                # A shared scene file is read-only and hard-linked: rename the old link away; Git's rm drops it below
                # without touching the attribute, which all links of the file share.
                if ($have.Exists -and $have.IsReadOnly) { [IO.Directory]::CreateDirectory($staleLinks) | Out-Null; $have.MoveTo((Join-Path $staleLinks ([Guid]::NewGuid().ToString('N')))) }
                elseif ($have.Exists) { $have.Delete() }
                [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target)) | Out-Null
                try { New-Item -ItemType HardLink -Path $target -Target $file -ErrorAction Stop | Out-Null }
                catch { [IO.File]::Copy($file,$target,$true) }
            }
            foreach ($file in [IO.Directory]::EnumerateFiles($targetData,'*',[IO.SearchOption]::AllDirectories)) {
                if ($wanted.Contains($file.Substring($targetData.TrimEnd('\').Length+1))) { continue }
                if ([IO.FileInfo]::new($file).IsReadOnly) { [IO.Directory]::CreateDirectory($staleLinks) | Out-Null; [IO.File]::Move($file,(Join-Path $staleLinks ([Guid]::NewGuid().ToString('N')))) }
                else { [IO.File]::Delete($file) }
            }
            if (Test-Path -LiteralPath $staleLinks) { & "$env:ProgramFiles\Git\usr\bin\rm.exe" -rf -- $staleLinks }
        } else {
            $null = robocopy $Data $targetData /MIR /NFL /NDL /NJH /NJS /NP /R:2 /W:1
            if ($LASTEXITCODE -ge 8) { throw "Data mirror failed (robocopy $LASTEXITCODE)" }
        }
        $global:LASTEXITCODE = 0
        # Per-run files: give each its own copy so a later write never reaches the shared source through a hard link.
        foreach ($name in @('test-mode.cfg','room-survey.txt','room-replay.hkir','menu-replay.hkir','replay-save.bin')) {
            $own=Join-Path $targetData $name
            if (Test-Path -LiteralPath $own) { $bytes=[IO.File]::ReadAllBytes($own); [IO.File]::Delete($own); [IO.File]::WriteAllBytes($own,$bytes) }
        }
        if ($TestFrames) {
            $interval = if ($CaptureInterval) { $CaptureInterval } elseif ($CaptureEvent) { 1 } elseif ($RoomSurvey -or $RouteFixtureSave -or $MenuTape) { $TestFrames } else { 0 }
            $eventToken = if ($CaptureEvent) { " capture_event=$($CaptureEvent.ToLowerInvariant())" } else { '' }
            [IO.File]::WriteAllText((Join-Path $targetData 'test-mode.cfg'), "frames=$TestFrames capture_interval=$interval$eventToken`n")
        }
        if ($RoomSurvey) {
            Copy-Item -LiteralPath $RoomSurvey -Destination (Join-Path $targetData 'room-survey.txt') -Force
        }
        if ($RouteTape) {
            Copy-Item -LiteralPath $RouteTape -Destination (Join-Path $targetData 'room-replay.hkir') -Force
            $save = Join-Path $game 'tutorial.sav'
            if (Test-Path -LiteralPath $save) { Remove-Item -LiteralPath $save -Force }
        }
        if ($MenuTape) {
            foreach ($name in @('room-replay.hkir', 'replay-save.bin', 'room-survey.txt')) {
                Remove-Item -LiteralPath (Join-Path $targetData $name) -Force -ErrorAction SilentlyContinue
            }
            foreach ($name in @('tutorial.sav', 'system.sav')) {
                Remove-Item -LiteralPath (Join-Path $game $name) -Force -ErrorAction SilentlyContinue
            }
            Copy-Item -LiteralPath $MenuTape -Destination (Join-Path $targetData 'menu-replay.hkir') -Force
        }
    }
    $capture = Join-Path $game 'out'
    if ([IO.Path]::GetFullPath($capture) -ne [IO.Path]::GetFullPath("$memstick/PSP/GAME/$gameName/out")) { throw 'Unsafe capture path' }
    if (Test-Path -LiteralPath $capture) { Remove-Item -LiteralPath $capture -Recurse -Force }

    # Run folders go to $env:HKPSP_RUN_ROOT when set (user 2026-12-04: runs off C:, on H:), else build/psp.
    $runRoot = if ($env:HKPSP_RUN_ROOT) { $env:HKPSP_RUN_ROOT } else { Join-Path $repo 'build/psp' }
    $run = Join-Path $runRoot ("run-" + (Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
    New-Item -ItemType Directory -Force $run | Out-Null
    $log = Join-Path $run 'ppsspp.log'
    if ($ExactPixels) {
        [IO.File]::WriteAllText((Join-Path $run 'renderer.txt'),"software`nnative_1x`n",[Text.Encoding]::ASCII)
        'Pixel parity: native 1x software rasterizer, isolated portable settings.'
    }
    # HKPSP_HEADLESS=1: run in headless PPSSPP inside WSL (tools/psp/ppsspp-headless.sh), no window and no frame
    # limit; a 21-room survey took 3 s instead of 38 s with an identical result (2026-12-13).
    if ($headlessRun) {
        $source=[IO.Path]::GetFullPath($Data).TrimEnd('\')
        $sha=[Security.Cryptography.SHA1]::Create(); $text=[Text.StringBuilder]::new()
        foreach ($file in [IO.Directory]::EnumerateFiles($source,'*',[IO.SearchOption]::AllDirectories) | Sort-Object) {
            $info=[IO.FileInfo]::new($file)
            $null=$text.Append($file.Substring($source.Length+1)).Append('|').Append($info.Length).Append('|').Append($info.LastWriteTimeUtc.Ticks).Append("`n")
        }
        $key=([BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($text.ToString()))) -replace '-','').Substring(0,16).ToLowerInvariant()
        $toWsl={ param($path) $full=[IO.Path]::GetFullPath($path); '/mnt/' + $full.Substring(0,1).ToLowerInvariant() + ($full.Substring(2) -replace '\\','/') }
        # The WSL worker directory is machine-wide; namespace it by the same
        # worktree-specific memstick key used by the Windows mutex.
        $worker = 'w' + $lockKey.ToLowerInvariant()
        $script = & $toWsl (Join-Path $PSScriptRoot 'ppsspp-headless.sh')
        & wsl.exe -e bash $script (& $toWsl $source) $key (& $toWsl $game) $worker (& $toWsl $run) $TimeoutSec ($(if ($Psp1000) { '1' } else { '0' }))
        if (Test-Path (Join-Path $run 'done.txt')) { 'done marker seen' }
        elseif (Test-Path (Join-Path $run 'error.txt')) { 'error.txt seen' }
        else { "no done.txt after headless run (limit $TimeoutSec s)" }
        "run: $run"
        if (Test-Path $log) { Get-Content $log -Tail 20 }
        return
    }
    # A boot whose memory map fails ("MemMap ... Failed at view") never starts the game and PPSSPP
    # stays open: it cost a 1,266 s timeout on 2026-11-16 with five agents running. Retry it once.
    for ($attempt = 1; $attempt -le 2; $attempt++) {
        if ($attempt -gt 1) {
            if (Test-Path -LiteralPath $capture) { Remove-Item -LiteralPath $capture -Recurse -Force }
            Move-Item -LiteralPath $log (Join-Path $run "ppsspp-attempt$($attempt-1).log") -Force
            "memory map failed at boot; retrying ($attempt/2)"
            Start-Sleep -Seconds 5
        }
        $proc = Start-Process $exe -ArgumentList @('--escape-exit', '--windowed', "--log=$log", (Join-Path $game 'EBOOT.PBP')) -WindowStyle Hidden -PassThru
        if ($Play) {
            "play pid: $($proc.Id)"
            "game: $game"
            "run: $run"
            if ($AliveSeconds -gt 0) {
                Start-Sleep -Seconds $AliveSeconds
                $proc.Refresh()
                "play alive: $(-not $proc.HasExited)"
                "play out: $(@(if (Test-Path -LiteralPath $capture) { Get-ChildItem -LiteralPath $capture | ForEach-Object Name }) -join ',')"
                if (Test-Path -LiteralPath $capture) { Copy-Item (Join-Path $capture '*') $run -Recurse -Force }
                if (-not $proc.HasExited) {
                    $proc.Kill()
                    if (-not $proc.WaitForExit(60000)) { throw 'PPSSPP did not exit; memstick remains in use' }
                }
            }
            return
        }
        # The game writes out/done.txt when its run is complete (PPSSPP returns to its menu on exit
        # instead of quitting), so stop as soon as the marker appears.
        $deadline = (Get-Date).AddSeconds($TimeoutSec)
        $bootFailed = $false; $polls = 0
        # error.txt (missing asset, assert) ends the run too: waiting for the timeout cost 18 min (2026-11-16).
        while (-not $proc.HasExited -and -not (Test-Path (Join-Path $capture 'done.txt')) -and
               -not (Test-Path (Join-Path $capture 'error.txt')) -and (Get-Date) -lt $deadline) {
            Start-Sleep -Milliseconds 250
            if ((++$polls % 8) -eq 0 -and -not (Test-Path $capture) -and (Test-Path $log) -and
                (Select-String -LiteralPath $log -Pattern 'MemMap\.cpp.*Failed at view' -Quiet)) { $bootFailed = $true; break }
        }
        if (-not $proc.HasExited) {
            Start-Sleep -Milliseconds 500  # let the game close its files
            $proc.Kill()
            if (-not $proc.WaitForExit(60000)) { throw 'PPSSPP did not exit; memstick remains in use' }
            if ($bootFailed) { 'memory map failed at boot (killed)' }
            elseif (Test-Path (Join-Path $capture 'done.txt')) { 'done marker seen' }
            elseif (Test-Path (Join-Path $capture 'error.txt')) { 'error.txt seen (killed)' }
            else { "timeout after $TimeoutSec s (killed)" }
        }
        if (-not $bootFailed) { break }
    }
    if (Test-Path $capture) { Copy-Item (Join-Path $capture '*') $run -Recurse -Force }
    if ($Diag -and (Test-Path (Join-Path $game 'diag'))) {
        Copy-Item (Join-Path $game 'diag') (Join-Path $run 'diag') -Recurse -Force
    }
    "run: $run"
    if (Test-Path $log) { Get-Content $log -Tail 20 }
} finally { $lock.ReleaseMutex(); $lock.Dispose() }
