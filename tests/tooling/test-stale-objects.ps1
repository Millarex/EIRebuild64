# Проверяет tools/stale-objects.ps1 на маленьком дереве. Подходит PowerShell 5.1 и 7.
param([Parameter(Mandatory=$true)][string]$FixtureRoot)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../tools/stale-objects.ps1')
if ([IO.Directory]::Exists($FixtureRoot)) { throw 'Нужна новая папка.' }
$before = [DateTime]::UtcNow.AddDays(-2); $build = $before.AddDays(1); $after = $build.AddHours(1)
$objects = 'out/obj/x64/Release/EI_Rebuild'
function Put([string]$path, [string]$text, [DateTime]$time) {
    $full = Join-Path $FixtureRoot $path
    [void][IO.Directory]::CreateDirectory((Split-Path $full))
    [IO.File]::WriteAllText($full, $text); [IO.File]::SetLastWriteTimeUtc($full, $time)
}
function Touch([string]$path, [DateTime]$time) { [IO.File]::SetLastWriteTimeUtc((Join-Path $FixtureRoot $path), $time) }
function Expect([string]$what, [string[]]$names) {
    $actual = @(Get-StaleObjects $FixtureRoot | ForEach-Object { [IO.Path]::GetFileName($_) } | Sort-Object) -join ' '
    if ($actual -cne ((@($names) | Sort-Object) -join ' ')) { throw "${what}: ожидались «$names», получены «$actual»" }
}
Put 'Game/OwnedRender/E3Combat.cpp' "#include `"../../stdafx.h`"`n  # include `"../Units/UnitServer.h`"`n" $before
Put 'Game/Units/UnitServer.h' "#pragma once`n#include `"AI\aiUnitLogic.h`"`n" $before
Put 'Game/AI/aiUnitLogic.h' "#include `"../Units/UnitServer.h`"`n" $before
Put 'Game/UI/Menu.cpp' "#include `"Menu.h`"`n#include <string>`n" $before
Put 'Game/UI/Menu.h' '' $before
Put 'external/other/Menu.h' '' $before
Put 'Navigation/Query.cpp' "#include `"Types.h`"`n" $before
Put 'Navigation/Types.h' '' $before
Put 'stdafx.h' '' $before
Put 'tools/luajit/lj_api.c' '' $after
foreach ($name in 'E3Combat', 'Menu', 'Navigation_Query', 'NoSource') { Put "$objects/$name.obj" '' $build }
# Журнал MSBuild ничего не знает о заголовках: так было при вылете 28.12.2026.
Put "$objects/EI_Rebuild.tlog/CL.read.1.tlog" '' $build
Put 'out/obj/x64/Release/luajit/lj_api.obj' '' $build

Expect 'всё свежее' @()
Touch 'Game/AI/aiUnitLogic.h' $after
Expect 'заголовок через заголовок, с круговым подключением' @('E3Combat.obj')
Touch 'Game/AI/aiUnitLogic.h' $before; Touch 'Navigation/Types.h' $after
Expect 'объектный файл с приставкой' @('Navigation_Query.obj')
Touch 'Navigation/Types.h' $before; Touch 'external/other/Menu.h' $after
Expect 'одноимённый чужой заголовок' @()
Touch 'Game/UI/Menu.cpp' $after
Expect 'сам исходник' @('Menu.obj')
# Сборка с AddressSanitizer лежит отдельно, но заголовки у неё те же.
Put 'out/obj/x64/ASan/EI_Rebuild/E3Combat.obj' '' $build
Put 'out/obj/x64/ASan/EI_Rebuild/EI_Rebuild.tlog/CL.read.1.tlog' '' $build
Touch 'Game/UI/Menu.cpp' $before; Touch 'stdafx.h' $after
Expect 'обе сборки' @('E3Combat.obj', 'E3Combat.obj')
[IO.File]::Delete((Join-Path $FixtureRoot 'out/obj/x64/ASan/EI_Rebuild/E3Combat.obj'))
Touch 'stdafx.h' $before; Touch 'Game/UI/Menu.cpp' $after
Remove-StaleObjects $FixtureRoot
if ([IO.File]::Exists((Join-Path $FixtureRoot "$objects/Menu.obj")) -or ![IO.File]::Exists((Join-Path $FixtureRoot "$objects/E3Combat.obj"))) { throw 'Удалено не то' }
Expect 'после удаления' @()
Write-Output "PASS PowerShell $($PSVersionTable.PSVersion): устаревшие объектные файлы"
