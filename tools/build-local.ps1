# Bootstrap from Windows PowerShell, including terminals opened by CLion.
param([switch]$Check,[switch]$Tracy)
$ErrorActionPreference='Stop'
if ($PSVersionTable.PSVersion -lt [version]'7.6.10') {
    $candidates = @($env:EI_POWERSHELL)
    $candidates += @(Get-Command pwsh.exe -All -ErrorAction SilentlyContinue | ForEach-Object Source)
    $candidates += @("$env:ProgramFiles\PowerShell\7\pwsh.exe")
    if ($PSVersionTable.PSEdition -eq 'Desktop') {
        try {
            $candidates += @(Get-AppxPackage 'OpenAI.CodexPrimaryRuntime*' -ErrorAction Stop |
                Sort-Object {[version]$_.Version} -Descending |
                ForEach-Object {Join-Path $_.InstallLocation 'dependencies\native\powershell\pwsh.exe'})
        } catch { Write-Verbose "Optional runtime discovery unavailable: $_" }
    }
    foreach ($candidate in $candidates) {
        if (!$candidate -or !(Test-Path -LiteralPath $candidate -PathType Leaf)) {continue}
        $ver = & $candidate -NoProfile -Command '$PSVersionTable.PSVersion.ToString()'
        if ($LASTEXITCODE -eq 0 -and [version]$ver -ge [version]'7.6.10') {
            & $candidate -NoProfile -ExecutionPolicy Bypass -File $PSCommandPath @PSBoundParameters
            exit $LASTEXITCODE
        }
    }
    throw 'Set EI_POWERSHELL to the full path of pwsh.exe 7.6.10 or later.'
}
$repo = Split-Path $PSScriptRoot
$root = Split-Path $repo
$project = Join-Path $repo 'EI_Rebuild.vcxproj'
if ($Tracy) {
    $revision='f2a4f2529e7e71844c9e434b877770a21ecf7587'
    $archive="$repo/dependencies/tracy-$revision.zip"
    $client="$repo/dependencies/tracy-$revision/public/TracyClient.cpp"
    if (!(Test-Path -LiteralPath $client)) {
        if ($Check) {throw 'Tracy client missing. Run build-local.cmd -Tracy to fetch it.'}
        if (!(Test-Path -LiteralPath $archive)) {
            Invoke-WebRequest "https://codeload.github.com/wolfpld/tracy/zip/$revision" -OutFile $archive
        }
        if ((Get-FileHash $archive).Hash -ne 'FDF1797AC3D6AC431E05068140656BEFB43C17305C27173E567C1AD46BBC9F25') {throw 'Tracy archive hash mismatch'}
        & tar.exe -xf $archive -C "$repo/dependencies" "tracy-$revision/public" "tracy-$revision/LICENSE"
        if ($LASTEXITCODE -or !(Test-Path -LiteralPath $client)) {throw 'Tracy extraction failed'}
    }
}
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.14.44.17.14.MFC -property installationPath
if (!$vs) {throw 'Visual Studio with MSVC 14.44 MFC is required.'}
$msbuild = "$vs\MSBuild\Current\Bin\amd64\MSBuild.exe"
$vc = (Get-ChildItem "$vs/VC/Tools/MSVC/14.44.*" -Directory | Sort-Object {[version]$_.Name} -Descending | Select-Object -First 1).Name
if (!$vc) {throw 'Missing MSVC 14.44'}
$env:EIPowerShell = Join-Path $PSHOME 'pwsh.exe'
foreach ($key in 'CL','_CL_','LINK','_LINK_') {[Environment]::SetEnvironmentVariable($key,$null,'Process')}
$options = @('/nologo','/nr:false','/p:Configuration=Release','/p:Platform=x64','/p:PreferredToolArchitecture=x64',"/p:VCToolsVersion=$vc")
if ($Tracy) { $options += '/p:EITracy=true'; Write-Host 'Tracy 0.15.0 enabled (localhost, on demand)' }
Write-Host "Release x64 | MSVC $vc | PowerShell $($PSVersionTable.PSVersion)"
& "$PSScriptRoot/prepare-worktree.ps1" -WorkspaceRoot $root -VSInstallDir $vs -CheckOnly
$meta = & $msbuild $project @options '-getProperty:TargetPath,PlatformToolset,VCToolsVersion' '-getItem:ProjectReference' | Out-String | ConvertFrom-Json
if ($LASTEXITCODE -or $meta.Properties.PlatformToolset -ne 'v143' -or $meta.Properties.VCToolsVersion -ne $vc -or !$meta.Properties.TargetPath) {throw 'Unexpected MSBuild toolchain'}
foreach ($ref in $meta.Items.ProjectReference) {
    $path = $ref.FullPath
    $info = & $msbuild $path @options '-getProperty:EIPowerShell,NMakeBuildCommandLine,PlatformToolset' | Out-String | ConvertFrom-Json
    if ($LASTEXITCODE -or $info.Properties.EIPowerShell -ne $env:EIPowerShell -or $info.Properties.PlatformToolset -ne 'v143') {throw "Invalid project configuration: $path"}
    if ($path -like '*\luajit.vcxproj' -and !$info.Properties.NMakeBuildCommandLine.Contains($env:EIPowerShell)) {throw 'LuaJIT PowerShell path mismatch'}
    Write-Host "OK $path"
}
Write-Host "Inputs OK. Target: $($meta.Properties.TargetPath)"
if ($Check) {return}
$timer = [Diagnostics.Stopwatch]::StartNew()
$logDir = [IO.Directory]::CreateDirectory("$repo/out/logs")
$prefix = Join-Path $logDir.FullName "release-$(Get-Date -Format yyyyMMdd-HHmmss)"
$env:_MSPDBSRV_ENDPOINT_="EI-$([guid]::NewGuid().ToString('N'))"
Start-Transcript -Path "$prefix.console.log" | Out-Null
try {
    Write-Host "Logs: $prefix.*"
    & "$PSScriptRoot/prepare-worktree.ps1" -WorkspaceRoot $root -VSInstallDir $vs
    & $msbuild $project @options /t:Build /m:4 /v:minimal "/flp:logfile=$prefix.msbuild.log;verbosity=normal;encoding=UTF-8"
    if ($LASTEXITCODE) {throw "MSBuild failed ($LASTEXITCODE)"}
    if (!(Test-Path -LiteralPath $meta.Properties.TargetPath)) {throw 'Missing executable'}
    Write-Host "Built: $($meta.Properties.TargetPath)"
} finally {
    Write-Host "Elapsed: $($timer.Elapsed)"
    Stop-Transcript | Out-Null
}
