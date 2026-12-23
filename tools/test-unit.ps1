# Собирает и запускает модульные тесты. Описание: docs/testing/unit-tests.md. На Mac запускай tools/test-unit.sh.
# Работает в Windows PowerShell 5.1. Файл хранится в UTF-8 с BOM, иначе 5.1 испортит русские сообщения.
# Блока param нет: все аргументы уходят программе с тестами.
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot
try {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (!(Test-Path -LiteralPath $vswhere)) { throw 'Не найдена Visual Studio. Установка описана в BUILD.md.' }
    $vs = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.14.44.17.14.MFC -property installationPath
    if (!$vs) { throw 'Не найдена Visual Studio с набором MSVC 14.44, тем же, что для игры. Установка описана в BUILD.md.' }
    $vc = (Get-ChildItem "$vs/VC/Tools/MSVC/14.44.*" -Directory | Sort-Object { [version]$_.Name } -Descending | Select-Object -First 1).Name
    if (!$vc) { throw "В $vs нет набора MSVC 14.44" }
    foreach ($key in 'CL', '_CL_', 'LINK', '_LINK_') { [Environment]::SetEnvironmentVariable($key, $null, 'Process') }
    & "$vs\MSBuild\Current\Bin\amd64\MSBuild.exe" "$repo\tests\unit\UnitTests.vcxproj" /nologo /nr:false /m /v:quiet /clp:ErrorsOnly `
        /p:Configuration=Release /p:Platform=x64 /p:PreferredToolArchitecture=x64 "/p:VCToolsVersion=$vc"
    if ($LASTEXITCODE) { throw 'Тесты не собрались, причина выше.' }
} catch {
    Write-Host "ОШИБКА: $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}
[Console]::OutputEncoding = New-Object Text.UTF8Encoding($false)
& "$repo\out\unit-tests\unit-tests.exe" @args
exit $LASTEXITCODE
