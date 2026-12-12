# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.

<#
.SYNOPSIS
    Runner conformance gate for the Windows build runner class.

.DESCRIPTION
    Runs as the first step after the checkout of every Windows build-runner
    job that builds or tests with Bazel, so a host whose tools or environment
    have drifted from docs/ci/runner-environment.md fails in seconds with an
    infrastructure message instead of failing a build or a test later. Twin
    of tools/ci/check-runner-conformance.sh.

    Tool locations are resolved the way the jobs resolve them: the
    directories of CI_WIN_TOOLS_DIR ahead of PATH. Only this process's PATH
    changes.

    Checks:
      * bazelisk or bazel on PATH (its version is checked by the build steps);
      * the bash Bazel runs genrules with is MSYS2's: gperf.exe sits beside
        it and runs. The jobs pick a bash.exe in CI_WIN_TOOLS_DIR, then
        MSYS2's, then Git for Windows' bash, and set BAZEL_SH to it. Git for
        Windows' bash has no gperf, so the gperf genrules fail;
      * git on PATH with core.longpaths true (the vendored tree needs long
        paths);
      * CI_SLOT_CPUS, when set, is a positive integer;
      * free space on the workspace drive and on the Bazel output root drive
        (CI_WIN_BAZEL_OUTPUT_ROOT) at least CI_MIN_FREE_GB (default 10) GiB;
      * Visual Studio with vcvars64.bat.

    Every failure prints one line
      ::error title=Runner nonconformant::INFRA: runner nonconformant: <what> ...
    and one line in the job summary; exit 1 after all checks ran. No variable
    value or tool location is printed. On a hosted runner it does nothing.
    Local, no network, well under five seconds on a healthy runner.

.PARAMETER Class
    build: jobs that build or test with Bazel (fleet-windows).
#>
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('build')]
    [string]$Class
)

$ErrorActionPreference = 'Continue'

if ($env:RUNNER_ENVIRONMENT -eq 'github-hosted') {
    Write-Host 'runner conformance: hosted runner, nothing to check'
    exit 0
}

$runner = if ($env:RUNNER_NAME) { $env:RUNNER_NAME } else { 'unknown' }
$script:failures = 0
$script:checks = 0

function Fail([string]$What) {
    $script:failures++
    Write-Host "::error title=Runner nonconformant::INFRA: runner nonconformant: $What (runner $runner, class $Class). Not a failure of the change; see docs/ci/runner-environment.md."
    if ($env:GITHUB_STEP_SUMMARY) {
        try {
            Add-Content -LiteralPath $env:GITHUB_STEP_SUMMARY -Encoding utf8 -Value "- INFRA: runner nonconformant: $What (runner ``$runner``, class ``$Class``)"
        } catch { }
    }
}

function Test-PosInt([string]$Value) { return ($Value -match '^[1-9][0-9]{0,5}$') }

# Resolve PATH the way the jobs do.
$toolDirs = @()
$missingDirs = 0
if ($env:CI_WIN_TOOLS_DIR) {
    foreach ($d in ($env:CI_WIN_TOOLS_DIR -split ';')) {
        if (-not $d) { continue }
        if (Test-Path -LiteralPath $d) { $toolDirs += $d } else { $missingDirs++ }
    }
}
if ($missingDirs -gt 0) {
    Write-Host "runner conformance: $missingDirs CI_WIN_TOOLS_DIR entries do not exist on this host (skipped, as the jobs skip them)"
}
if ($toolDirs.Count -gt 0) { $env:PATH = (($toolDirs -join ';') + ';' + $env:PATH) }

# Bazel launcher.
$script:checks++
$bazel = @('bazelisk', 'bazel') | Where-Object { Get-Command $_ -ErrorAction SilentlyContinue } | Select-Object -First 1
if (-not $bazel) { Fail 'neither bazelisk nor bazel is on PATH (CI_WIN_TOOLS_DIR)' }

