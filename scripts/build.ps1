<#
.SYNOPSIS
    Integrates app/idfm into the Bruce submodule and builds/flashes it with PlatformIO.
.EXAMPLE
    .\scripts\build.ps1            # build
    .\scripts\build.ps1 -Upload    # build + flash
    .\scripts\build.ps1 -Monitor   # serial monitor
    .\scripts\build.ps1 -Clean     # clean build
#>
param(
    [string]$Env = 'lilygo-t-embed-cc1101',
    [switch]$Upload,
    [switch]$Monitor,
    [switch]$Clean,
    [string]$Port
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'tools.ps1')
$Bruce = Join-Path $Root 'bruce'
$Py    = Join-Path $ToolsDir 'python\tools\python.exe'

if (-not (Test-Path $Py)) { throw 'Toolchain missing: run .\scripts\setup.ps1 first.' }
if (-not (Test-Path "$Bruce\platformio.ini")) { throw 'Bruce submodule missing: run .\scripts\setup.ps1 first.' }

# Everything (PlatformIO core, toolchains, libdeps, build) lives in .tools\ (git-ignored).
# Some library files sit ~190 characters deep under libdeps: with MAX_PATH = 260 the repo
# itself must stay on a short path (e.g. C:\dev\idfm).
if ($Root.Length -gt 60) {
    Write-Warning "Repo path is $($Root.Length) chars long: the build may hit the Windows 260-char path limit. Prefer a short path such as C:\dev\idfm."
}
# Bruce's patch.py builds an unquoted objcopy command line: a space in the path breaks it.
if ($Root.Contains(' ')) {
    Write-Warning "Repo path contains a space ('$Root'): Bruce's build scripts may fail. Prefer a path such as C:\dev\idfm."
}
Set-PlatformIOEnv
$Ws = $env:PLATFORMIO_WORKSPACE_DIR
New-Item -ItemType Directory -Force $Ws | Out-Null
# Bruce's scripts hard-code `.pio/libdeps`: bruce\.pio is a junction to the workspace.
$dotPio = Join-Path $Bruce '.pio'
$item = Get-Item $dotPio -Force -ErrorAction SilentlyContinue
if ($item -and -not ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
    Remove-Item -Recurse -Force $dotPio
} elseif ($item -and $item.Target -and ($item.Target | Select-Object -First 1) -ne $Ws) {
    $item.Delete()   # stale junction (repo moved / old location): remove the link only
}
if (-not (Test-Path $dotPio)) { New-Item -ItemType Junction -Path $dotPio -Target $Ws | Out-Null }
Write-Host "==> PlatformIO core: $env:PLATFORMIO_CORE_DIR"

# ESP-IDF tools refuse to install when MSYS/MinGW vars are present (inherited from Git Bash terminals)
Get-ChildItem env: | Where-Object { $_.Name -match '^(MSYSTEM.*|MINGW_.*)$' } | ForEach-Object {
    Remove-Item "env:$($_.Name)"
}
# Bruce's build scripts call `pio` directly, but pio.exe can be blocked by local policy
# ("Access is denied"): put a pio.cmd shim running `python -m platformio` first in PATH.
$shim = Join-Path $ToolsDir 'shim'
New-Item -ItemType Directory -Force $shim | Out-Null
Set-Content -Encoding ascii (Join-Path $shim 'pio.cmd') "@`"$Py`" -m platformio %*"
$env:PATH = "$shim;" + (Join-Path $ToolsDir 'python\tools\Scripts') + ';' + $env:PATH
# Same block for the platform's penv\Scripts\esptool.exe (bootloader/firmware .bin generation):
# this post script runs it through the penv Python. Appended to Bruce's own extra_scripts.
$env:PLATFORMIO_EXTRA_SCRIPTS = 'post:' + (Join-Path $PSScriptRoot 'pio_esptool_shim.py')
# cmd.exe 8191-char limit (ldgen of the TLS 1.3 libraries): long commands run without cmd /C.
$env:PLATFORMIO_EXTRA_SCRIPTS += "`npost:" + (Join-Path $PSScriptRoot 'pio_longcmd_shim.py')

# Bruce's patch.py weakens a symbol of libnet80211.a via `pio pkg exec`. If that call failed,
# the original is left renamed to .old with the ".patched" flag set: redo it with objcopy.
$pkgs    = Join-Path $env:PLATFORMIO_CORE_DIR 'packages'
$fwLib   = Join-Path $pkgs 'framework-arduinoespressif32-libs\esp32s3\lib'
$objcopy = Join-Path $pkgs 'toolchain-xtensa-esp-elf\bin\xtensa-esp32s3-elf-objcopy.exe'
if ((Test-Path "$fwLib\libnet80211.a.old") -and -not (Test-Path "$fwLib\libnet80211.a") -and (Test-Path $objcopy)) {
    & $objcopy --weaken-symbol=ieee80211_raw_frame_sanity_check "$fwLib\libnet80211.a.old" "$fwLib\libnet80211.a"
    if ($LASTEXITCODE -ne 0) { throw 'Failed to repair libnet80211.a' }
    Write-Host '==> Repaired libnet80211.a (Bruce patch.py)'
}

# 1. Link our module into Bruce's source tree
$link = Join-Path $Bruce 'src\modules\idfm'
$appDir = Join-Path $Root 'app\idfm'
$item = Get-Item $link -Force -ErrorAction SilentlyContinue
if ($item -and ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -and
    ($item.Target | Select-Object -First 1) -ne $appDir) {
    $item.Delete()   # stale junction (repo moved / other clone): remove the link only
    $item = $null
}
if (-not $item) {
    New-Item -ItemType Junction -Path $link -Target $appDir | Out-Null
    Write-Host "==> Linked $link"
}

