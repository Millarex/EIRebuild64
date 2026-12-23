#requires -Version 7.6.10
#requires -PSEdition Core
param([Parameter(Mandatory=$true)][string]$OutputDirectory, [string]$PreparedRoot)
$ErrorActionPreference = 'Stop'
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$out = [IO.Path]::GetFullPath($OutputDirectory)
New-Item -ItemType Directory -Force -Path $out | Out-Null
$cache = if ($PreparedRoot) { [IO.Path]::GetFullPath($PreparedRoot) } else { $repo }
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.14.44.17.14.MFC -property installationPath
if (!$vs) { throw 'Visual Studio with MSVC 14.44 MFC is required.' }
# Reused /GL objects need the same toolset as build-local.ps1.
$version = (Get-ChildItem "$vs/VC/Tools/MSVC/14.44.*" -Directory | Sort-Object {[version]$_.Name} -Descending | Select-Object -First 1).Name
if (!$version) { throw 'Missing MSVC 14.44' }
$vc = Join-Path $vs "VC/Tools/MSVC/$version"
$sdk = Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10'
$sdkVersion = (Get-ChildItem (Join-Path $sdk 'Include') -Directory | Where-Object { Test-Path (Join-Path $_.FullName 'um/Windows.h') } | Sort-Object {[version]$_.Name} -Descending | Select-Object -First 1).Name
$env:INCLUDE = "$vc/include;$sdk/Include/$sdkVersion/ucrt;$sdk/Include/$sdkVersion/um;$sdk/Include/$sdkVersion/shared;$sdk/Include/$sdkVersion/winrt"
$env:LIB = "$vc/lib/x64;$sdk/Lib/$sdkVersion/ucrt/x64;$sdk/Lib/$sdkVersion/um/x64"
foreach ($name in 'CL','_CL_','LINK','_LINK_') { [Environment]::SetEnvironmentVariable($name,$null,'Process') }
$objectDir = Join-Path $cache 'out/obj/x64/Release/EI_Rebuild'
[xml]$project = Get-Content -LiteralPath (Join-Path $repo 'EI_Rebuild.vcxproj') -Raw -Encoding UTF8
$objects = @(
    foreach ($source in $project.Project.ItemGroup.ClCompile.Include) {
        if ($source -like 'external\recastnavigation\*\Source\*.cpp') {
            $object = Join-Path $objectDir ([IO.Path]::GetFileNameWithoutExtension($source) + '.obj')
            if (!(Test-Path -LiteralPath $object -PathType Leaf)) { throw "Missing Release x64 object: $object" }
            $object
        }
    }
)
if (!$objects.Count) { throw 'No Recast/Detour sources found in EI_Rebuild.vcxproj' }
$exe = Join-Path $out 'check-diagnostics-off.exe'
$arguments = @('/nologo','/std:c++17','/EHsc','/MT','/O2','/Gy','/W3','/DDT_POLYREF64','/DEID3D11_EMBEDDED','/D_CRT_SECURE_NO_WARNINGS',
    ('/I'+$repo),('/I'+(Join-Path $repo 'SDKs/dx7sdk/include')),('/I'+(Join-Path $repo 'external/owned-renderer/Source')),
    ('/Fo'+$out+'\'),('/Fe'+$exe),('/Fd'+(Join-Path $out 'check.pdb')))
# Only the preview phase evaluator is needed. The full renderer also requires the game host.
$arguments += @('tests/engine/check-diagnostics-off.cpp','Navigation/Build.cpp','Navigation/Geometry.cpp','Navigation/Query.cpp',
    'external/owned-renderer/Source/owned_visual_evaluation.cpp' | ForEach-Object { Join-Path $repo $_ })
$arguments += $objects
$arguments += @('/link','/OPT:REF','/LTCG','/SUBSYSTEM:CONSOLE','user32.lib','shell32.lib','bcrypt.lib','cabinet.lib','d3d11.lib','dxgi.lib')
& (Join-Path $vc 'bin/Hostx64/x64/cl.exe') @arguments *> (Join-Path $out 'compile.txt')
if ($LASTEXITCODE -ne 0) {
    Select-String -LiteralPath (Join-Path $out 'compile.txt') -Pattern 'error|LNK\d+' | Select-Object -First 20
    throw 'Diagnostics regression compilation failed'
}
foreach ($mode in 'off','on','background') {
    $flags = @()
    if ($mode -eq 'on') { $flags = @('--diagnostics') }
    if ($mode -eq 'background') { $flags = @('--background') }
    & $exe @flags *> (Join-Path $out ($mode+'.txt'))
    $code = $LASTEXITCODE
    Get-Content -LiteralPath (Join-Path $out ($mode+'.txt')) | Select-Object -Last 8
    if ($code -ne 0) { throw "Diagnostics regression failed: $mode" }
}
