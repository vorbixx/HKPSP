# PSP make with an input stamp (orchestrator 2026-11-15, user: "tests are too long"). A no-change
# `make` over /mnt/c costs 8-13 s per variant (6 variants per package = ~50 s, in 10 test modules).
# This wrapper hashes the build inputs with Windows git (tracked index + working-tree diff + untracked
# files under psp/, src/, include/) plus the make flags, and skips WSL make when the variant's output
# exists and was built from the same stamp. Any build writes the stamp for its output, so a build
# with other flags (e.g. PSP_LARGE_MEMORY=0) into the same output invalidates the cached one.
#   pwsh -NoProfile -File tools/psp/make.ps1 [PERF=1 [PERF_SWEEP=1]] [GPU_ATTRIB=1] [BUILD_PRX=1] [other make args]
#   -Force always runs make. Log of a real build: build/psp/logs/make-<variant>.log
param([switch]$Force, [Parameter(ValueFromRemainingArguments)][string[]]$Flags)
$ErrorActionPreference = 'Stop'
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$Flags = @($Flags | Where-Object { $_ })
$git = 'C:/Program Files/Git/cmd/git.exe'
$perf = $Flags -contains 'PERF=1'; $gpu = $Flags -contains 'GPU_ATTRIB=1'; $prx = $Flags -contains 'BUILD_PRX=1'
$sweep = $Flags -contains 'PERF_SWEEP=1'
$diag = $Flags -contains 'DIAG=1'
$variant = if ($diag) { 'diag' } elseif ($gpu) { 'gpu' } elseif ($sweep) { 'perf-sweep' } elseif ($perf) { 'perf' } else { 'game' }
if ($prx) { $variant += '-prx' }
$output = @{ 'game' = 'psp/EBOOT.PBP'; 'perf' = 'build/psp/EBOOT-PERF.PBP'; 'perf-sweep' = 'build/psp/EBOOT-PERF-SWEEP.PBP'; 'gpu' = 'build/psp/EBOOT-GPU.PBP'
    'diag' = 'build/psp/EBOOT-DIAG.PBP'; 'diag-prx' = 'build/psp/hkpsp-diag.prx'
    'game-prx' = 'psp/hkpsp.prx'; 'perf-prx' = 'build/psp/hkpsp-perf.prx'; 'gpu-prx' = 'build/psp/hkpsp-gpu.prx' }[$variant]
$stampDir = Join-Path $repo 'build/psp/stamps'; New-Item -ItemType Directory -Force $stampDir | Out-Null
$stampFile = Join-Path $stampDir "$variant.txt"
# make does not track CFLAGS: objects built with other flags (2026-12-03: SIM_TRACE=1 into game-prx)
# survive a later build. When the flags differ from the last build of this variant, rebuild everything.
$flagsFile = Join-Path $stampDir "$variant.flags"
$flagText = ($Flags | Sort-Object) -join ' '
$logDir = Join-Path $repo 'build/psp/logs'; New-Item -ItemType Directory -Force $logDir | Out-Null

function Get-InputStamp {
    $paths = @('psp', 'src', 'include')
    $text = [Text.StringBuilder]::new()
    [void]$text.AppendLine((& $git -C $repo ls-files -s -- @paths | Out-String))
    [void]$text.AppendLine((& $git -C $repo diff HEAD --no-color -- @paths | Out-String))
    foreach ($f in @(& $git -C $repo ls-files -o --exclude-standard -- @paths)) {
        $full = Join-Path $repo $f
        if (Test-Path -LiteralPath $full -PathType Leaf) { [void]$text.AppendLine("$f $((Get-FileHash -LiteralPath $full -Algorithm SHA256).Hash)") }
    }
    [void]$text.AppendLine(($Flags | Sort-Object) -join ' ')
    $sha = [Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($text.ToString()))) -replace '-', '' }
    finally { $sha.Dispose() }
}

