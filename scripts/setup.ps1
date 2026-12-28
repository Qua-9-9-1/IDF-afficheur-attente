<#
.SYNOPSIS
    One-time toolchain setup, entirely inside the repo (.tools\, git-ignored):
    portable Python, PlatformIO, Bruce submodule. Nothing is installed on the machine.
#>
$ErrorActionPreference = 'Continue' # see Assert-Exit in tools.ps1
. (Join-Path $PSScriptRoot 'tools.ps1')
Set-Location $Root

$py = Get-LocalPython
Write-Host "==> Python: $py"
# Pinned: PlatformIO core and Bruce's pioarduino platform must agree on the SCons version
# (6.1.19 -> tool-scons 4.8.1, like the platform; 6.2.x wants 4.11.1, both versions then fight
# over packages\tool-scons and the ESP-IDF rebuild needed for TLS 1.3 fails).
$pioVersion = '6.1.19'
& $py -c "import platformio, sys; sys.exit(platformio.__version__ != '$pioVersion')" 2>&1 | Out-Null
if ($LASTEXITCODE -ne 0) {
    Write-Host "==> Installing platformio $pioVersion into .tools\python"
    & $py -m pip install -q --disable-pip-version-check "platformio==$pioVersion" 2>&1 | ForEach-Object { "$_" }
    Assert-Exit "pip install platformio==$pioVersion"
}

Write-Host '==> Fetching Bruce submodule'
git submodule update --init --depth 1 bruce 2>&1 | ForEach-Object { "$_" }
Assert-Exit 'Fetching the Bruce submodule'

Write-Host '==> Done. Next: .\scripts\build.ps1 (firmware) or .\scripts\sim.ps1 (browser simulator)'
