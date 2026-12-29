# Fails if the program needs a DLL that a clean Windows does not have.
param([Parameter(Mandatory)][string]$Exe)
$ErrorActionPreference = 'Stop'

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$dumpbin = & $vswhere -latest -find 'VC\Tools\MSVC\**\bin\Hostx64\x64\dumpbin.exe' | Select-Object -First 1
if (-not $dumpbin) { throw 'dumpbin.exe not found' }

$output = & $dumpbin /nologo /dependents $Exe
if ($LASTEXITCODE -ne 0) { throw 'dumpbin failed' }
$dlls = $output | ForEach-Object { $_.Trim() } | Where-Object { $_ -match '^\S+\.dll$' }
if (-not $dlls) { throw 'no dependencies listed; has the dumpbin output changed?' }
$dlls

# The build machine has the Visual C++ runtime in System32, a clean one may not,
# so those names are rejected even though they are found there.
$bad = $dlls | Where-Object {
    $_ -match '^(vcruntime|msvcp|concrt|vccorlib|ucrtbased|api-ms-win-crt)' -or
    -not (($_ -match '^(api|ext)-ms-') -or (Test-Path "$env:SystemRoot\System32\$_"))
}
if ($bad) { throw "Not part of Windows: $($bad -join ', ')" }
