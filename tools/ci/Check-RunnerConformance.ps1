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
      * gperf.exe is reachable for the genrules and runs: beside the bash
        Bazel runs them with (the jobs pick a bash.exe in CI_WIN_TOOLS_DIR,
        then MSYS2's, then Git for Windows' bash, and set BAZEL_SH to it), or
        on the PATH the jobs hand Bazel (CI_WIN_TOOLS_DIR and MSYS2's
        usr\bin ahead of the runner's PATH). Only on that PATH and not
        beside the bash is a warning;
      * git on PATH;
      * CI_SLOT_CPUS, when set, is a positive integer (the build steps of
        both tiers fail on it otherwise);
      * Visual Studio with vcvars64.bat (vswhere, then the usual
        installation directories, like the build step).
    Warnings only (a contract without a job line that enforces it, or not yet
    proven under the runner service account):
      * git core.longpaths is not true (docs/ci/runner-environment.md);
      * free space on the workspace drive or the Bazel output root drive
        (CI_WIN_BAZEL_OUTPUT_ROOT) below CI_MIN_FREE_GB (default 10) GiB.

    A failure prints
      ::error title=Runner nonconformant::INFRA: runner nonconformant: <what> ...
    a warning prints ::warning; both add a job summary line. Exit 1 after all
    checks ran when any check failed. No variable value or tool location is
    printed. On a hosted runner it does nothing.
    Local, no network, well under five seconds on a healthy runner.

    Mode: RUNNER_CONFORMANCE (the workflows pass the repository variable of
    that name), matched case-insensitively after trimming:
      enforce  (also unset or empty) as above;
      warn     a check that would fail prints
               ::warning title=Runner nonconformant (not enforced)::INFRA: ...
               and the same summary line; the script always exits 0, an
               unexpected error or a bad argument included;
      off      one line, exit 0, before any check.
    Any other value means enforce, with one warning naming the accepted
    values.

.PARAMETER Class
    build: jobs that build or test with Bazel (fleet-windows).

.PARAMETER ToolchainAdvisory
    For the full tier's Windows build: it installs bazelisk through npm when
    no launcher is on PATH and hands Bazel MSYS2's bash from its fixed path,
    so a missing launcher and that bash without gperf.exe are warnings
    there. Its CI_SLOT_CPUS check stays a failure: that build step fails on
    an invalid value too.
#>
param(
    [string]$Class,
    [switch]$ToolchainAdvisory,
    [Parameter(ValueFromRemainingArguments = $true)]
    [string[]]$Rest
)

$ErrorActionPreference = 'Continue'

# Mode first, so warn can cover everything after it.
$mode = "$env:RUNNER_CONFORMANCE".Trim().ToLowerInvariant()
$modeUnknown = $false
if ($mode -eq '' -or $mode -eq 'enforce') { $mode = 'enforce' }
elseif ($mode -ne 'warn' -and $mode -ne 'off') { $mode = 'enforce'; $modeUnknown = $true }
if ($mode -eq 'off') {
    Write-Host 'runner conformance: off (RUNNER_CONFORMANCE), nothing checked'
    exit 0
}
# Exit with $Code, except in warn mode, which never fails the step.
function Finish([int]$Code) { if ($mode -eq 'warn') { exit 0 } else { exit $Code } }
trap {
    Write-Host "::warning title=Runner conformance::runner conformance: the script stopped on an unexpected error"
    Finish 1
}

if ((@('build') -notcontains $Class) -or $Rest) {
    Write-Host "usage: Check-RunnerConformance.ps1 -Class build"
    Finish 2
}

if ($env:RUNNER_ENVIRONMENT -eq 'github-hosted') {
    Write-Host 'runner conformance: hosted runner, nothing to check'
    exit 0
}

$runner = if ($env:RUNNER_NAME) { $env:RUNNER_NAME } else { 'unknown' }
$script:failures = 0
$script:warnings = 0
$script:checks = 0

function Add-Summary([string]$Line) {
    if ($env:GITHUB_STEP_SUMMARY) {
        try { Add-Content -LiteralPath $env:GITHUB_STEP_SUMMARY -Encoding utf8 -Value $Line } catch { }
    }
}

function Fail([string]$What) {
    $script:failures++
    $title = if ($mode -eq 'warn') { '::warning title=Runner nonconformant (not enforced)::' } else { '::error title=Runner nonconformant::' }
    Write-Host "${title}INFRA: runner nonconformant: $What (runner $runner, class $Class). Not a failure of the change; see docs/ci/runner-environment.md."
    Add-Summary "- INFRA: runner nonconformant: $What (runner ``$runner``, class ``$Class``)"
}

function Warn([string]$What) {
    $script:warnings++
    Write-Host "::warning title=Runner conformance::runner conformance: $What (runner $runner, class $Class). See docs/ci/runner-environment.md."
    Add-Summary "- WARN: runner conformance: $What (runner ``$runner``, class ``$Class``)"
}

function Test-PosInt([string]$Value) { return ($Value -match '^[1-9][0-9]{0,5}$') }

if ($modeUnknown) { Warn 'RUNNER_CONFORMANCE has an unknown value; accepted: enforce, warn, off. Enforcing' }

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
if (-not $bazel) {
    if ($ToolchainAdvisory) { Warn 'neither bazelisk nor bazel is on PATH (the job installs bazelisk through npm)' }
    else { Fail 'neither bazelisk nor bazel is on PATH (CI_WIN_TOOLS_DIR)' }
}

# The build jobs hand Bazel their PATH (--action_env=PATH): the
# CI_WIN_TOOLS_DIR entries ahead of the runner's PATH, with MSYS2's usr\bin
# in front. A genrule's plain `gperf` resolves
# there even under a bash without gperf.exe beside it.
function Find-GperfOnJobPath {
    $dirs = @($env:PATH -split ';') + @((Join-Path $env:SystemDrive 'msys64\usr\bin'))
    foreach ($d in $dirs) {
        if (-not $d) { continue }
        $g = Join-Path $d 'gperf.exe'
        if (Test-Path -LiteralPath $g -PathType Leaf) {
            $null = & $g --version 2>$null
            if ($LASTEXITCODE -eq 0) { return $g }
        }
    }
    return $null
}

# Bazel's bash and gperf, in the jobs' pick order.
$msysBash = Join-Path $env:SystemDrive 'msys64\usr\bin\bash.exe'
$gitBash = Join-Path $env:ProgramFiles 'Git\bin\bash.exe'
$order = @()
if ($ToolchainAdvisory) {
    # The full-tier build hands Bazel MSYS2's bash from its fixed path.
    $order += $msysBash
} else {
    foreach ($d in $toolDirs) { $order += (Join-Path $d 'bash.exe') }
    $order += $msysBash
    $order += $gitBash
}
function BashReport([string]$What) { if ($ToolchainAdvisory) { Warn $What } else { Fail $What } }
$script:checks++
$bash = $order | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
if (-not $bash) {
    BashReport 'no bash.exe for Bazel (CI_WIN_TOOLS_DIR or MSYS2 usr\bin)'
} else {
    $src = if ($bash -eq $msysBash) { 'the MSYS2 default' } elseif ($bash -eq $gitBash) { 'the Git for Windows fallback' } else { 'a bash.exe in CI_WIN_TOOLS_DIR' }
    $hint = if ($bash -match '\\Git\\') { " It looks like Git for Windows' bash." } else { '' }
    $gperf = Join-Path (Split-Path -Parent $bash) 'gperf.exe'
    if (-not (Test-Path -LiteralPath $gperf -PathType Leaf)) {
        if (Find-GperfOnJobPath) {
            # The job's PATH still finds MSYS2's gperf.
            Warn "Bazel's bash (from $src) is not MSYS2's: no gperf.exe beside it; the gperf genrules find gperf only through the job's PATH. List MSYS2's usr\bin in CI_WIN_TOOLS_DIR ahead of any other directory with a bash.exe.$hint"
        } else {
            BashReport "Bazel's bash (from $src) is not MSYS2's: no gperf.exe beside it, so the gperf genrules fail. List MSYS2's usr\bin in CI_WIN_TOOLS_DIR ahead of any other directory with a bash.exe.$hint"
        }
    } else {
        $null = & $gperf --version 2>$null
        if ($LASTEXITCODE -ne 0) { BashReport "gperf beside Bazel's bash (from $src) does not run (exit $LASTEXITCODE)" }
    }
}

# git with long paths.
$script:checks++
if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    Fail 'git is not on PATH'
} else {
    # --type=bool reads yes/on/1 as true. Unproven under the service
    # account, so a warning for now.
    $lp = "$(& git config --type=bool --get core.longpaths 2>$null)".Trim()
    if ($lp -ne 'true') { Warn 'git core.longpaths is not true for this account (docs/ci/runner-environment.md); deep vendored paths may fail to check out' }
}

# Slot budget.
$script:checks++
if ($env:CI_SLOT_CPUS -and -not (Test-PosInt $env:CI_SLOT_CPUS)) {
    Fail 'CI_SLOT_CPUS is set but is not a positive integer'
}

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
        if ($free -lt $floor) { Warn "only $free GiB free on drive ${dl}: (workspace or Bazel output root), below the floor of $floor GiB" }
    } catch {
        Warn "cannot read the free space of drive ${dl}: (workspace or Bazel output root)"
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
    if ($mode -eq 'warn') {
        Write-Host "runner conformance: $($script:failures) of $($script:checks) checks would fail (not enforced), $($script:warnings) warnings, on runner $runner (class $Class)"
        exit 0
    }
    Write-Host "runner conformance: $($script:failures) of $($script:checks) checks failed, $($script:warnings) warnings, on runner $runner (class $Class)"
    exit 1
}
Write-Host "runner conformance ok: $($script:checks) checks, $($script:warnings) warnings, class $Class"
exit 0
