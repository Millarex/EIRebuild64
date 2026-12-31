# Локальная сборка Release x64. Описание: BUILD.md. Файл хранится в UTF-8 с BOM, иначе Windows PowerShell 5.1 испортит русские сообщения.
# CmdletBinding нужен, чтобы неизвестный ключ был ошибкой, а не пропускался молча. Ключи проверяются только здесь, не в build-local.cmd.
# Selected ставит сам сценарий, когда уже перезапустил себя в выбранном PowerShell.
[CmdletBinding()]
param([switch]$Check,[switch]$Tracy,[switch]$NavBake,[switch]$ASan,[switch]$Selected)
$ErrorActionPreference='Stop'
if ($ASan -and ($Tracy -or $NavBake)) { Write-Host 'ОШИБКА: ключ -ASan нельзя сочетать с -Tracy и -NavBake.' -ForegroundColor Red; exit 1 }
function Get-PowerShellVersion([string]$path) {
    try {
        $text = & $path -NoProfile -Command '$v = $PSVersionTable.PSVersion; [string]$v.Major + [char]46 + $v.Minor'
        if ($LASTEXITCODE -eq 0) { return [version]([string]$text).Trim() }
    } catch { Write-Verbose "$_" }
    return $null
}
# Порядок: EI_POWERSHELL, установленный PowerShell 7, встроенный в Windows 5.1. PowerShell из приложения Codex не берём:
# он пропадёт вместе с приложением.
function Select-BuildPowerShell {
    if ($env:EI_POWERSHELL) {
        if (!(Test-Path -LiteralPath $env:EI_POWERSHELL -PathType Leaf)) { throw "EI_POWERSHELL указывает на файл, которого нет: $env:EI_POWERSHELL" }
        $version = Get-PowerShellVersion $env:EI_POWERSHELL
        if (!$version -or $version -lt [version]'5.1') { throw "PowerShell из EI_POWERSHELL не запускается или старше 5.1: $env:EI_POWERSHELL" }
        return $env:EI_POWERSHELL
    }
    $candidates = @(Get-Command pwsh.exe -All -CommandType Application -ErrorAction SilentlyContinue | ForEach-Object { $_.Path })
    $candidates += "$env:ProgramFiles\PowerShell\7\pwsh.exe", "$env:LOCALAPPDATA\Microsoft\WindowsApps\pwsh.exe"
    foreach ($candidate in $candidates) {
        if (!$candidate -or $candidate -match '(?i)[\\/](OpenAI\.[^\\/]*|\.?codex)[\\/]' -or !(Test-Path -LiteralPath $candidate -PathType Leaf)) { continue }
        $version = Get-PowerShellVersion $candidate
        if ($version -and $version.Major -ge 7) { return $candidate }
    }
    $builtin = "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe"
    if (Test-Path -LiteralPath $builtin -PathType Leaf) {
        $version = Get-PowerShellVersion $builtin
        if ($version -and $version -ge [version]'5.1') { return $builtin }
    }
    throw 'Не найден PowerShell для сборки. Подойдёт встроенный в Windows 5.1 или установленный 7: winget install Microsoft.PowerShell. Если он лежит в другом месте, укажите полный путь в переменной EI_POWERSHELL.'
}
if (!$Selected) {
    try { $shell = Select-BuildPowerShell }
    catch { Write-Host "ОШИБКА: $($_.Exception.Message)" -ForegroundColor Red; exit 1 }
    $arguments = @('-NoProfile','-ExecutionPolicy','Bypass','-File',$PSCommandPath,'-Selected')
    if ($Check) { $arguments += '-Check' }
    if ($Tracy) { $arguments += '-Tracy' }
    if ($NavBake) { $arguments += '-NavBake' }
    if ($ASan) { $arguments += '-ASan' }
    # Версии 5.1 и 7 не должны наследовать пути модулей друг друга.
    $modulePath = $env:PSModulePath
    $env:PSModulePath = $null
    try { & $shell @arguments } finally { $env:PSModulePath = $modulePath }
    exit $LASTEXITCODE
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
            Invoke-WebRequest -UseBasicParsing "https://codeload.github.com/wolfpld/tracy/zip/$revision" -OutFile $archive
        }
        if ((Get-FileHash $archive).Hash -ne 'FDF1797AC3D6AC431E05068140656BEFB43C17305C27173E567C1AD46BBC9F25') {throw 'Tracy archive hash mismatch'}
        & tar.exe -xf $archive -C "$repo/dependencies" "tracy-$revision/public" "tracy-$revision/LICENSE"
        if ($LASTEXITCODE -or !(Test-Path -LiteralPath $client)) {throw 'Tracy extraction failed'}
    }
}
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.14.44.17.14.MFC -property installationPath
if (!$vs) {throw 'Не найдена Visual Studio с набором MSVC 14.44 и MFC. В Visual Studio Installer нажмите «Изменить», откройте «Отдельные компоненты», найдите 14.44 и отметьте средства сборки x64/x86 и MFC этой версии.'}
$msbuild = "$vs\MSBuild\Current\Bin\amd64\MSBuild.exe"
$vc = (Get-ChildItem "$vs/VC/Tools/MSVC/14.44.*" -Directory | Sort-Object {[version]$_.Name} -Descending | Select-Object -First 1).Name
if (!$vc) {throw "В $vs нет набора MSVC 14.44"}
$env:EIPowerShell = Join-Path $PSHOME $(if ($PSVersionTable.PSEdition -eq 'Core') {'pwsh.exe'} else {'powershell.exe'})
foreach ($key in 'CL','_CL_','LINK','_LINK_') {[Environment]::SetEnvironmentVariable($key,$null,'Process')}
$options = @('/nologo','/nr:false','/p:Configuration=Release','/p:Platform=x64','/p:PreferredToolArchitecture=x64',"/p:VCToolsVersion=$vc")
# Список объектных файлов движка: из них собирается запекатель навигации.
if ($NavBake) { $options += '/p:EIExportNavBakeObjects=true' }
# Сборка для поиска ошибок памяти. Её файлы лежат отдельно, в out/x64/ASan и out/obj/x64/ASan: обычную она не портит.
$asanDll = "$vs\VC\Tools\MSVC\$vc\bin\Hostx64\x64\clang_rt.asan_dynamic-x86_64.dll"
if ($ASan) {
    foreach ($path in $asanDll, "$vs\VC\Tools\MSVC\$vc\lib\x64\clang_rt.asan_dynamic-x86_64.lib", "$vs\VC\Tools\MSVC\$vc\lib\x64\clang_rt.asan_static_runtime_thunk-x86_64.lib") {
        if (!(Test-Path -LiteralPath $path -PathType Leaf)) { throw "Не хватает AddressSanitizer для MSVC ${vc}: $path. В Visual Studio Installer нажмите «Изменить», откройте «Отдельные компоненты», найдите AddressSanitizer и отметьте «C++ AddressSanitizer». Если есть вариант с 14.44, нужен он." }
    }
    $options += "/p:ForceImportBeforeCppTargets=$PSScriptRoot\ASan.props"
    Write-Host 'AddressSanitizer включён: игра будет медленнее, результат в out/x64/ASan'
}
if ($Tracy) { $options += '/p:EITracy=true'; Write-Host 'Tracy 0.15.0 enabled (localhost, on demand)' }
Write-Host "Release x64 | MSVC $vc | PowerShell $($PSVersionTable.PSVersion) ($env:EIPowerShell)"
Write-Host "MSVC: $vs\VC\Tools\MSVC\$vc"
& "$PSScriptRoot/prepare-worktree.ps1" -WorkspaceRoot $root -VSInstallDir $vs -CheckOnly
$meta = & $msbuild $project @options '-getProperty:TargetPath,PlatformToolset,VCToolsVersion' '-getItem:ProjectReference'
$meta = $meta -join "`n" | ConvertFrom-Json
if ($LASTEXITCODE -or $meta.Properties.PlatformToolset -ne 'v143' -or $meta.Properties.VCToolsVersion -ne $vc -or !$meta.Properties.TargetPath) {throw 'Unexpected MSBuild toolchain'}
if ($ASan -and $meta.Properties.TargetPath -notlike '*\out\x64\ASan\*') {throw "tools/ASan.props не подключился, цель осталась прежней: $($meta.Properties.TargetPath)"}
foreach ($ref in $meta.Items.ProjectReference) {
    $path = $ref.FullPath
    $info = & $msbuild $path @options '-getProperty:EIPowerShell,NMakeBuildCommandLine,PlatformToolset'
    $info = $info -join "`n" | ConvertFrom-Json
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
    . "$PSScriptRoot/stale-objects.ps1"
    Remove-StaleObjects $repo
    & $msbuild $project @options /t:Build /m:4 /v:minimal /clp:Summary "/flp:logfile=$prefix.msbuild.log;verbosity=normal;encoding=UTF-8"
    if ($LASTEXITCODE) {throw "MSBuild failed ($LASTEXITCODE)"}
    if (!(Test-Path -LiteralPath $meta.Properties.TargetPath)) {throw 'Missing executable'}
    if ($ASan) { Copy-Item -LiteralPath $asanDll -Destination (Split-Path $meta.Properties.TargetPath) -Force }
    Write-Host "Built: $($meta.Properties.TargetPath)"
    if ($NavBake) {
        & $msbuild "$repo/EIRebuild64NavBake.vcxproj" @options /p:BuildProjectReferences=false /t:Build /m:4 /v:minimal "/flp:logfile=$prefix.navbake.msbuild.log;verbosity=normal;encoding=UTF-8"
        if ($LASTEXITCODE) {throw "NavBake build failed ($LASTEXITCODE)"}
        Write-Host "Built: $repo/out/x64/Release/EIRebuild64NavBake/EIRebuild64NavBake.exe"
    }
} finally {
    Write-Host "Elapsed: $($timer.Elapsed)"
    Stop-Transcript | Out-Null
}
