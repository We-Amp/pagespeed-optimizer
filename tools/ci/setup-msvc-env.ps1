# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2024-2026 We-Amp B.V.
#
# setup-msvc-env.ps1 - put the MSVC x64 developer environment (INCLUDE, LIB and
# PATH) in GITHUB_ENV for the later steps of a Windows build job.
#
# Bazel passes these three to its actions (.bazelrc, --action_env). The
# CMake-built codecs need rc.exe and mt.exe from the Windows SDK, which only
# the vcvars PATH has. One script for every job that builds with Bazel in
# later steps, so that the jobs cannot drift apart.
#
# Usage: setup-msvc-env.ps1 (reads and writes the job environment)
$ErrorActionPreference = 'Continue'
# Source vcvars64 and export INCLUDE/LIB/PATH for the later steps.
$vsDir = $null
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (Test-Path -LiteralPath $vswhere) {
  $vsDir = & $vswhere -latest -property installationPath 2>$null
}
if (-not $vsDir -or -not (Test-Path -LiteralPath "$vsDir\VC\Auxiliary\Build\vcvars64.bat")) {
  # Fallback: probe the usual installation directories.
  $vsDir = @(
    (Join-Path $env:ProgramFiles 'Microsoft Visual Studio\2022\Community'),
    (Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\2022\BuildTools'),
    (Join-Path $env:ProgramFiles 'Microsoft Visual Studio\2022\BuildTools'),
    (Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\2022\Community')
  ) | Where-Object { Test-Path -LiteralPath "$_\VC\Auxiliary\Build\vcvars64.bat" } | Select-Object -First 1
}
if (-not $vsDir) { Write-Host "::error::no Visual Studio installation found"; exit 1 }
$vcvars = "$vsDir\VC\Auxiliary\Build\vcvars64.bat"
# Full path: an MSYS2 cmd on PATH would shadow System32\cmd.exe.
& "$($env:SystemRoot)\System32\cmd.exe" /c "`"$vcvars`" >nul 2>&1 && set" | ForEach-Object {
  if ($_ -match '^PATH=(.*)$') {
    $vcPath = $Matches[1]
  } elseif ($_ -match '^(INCLUDE|LIB)=(.*)$') {
    "$($Matches[1])=$($Matches[2])" | Out-File -FilePath $env:GITHUB_ENV -Encoding utf8 -Append
  }
}
# MSYS2 coreutils and Ninja go on PATH for the genrule cmake builds.
$extra = Join-Path $env:SystemDrive 'msys64\usr\bin'
$ninja = Get-Command ninja -ErrorAction SilentlyContinue
if ($ninja) { $extra = "$extra;" + (Split-Path $ninja.Source) }
# One PATH line: the vcvars PATH (MSVC and Windows Kits tools, plus the
# original PATH) behind MSYS2 and Ninja. A later line would override it.
if (-not $vcPath) { $vcPath = $env:PATH }
"PATH=$extra;$vcPath" | Out-File -FilePath $env:GITHUB_ENV -Encoding utf8 -Append
exit 0