# 2. Apply patches (idempotent). --ignore-whitespace: the patches are stored with CRLF while
# Bruce's files are LF or CRLF depending on core.autocrlf.
Get-ChildItem (Join-Path $Root 'patches') -Filter *.patch -ErrorAction SilentlyContinue | Sort-Object Name | ForEach-Object {
    $ErrorActionPreference = 'Continue'
    git -C $Bruce apply --ignore-whitespace --reverse --check $_.FullName 2>&1 | Out-Null
    $ErrorActionPreference = 'Stop'
    if ($LASTEXITCODE -eq 0) { Write-Host "==> Already applied: $($_.Name)"; return }
    git -C $Bruce apply --ignore-whitespace $_.FullName
    if ($LASTEXITCODE -ne 0) { throw "Patch failed: $($_.Name)" }
    Write-Host "==> Applied: $($_.Name)"
}

# 3. Arduino-ESP32 libraries with TLS 1.3 (the PRIM API refuses TLS 1.2): rebuilt once by a
# separate project, see scripts\tls13libs\platformio.ini.
if (-not $Monitor) {
    $libsChip = Join-Path $env:PLATFORMIO_CORE_DIR 'packages\framework-arduinoespressif32-libs\esp32s3'
    $libsPrj = Join-Path $ToolsDir 'tls13libs'
    # Stamp written by tls13libs\restore_options.py once the nested mbedTLS libraries (fix_libs.py)
    # and the prebuilt components' options are installed: the platform's HybridCompile alone
    # leaves the old mbedTLS libraries and drops the Arduino TinyUSB / camera / Matter options.
    # build.ps1 then appends the custom_sdkconfig it was built with: changing that setting rebuilds.
    $stamp = Join-Path $libsChip 'idfm_tls13.stamp'
    $iniSrc = Get-Content -Raw (Join-Path $PSScriptRoot 'tls13libs\platformio.ini')
    $sdkSig = 'custom_sdkconfig: ' + ([regex]::Match($iniSrc, '(?m)^custom_sdkconfig =\r?\n((?:\t.*\r?\n?)+)').Groups[1].Value -replace '\r', '').Trim()
    $hasTls13 = { (Test-Path $stamp) -and ((Get-Content -Raw $stamp) -replace '\r', '').Contains($sdkSig) }
    if (-not (& $hasTls13)) {
        Write-Host '==> Rebuilding the Arduino-ESP32 libraries with TLS 1.3 (once, long)'
        # Without sdkconfig.defaults the platform redoes the HybridCompile (a previous incomplete
        # attempt may have left the libraries half replaced).
        Remove-Item (Join-Path $libsPrj 'sdkconfig.defaults') -Force -ErrorAction SilentlyContinue
        Remove-Item $stamp, (Join-Path $libsChip 'idfm_mbedtls.copied') -Force -ErrorAction SilentlyContinue
        New-Item -ItemType Directory -Force (Join-Path $libsPrj 'src') | Out-Null
        Copy-Item (Join-Path $PSScriptRoot 'tls13libs\src\main.cpp') (Join-Path $libsPrj 'src') -Force
        Copy-Item (Join-Path $PSScriptRoot 'tls13libs\fix_libs.py') $libsPrj -Force
        $ini = (Get-Content -Raw (Join-Path $PSScriptRoot 'tls13libs\platformio.ini')).Replace('__BRUCE__', $Bruce.Replace('\', '/'))
        [IO.File]::WriteAllText((Join-Path $libsPrj 'platformio.ini'), $ini, (New-Object Text.UTF8Encoding $false))
        $ErrorActionPreference = 'Continue'
        # The platform ends with a child `pio.exe run` (blocked here): only the copied libraries matter.
        & $Py -m platformio run -d $libsPrj -e tls13libs
        # Memory type: board_build.arduino.memory_type of scripts\tls13libs\platformio.ini
        & $Py -I (Join-Path $PSScriptRoot 'tls13libs\restore_options.py') $libsChip 'qio_opi'
        $ErrorActionPreference = 'Stop'
        if (-not (Test-Path $stamp)) { throw 'TLS 1.3 libraries were not installed (see the output above).' }
        Add-Content -Encoding utf8 $stamp $sdkSig
    }
    # Bruce's env has the same custom_sdkconfig (patches\0004): with this file (hash of it) the
    # platform keeps the rebuilt libraries instead of reinstalling or recompiling them.
    $defaults = Join-Path $libsPrj 'sdkconfig.defaults'
    if (Test-Path $defaults) { Copy-Item $defaults (Join-Path $Bruce 'sdkconfig.defaults') -Force }
}

# 4. PlatformIO
$pioArgs = @('run', '-d', $Bruce, '-e', $Env)
if ($Clean)   { $pioArgs += @('-t', 'clean') }
if ($Upload)  { $pioArgs += @('-t', 'upload') }
if ($Port)    { $pioArgs += @('--upload-port', $Port) }
if ($Monitor -and -not $Upload -and -not $Clean) {
    $pioArgs = @('device', 'monitor', '-d', $Bruce, '-e', $Env)
    if ($Port) { $pioArgs += @('-p', $Port) }
}
Write-Host "==> pio $($pioArgs -join ' ')"
# python -m platformio: pio.exe launcher can be blocked by local policy.
# 'Continue': when output is redirected, PS 5.1 would turn pio's stderr into a fatal error.
$ErrorActionPreference = 'Continue'
& $Py -m platformio @pioArgs
exit $LASTEXITCODE
