#requires -Version 7.6.10
#requires -PSEdition Core
# Links one check from this folder with the game code and runs it. Needs a finished build-local.cmd build.
param([Parameter(Mandatory=$true)][string]$Name, [switch]$BuildOnly,
    [Parameter(ValueFromRemainingArguments=$true)][string[]]$CheckArguments)
$ErrorActionPreference = 'Stop'
$repo = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
$source = Join-Path $PSScriptRoot "$Name.cpp"
if (!(Test-Path -LiteralPath $source -PathType Leaf)) { throw "Unknown check: $Name" }
if (Test-Path -LiteralPath (Join-Path $PSScriptRoot "$Name.vcxproj")) { throw "$Name has its own project. Build it with MSBuild." }
$entry = if (Select-String -LiteralPath $source -Pattern '^int wmain\(' -Quiet) { 'wmainCRTStartup' } else { 'mainCRTStartup' }
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.14.44.17.14.MFC -property installationPath
if (!$vs) { throw 'Visual Studio with MSVC 14.44 MFC is required.' }
$version = (Get-ChildItem "$vs/VC/Tools/MSVC/14.44.*" -Directory | Sort-Object {[version]$_.Name} -Descending | Select-Object -First 1).Name
if (!$version) { throw 'Missing MSVC 14.44' }
$env:EIPowerShell = Join-Path $PSHOME 'pwsh.exe'
foreach ($key in 'CL','_CL_','LINK','_LINK_') { [Environment]::SetEnvironmentVariable($key,$null,'Process') }
# Same options as build-local.ps1, so the objects of the game build are reused.
& "$vs/MSBuild/Current/Bin/amd64/MSBuild.exe" (Join-Path $repo 'EI_Rebuild.vcxproj') /nologo /nr:false /m:4 /v:minimal `
    /p:Configuration=Release /p:Platform=x64 /p:PreferredToolArchitecture=x64 "/p:VCToolsVersion=$version" `
    "/p:ForceImportBeforeCppTargets=$(Join-Path $PSScriptRoot 'HostCheck.targets')" "/p:RenderCheck=$Name" "/p:RenderCheckEntry=$entry"
if ($LASTEXITCODE) { throw "MSBuild failed ($LASTEXITCODE)" }
$exe = Join-Path $repo "out/x64/Release/checks/$Name.exe"
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw "Missing check: $exe" }
if ($BuildOnly) { Write-Host "Built: $exe"; return }
& $exe @CheckArguments
if ($LASTEXITCODE) { throw "$Name failed ($LASTEXITCODE)" }
Write-Host "$Name passed"
