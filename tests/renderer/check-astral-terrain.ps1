#requires -Version 7.6.10
#requires -PSEdition Core
param([Parameter(Mandatory=$true)][string]$OutputDirectory,[string]$ProfileDirectory)
$ErrorActionPreference='Stop'
$repo=[IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$out=[IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force -Path $out | Out-Null
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$ver=(Get-Content (Join-Path $vs 'VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt') -Raw).Trim()
$vc=Join-Path $vs "VC/Tools/MSVC/$ver"
$sdk=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$sv=(Get-ChildItem "$sdk/Include" -Directory | Where-Object {Test-Path "$($_.FullName)/um/Windows.h"} | Sort-Object {[version]$_.Name} -Descending | Select-Object -First 1).Name
$env:INCLUDE="$vc/include;$sdk/Include/$sv/ucrt;$sdk/Include/$sv/um;$sdk/Include/$sv/shared;$sdk/Include/$sv/winrt"
$env:LIB="$vc/lib/x64;$sdk/Lib/$sv/ucrt/x64;$sdk/Lib/$sv/um/x64"
$exe=Join-Path $out 'check-astral-terrain.exe'
& "$vc/bin/Hostx64/x64/cl.exe" /nologo /std:c++17 /EHsc /MT /O2 /DNOMINMAX /DEID3D11_EMBEDDED "/I$repo/external/owned-renderer/Source" "/Fo$out/" "/Fe$exe" "$repo/tests/renderer/check-astral-terrain.cpp" /link d3d11.lib d3dcompiler.lib *> "$out/compile.txt"
if($LASTEXITCODE -ne 0){Get-Content "$out/compile.txt";throw 'Astral check compile failed'}
if($ProfileDirectory){& $exe $out ([IO.Path]::GetFullPath($ProfileDirectory)) *> "$out/profile-result.txt"; Get-Content "$out/profile-result.txt"; if($LASTEXITCODE -ne 0){throw "Profile check failed"}; return}
& $exe $out *> "$out/result.txt"
Get-Content "$out/result.txt"
if($LASTEXITCODE -ne 0){throw 'Astral check failed'}