# One build per output at a time in this tree (parallel tests share build/psp).
$key = [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes(($repo + '|' + $variant).ToLower()))).Replace('-', '').Substring(0, 16)
$mutex = [Threading.Mutex]::new($false, "hkpsp-make-$key")
[void]$mutex.WaitOne()
try {
    $stamp = Get-InputStamp
    $outPath = Join-Path $repo $output
    if (-not $Force -and (Test-Path -LiteralPath $outPath) -and (Test-Path -LiteralPath $stampFile) -and
        ((Get-Content -LiteralPath $stampFile -Raw).Trim() -eq $stamp)) {
        "make ${variant}: up to date (stamp)"; exit 0
    }
    Remove-Item -LiteralPath $stampFile -ErrorAction SilentlyContinue
    $wrapper = Join-Path $repo 'tools/psp/wsl-make.sh'
    $wslWrapper = '/mnt/' + $wrapper.Substring(0, 1).ToLower() + ($wrapper.Substring(2) -replace '\\', '/')
    $log = Join-Path $logDir "make-$variant.log"
    $makeArgs = @($Flags)
    # An empty flags file (default variant, no flags) makes Get-Content -Raw return nothing, and .Trim() on it threw (2026-12-05): read it as text.
    $previousFlags = if (Test-Path -LiteralPath $flagsFile) { [IO.File]::ReadAllText((Resolve-Path -LiteralPath $flagsFile).Path).Trim() } else { $null }
    if ($previousFlags -ne $flagText) { $makeArgs = @('-B') + $makeArgs }
    Remove-Item -LiteralPath $flagsFile -ErrorAction SilentlyContinue
    # HKPSP_REMOTE_MAKE=<bash script>: builds the plain game variant on another machine (called with the checkout's folder
    # name, brings psp/EBOOT.PBP and psp/hkpsp.elf back). 2026-12-26: builds here took an hour next to a package build,
    # three minutes there. A compile error is final; any other failure (machine off, no network) falls back to WSL.
    $remote = $env:HKPSP_REMOTE_MAKE; $built = $false
    if ($remote -and $variant -eq 'game' -and -not $flagText -and (Test-Path -LiteralPath $remote)) {
        $one = [Threading.Mutex]::new($false, 'Global\hkpsp-remote-build')
        try { [void]$one.WaitOne() } catch [Threading.AbandonedMutexException] { }
        try { & 'C:/Program Files/Git/bin/bash.exe' ($remote -replace '\\', '/') (Split-Path -Leaf $repo) *> $log; $code = $LASTEXITCODE }
        finally { $one.ReleaseMutex(); $one.Dispose() }
        if ($code -eq 0) { $built = $true }
        elseif (Select-String -LiteralPath $log -Pattern 'error:' -Quiet) { Get-Content -LiteralPath $log -Tail 30; throw "PSP make $variant failed: $code (log $log)" }
        else { "remote build not available ($((Get-Content -LiteralPath $log -Tail 1))); building in WSL" }
    }
    if (-not $built) {
    # 2026-12-19: the WSL VM sat at its 14 GB cap (vmmemWSL 14,084 MB) and stopped answering three times while
    # 9 sessions built at once, each make -j12. At most two WSL builds on the machine; named mutexes so a killed
    # build frees its slot (abandoned mutex).
    $wslSlot = $null
    while (-not $wslSlot) {
        foreach ($i in 0, 1) {
            $m = [Threading.Mutex]::new($false, "Global\hkpsp-wsl-build-$i")
            $got = $false
            try { $got = $m.WaitOne(0) } catch [Threading.AbandonedMutexException] { $got = $true }
            if ($got) { $wslSlot = $m; break } else { $m.Dispose() }
        }
        if (-not $wslSlot) { Start-Sleep -Seconds 5 }
    }
    # 2026-12-19: Ubuntu-24.04 lives on an old SATA hard disk (F:); the NVMe copy (N:) has the same ~/pspdev.
    try {
    & wsl -d $(if ($env:HKPSP_WSL_DISTRO) { $env:HKPSP_WSL_DISTRO } else { 'Ubuntu-24.04-N' }) -- bash $wslWrapper psp @makeArgs *> $log
    $code = $LASTEXITCODE
    } finally { $wslSlot.ReleaseMutex(); $wslSlot.Dispose() }
    }
    if ($code -ne 0) { Get-Content -LiteralPath $log -Tail 30; throw "PSP make $variant failed: $code (log $log)" }
    if (-not (Test-Path -LiteralPath $outPath)) { throw "PSP make ${variant}: missing output $output" }
    # Inputs changed during the build -> do not record a stamp that does not match the output.
    if ((Get-InputStamp) -eq $stamp) { Set-Content -LiteralPath $stampFile -Value $stamp -NoNewline }
    Set-Content -LiteralPath $flagsFile -Value $flagText -NoNewline
    "make ${variant}: built"
} finally { $mutex.ReleaseMutex(); $mutex.Dispose() }