# Bazel's bash and gperf, in the jobs' pick order.
$msysBash = Join-Path $env:SystemDrive 'msys64\usr\bin\bash.exe'
$gitBash = Join-Path $env:ProgramFiles 'Git\bin\bash.exe'
$order = @()
foreach ($d in $toolDirs) { $order += (Join-Path $d 'bash.exe') }
$order += $msysBash
$order += $gitBash
$script:checks++
$bash = $order | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
if (-not $bash) {
    Fail 'no bash.exe for Bazel (CI_WIN_TOOLS_DIR or MSYS2 usr\bin)'
} else {
    $src = if ($bash -eq $msysBash) { 'the MSYS2 default' } elseif ($bash -eq $gitBash) { 'the Git for Windows fallback' } else { 'a bash.exe in CI_WIN_TOOLS_DIR' }
    $hint = if ($bash -match '\\Git\\') { " It looks like Git for Windows' bash." } else { '' }
    $gperf = Join-Path (Split-Path -Parent $bash) 'gperf.exe'
    if (-not (Test-Path -LiteralPath $gperf -PathType Leaf)) {
        Fail "Bazel's bash (from $src) is not MSYS2's: no gperf.exe beside it, so the gperf genrules fail. List MSYS2's usr\bin in CI_WIN_TOOLS_DIR ahead of any other directory with a bash.exe.$hint"
    } else {
        $null = & $gperf --version 2>$null
        if ($LASTEXITCODE -ne 0) { Fail "gperf beside Bazel's bash (from $src) does not run (exit $LASTEXITCODE)" }
    }
}

# git with long paths.
$script:checks++
if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    Fail 'git is not on PATH'
} else {
    $lp = "$(& git config --get core.longpaths 2>$null)".Trim()
    if ($lp -ne 'true') { Fail 'git core.longpaths is not true in the configuration the runner service uses' }
}

# Slot budget.
$script:checks++
if ($env:CI_SLOT_CPUS -and -not (Test-PosInt $env:CI_SLOT_CPUS)) { Fail 'CI_SLOT_CPUS is set but is not a positive integer' }

# Free space.
$floor = 10
if ($env:CI_MIN_FREE_GB -and (Test-PosInt $env:CI_MIN_FREE_GB)) { $floor = [int]$env:CI_MIN_FREE_GB }
$outRoot = if ($env:CI_WIN_BAZEL_OUTPUT_ROOT) { $env:CI_WIN_BAZEL_OUTPUT_ROOT } else { Join-Path $env:SystemDrive 'b' }
$ws = if ($env:GITHUB_WORKSPACE) { $env:GITHUB_WORKSPACE } else { (Get-Location).Path }
$drives = @()
foreach ($p in @($ws, $outRoot)) {
    if ($p -match '^([A-Za-z]):') { $drives += ($Matches[1].ToUpper()) }
}
foreach ($dl in ($drives | Select-Object -Unique)) {
    $script:checks++
    try {
        $free = [math]::Floor((New-Object System.IO.DriveInfo($dl)).AvailableFreeSpace / 1GB)
        if ($free -lt $floor) { Fail "only $free GiB free on drive ${dl}: (workspace or Bazel output root), below the floor of $floor GiB" }
    } catch {
        Fail "cannot read the free space of drive ${dl}: (workspace or Bazel output root)"
    }
}

# Visual Studio with the C++ tools.
$script:checks++
$vsOk = $false
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (Test-Path -LiteralPath $vswhere) {
    $vsDir = @(& $vswhere -latest -property installationPath 2>$null) | Select-Object -First 1
    if ($vsDir -and (Test-Path -LiteralPath (Join-Path $vsDir 'VC\Auxiliary\Build\vcvars64.bat'))) { $vsOk = $true }
}
if (-not $vsOk) {
    # The jobs also probe the usual installation directories.
    foreach ($d in @((Join-Path $env:ProgramFiles 'Microsoft Visual Studio\2022\Community'),
                     (Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\2022\BuildTools'),
                     (Join-Path $env:ProgramFiles 'Microsoft Visual Studio\2022\BuildTools'),
                     (Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\2022\Community'))) {
        if (Test-Path -LiteralPath (Join-Path $d 'VC\Auxiliary\Build\vcvars64.bat')) { $vsOk = $true; break }
    }
}
if (-not $vsOk) { Fail 'no Visual Studio 2022 with vcvars64.bat found (vswhere)' }

if ($script:failures -gt 0) {
    Write-Host "runner conformance: $($script:failures) of $($script:checks) checks failed on runner $runner (class $Class)"
    exit 1
}
Write-Host "runner conformance ok: $($script:checks) checks, class $Class"
exit 0
