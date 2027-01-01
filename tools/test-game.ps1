# Собирает движок, ставит его в тестовую копию игры и запускает. Описание: docs/testing/test-game.md.
# Работает в Windows PowerShell 5.1. Файл хранится в UTF-8 с BOM, иначе 5.1 испортит русские сообщения.
param(
    [string]$Game,
    [string]$Mod,
    [switch]$Check,
    [switch]$NoBuild,
    [switch]$NoRun,
    [switch]$Rollback,
    [switch]$Tracy,
    [switch]$ASan,
    [switch]$Diagnostics,
    [switch]$OldLoading,
    [switch]$OldData
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot
$settingsPath = Join-Path $PSScriptRoot 'test-game.user'
$release = Join-Path $repo 'out/x64/Release/EI_Rebuild'
# Сборка с AddressSanitizer лежит отдельно и ставится в игру вместе со своей библиотекой.
$output = if ($ASan) { Join-Path $repo 'out/x64/ASan/EI_Rebuild' } else { $release }
$asanDll = 'clang_rt.asan_dynamic-x86_64.dll'
$builtExe = Join-Path $output 'EIRebuild64.exe'
$bakerExe = Join-Path $repo 'out/x64/Release/EIRebuild64NavBake/EIRebuild64NavBake.exe'
$stampPath = Join-Path $repo $(if ($ASan) { 'out/test-game-build-asan.txt' } else { 'out/test-game-build.txt' })

function Say([string]$text) { Write-Host ''; Write-Host "== $text" -ForegroundColor Cyan }
function Warn([string]$text) { Write-Host "ВНИМАНИЕ: $text" -ForegroundColor Yellow }
function Test-File([string]$path) { Test-Path -LiteralPath $path -PathType Leaf }
function Test-Folder([string]$path) { Test-Path -LiteralPath $path -PathType Container }
function Get-Sha([string]$path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash }
function Write-Lines([string]$path, [string[]]$lines) { [IO.File]::WriteAllLines($path, $lines, (New-Object Text.UTF8Encoding($false))) }
function Clean-Path([string]$text) { if ($text) { $text.Trim().Trim('"', "'").Trim() } else { '' } }
function Ask([string]$question, [string]$option) {
    $answer = $null
    try { $answer = Read-Host $question } catch { Write-Verbose "$_" }
    $answer = Clean-Path $answer
    if (!$answer) { throw "Путь не указан. Повторите запуск или передайте его сразу: tools\test-game.cmd $option `"D:\путь`"" }
    $answer
}
function Remove-OwnFolder([string]$path) {
    if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path -Recurse -Force }
}
function Move-One([string]$from, [string]$to) {
    [IO.Directory]::CreateDirectory((Split-Path $to)) | Out-Null
    [IO.File]::Move($from, $to)
}

# Папка игры: <игра>/Engine64/EIRebuild64.exe. Принимаем и путь к Engine64, и путь к EXE.
function Resolve-Game([string]$path) {
    $full = [IO.Path]::GetFullPath($path)
    if (Test-File $full) { $full = Split-Path $full }
    if (!(Test-Folder $full)) { throw "Папка игры не найдена: $full" }
    $full = $full.TrimEnd('\', '/')
    if ((Split-Path $full -Leaf) -ieq 'Engine64') { $full = Split-Path $full }
    if (!(Test-Folder (Join-Path $full 'Engine64'))) {
        throw "В папке $full нет Engine64. Нужна отдельная тестовая копия x64, не эталон Дежавю. Если это она, создайте в ней пустую папку Engine64."
    }
    $full
}

# Тот же порядок, что в SelectHost (Game/Modding/ModRuntime.cpp), кроме ключа --mod.
function Find-SelectedMod([string]$root) {
    $candidates = @()
    foreach ($name in 'restarter64-settings.xml', 'restarter64-defaults.xml') {
        $file = Join-Path $root $name
        if (!(Test-File $file)) { continue }
        $xml = New-Object Xml.XmlDocument
        $xml.Load($file)
        foreach ($section in 'Settings', '') {
            foreach ($value in $xml.SelectNodes('/profile/value')) {
                if ($value.GetAttribute('section') -ieq $section -and $value.GetAttribute('name') -ieq 'AddonPath' -and $value.InnerText) {
                    $candidates += $value.InnerText
                }
            }
        }
        break
    }
    $config = Join-Path $root 'restarter.config'
    if (Test-File $config) {
        $line = Get-Content -LiteralPath $config | Where-Object { $_ -match '^\s*ModSel\s*=\s*(.+?)\s*$' } | Select-Object -First 1
        if ($line -match '=\s*(.+?)\s*$') { $candidates += $Matches[1].Trim('"') }
    }
    foreach ($candidate in $candidates) {
        $path = if ([IO.Path]::IsPathRooted($candidate)) { $candidate } else { Join-Path $root $candidate }
        if (Test-File $path) { $path = Split-Path $path }
        if (Test-File (Join-Path $path 'config.reg')) { return [IO.Path]::GetFullPath($path) }
    }
    ''
}

function Assert-NotRunning([string]$engine) {
    foreach ($process in @(Get-Process -Name 'EIRebuild64' -ErrorAction SilentlyContinue)) {
        $path = try { $process.Path } catch { '' }
        if (!$path -or $path.StartsWith($engine, [StringComparison]::OrdinalIgnoreCase)) {
            throw 'Игра ещё запущена. Закройте её и повторите команду.'
        }
    }
}

function Get-SourceLabel {
    $label = 'ревизия неизвестна, git не найден'
    if (Get-Command git -ErrorAction SilentlyContinue) {
        try {
            $sha = & git -C $repo rev-parse --short=8 HEAD
            $branch = & git -C $repo rev-parse --abbrev-ref HEAD
            $dirty = if (@(& git -C $repo status --porcelain --untracked-files=no).Count) { ', есть незакоммиченные правки' } else { '' }
            if ($sha) { $label = "$branch $sha$dirty" }
        } catch { Write-Verbose "$_" }
    }
    $label
}

function Show-BuildErrors([datetime]$since) {
    $logs = Join-Path $repo 'out/logs'
    if (!(Test-Folder $logs)) { return }
    $log = Get-ChildItem -LiteralPath $logs -Filter '*.msbuild.log' | Where-Object { $_.LastWriteTime -ge $since } |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if (!$log) { return }
    $found = @(Get-Content -LiteralPath $log.FullName -Encoding UTF8 | Where-Object { $_ -match '\berror [A-Z]+\d+' } |
        ForEach-Object { ($_ -replace '^\s*(\d+>)?\s*', '') } | Select-Object -Unique -First 5)
    if ($found.Count) { Write-Host 'Первые ошибки сборки:' -ForegroundColor Red; $found | ForEach-Object { Write-Host "  $_" } }
    Write-Host "Полный журнал: $($log.FullName)"
}

function Invoke-Build([string[]]$options) {
    $began = Get-Date
    & (Join-Path $PSScriptRoot 'build-local.cmd') @options
    if ($LASTEXITCODE -ne 0) {
        $code = $LASTEXITCODE
        Write-Host ''
        Show-BuildErrors $began
        throw "Сборка не прошла (код $code). Игра не изменена."
    }
}

# Что должно лежать в Engine64.
function Get-Payload {
    $files = New-Object Collections.Specialized.OrderedDictionary
    $files['EIRebuild64.exe'] = $builtExe
    $files['talent-prices.txt'] = Join-Path $repo 'Assets/rules/talent-prices.txt'
    $files['EIRebuild64.pdb'] = Join-Path $output 'EI_Rebuild.pdb'
    foreach ($name in 'EI.RenderResources.dll', 'EI.Renderer.dll', 'PhysXGpu_64.dll', 'nvngx_dlss.dll', 'nvngx_dlssg.dll', 'nvngx_dlssd.dll',
        'amd_fidelityfx_loader_dx12.dll', 'amd_fidelityfx_framegeneration_dx12.dll', 'amd_fidelityfx_upscaler_dx12.dll', 'D3D12/D3D12Core.dll') {
        $files[$name] = Join-Path $output $name
    }
    # Ресурсы рендера собираются один раз, для обеих сборок.
    $files['EI.RenderResources.dll'] = Join-Path $release 'EI.RenderResources.dll'
    if ($ASan) { $files[$asanDll] = Join-Path $output $asanDll }
    foreach ($name in 'avcodec-63.dll', 'avformat-63.dll', 'avutil-61.dll', 'swscale-10.dll', 'swresample-7.dll') {
        $files[$name] = Join-Path $repo "dependencies/ffmpeg/9.0.2/x64/bin/$name"
    }
    foreach ($name in $files.Keys) {
        if (!(Test-File $files[$name])) { throw "Нет файла сборки: $($files[$name]). Запустите команду без -NoBuild." }
    }
    $files
}

# Меняет файлы в Engine64 на файлы из $source, прежние складывает в $backup. При сбое возвращает всё как было.
function Install-Files([string[]]$names, [string]$source, [string]$engine, [string]$backup) {
    $saved = @(); $placed = @()
    try {
        foreach ($name in $names) {
            $target = Join-Path $engine $name
            if (Test-File $target) { Move-One $target (Join-Path $backup $name); $saved += $name }
            Move-One (Join-Path $source $name) $target; $placed += $name
        }
    } catch {
        $reason = $_.Exception.Message
        foreach ($name in $placed) { Move-One (Join-Path $engine $name) (Join-Path $source $name) }
        foreach ($name in $saved) { Move-One (Join-Path $backup $name) (Join-Path $engine $name) }
        throw "Не удалось заменить файлы, прежняя версия возвращена. Закройте игру и программы, которые держат её файлы. Причина: $reason"
    }
}

# Сборка с AddressSanitizer временная: место прежней версии для -Rollback она не занимает. $replaced это файлы, которые только что сняли
# с неё. В $backup уже лежит то, что стояло до неё, поэтому добавляем только то, чего там нет, а остальное удаляем.
function Merge-Backup([string]$replaced, [string]$backup) {
    if ((Test-Folder $replaced) -and (Test-Folder $backup)) {
        $prefix = (Get-Item -LiteralPath $replaced).FullName.Length + 1
        foreach ($file in @(Get-ChildItem -LiteralPath $replaced -Recurse -File)) {
            $name = $file.FullName.Substring($prefix)
            if ($name -ne $asanDll -and !(Test-File (Join-Path $backup $name))) { Move-One $file.FullName (Join-Path $backup $name) }
        }
    }
    Remove-OwnFolder $replaced
}

function Install-Build([string]$engine, [string]$incoming, [string]$backup) {
    $payload = Get-Payload
    Remove-OwnFolder $incoming
    $names = @()
    foreach ($name in $payload.Keys) {
        $target = Join-Path $engine $name
        if ((Test-File $target) -and (Get-Sha $target) -eq (Get-Sha $payload[$name])) { continue }
        $copy = Join-Path $incoming $name
        [IO.Directory]::CreateDirectory((Split-Path $copy)) | Out-Null
        [IO.File]::Copy($payload[$name], $copy)
        $names += $name
    }
    if (!$names.Count) { Write-Host 'В игре уже стоит эта сборка, файлы не менялись.'; return }
    $label = 'ревизия неизвестна'
    if (Test-File $stampPath) {
        $stamp = @(Get-Content -LiteralPath $stampPath -Encoding UTF8)
        if ($stamp.Count -ge 2 -and $stamp[0] -eq (Get-Sha $builtExe)) { $label = $stamp[1] }
    }
    Write-Lines (Join-Path $incoming 'build-info.txt') @($label)
    $names += 'build-info.txt'
    $installedDll = Join-Path $engine $asanDll
    if (Test-File $installedDll) {
        $replaced = "$backup.asan"
        Remove-OwnFolder $replaced
        try { Install-Files $names $incoming $engine $replaced } catch { Remove-OwnFolder $replaced; throw }
        Merge-Backup $replaced $backup
        if (!$ASan) { [IO.File]::Delete($installedDll) }
        Remove-OwnFolder $incoming
        Write-Host "Заменено файлов: $($names.Count). Сборка: $label"
        return
    }
    # Откат возвращает состояние перед последней заменой. Более старую копию удаляем только после успеха.
    $older = "$backup.old"
    Remove-OwnFolder $older
    if (Test-Folder $backup) { [IO.Directory]::Move($backup, $older) }
    try { Install-Files $names $incoming $engine $backup }
    catch {
        Remove-OwnFolder $backup
        if (Test-Folder $older) { [IO.Directory]::Move($older, $backup) }
        throw
    }
    Remove-OwnFolder $older
    Remove-OwnFolder $incoming
    $script:engineChanged = $true
    Write-Host "Заменено файлов: $($names.Count). Сборка: $label"
}

function Restore-Previous([string]$engine, [string]$incoming, [string]$backup) {
    if (!(Test-Folder $backup) -or !@(Get-ChildItem -LiteralPath $backup -Recurse -File).Count) { throw 'Прежней версии нет: команда ещё ни разу не заменяла движок в этой копии.' }
    Remove-OwnFolder $incoming
    [IO.Directory]::Move($backup, $incoming)
    $prefix = (Get-Item -LiteralPath $incoming).FullName.Length + 1
    $names = @(Get-ChildItem -LiteralPath $incoming -Recurse -File | ForEach-Object { $_.FullName.Substring($prefix) })
    try { Install-Files $names $incoming $engine $backup }
    catch { Remove-OwnFolder $backup; [IO.Directory]::Move($incoming, $backup); throw }
    Remove-OwnFolder $incoming
    # Библиотека AddressSanitizer уходит вместе со своей сборкой.
    if ($names -notcontains $asanDll -and (Test-File (Join-Path $engine $asanDll))) { Move-One (Join-Path $engine $asanDll) (Join-Path $backup $asanDll) }
    $info = Join-Path $engine 'build-info.txt'
    # У версии, которую ставили руками, описания нет.
    if ($names -notcontains 'build-info.txt') {
        if (Test-File $info) { Move-One $info (Join-Path $backup 'build-info.txt') }
        Write-Lines $info @('версия, стоявшая до первого запуска test-game')
    }
    Write-Host "Возвращена версия: $(@(Get-Content -LiteralPath $info -Encoding UTF8)[0])"
    Write-Host 'Повторный запуск с -Rollback вернёт новую.'
}

# Карты навигации мода: <мод>/Maps/Nav64. Прежние лежат рядом в Nav64.previous и возвращаются вместе с движком.
# Движок принимает только свою версию AlgorithmVersion, она записана в начале каждого файла .nav64.
function Get-NavigationVersion {
    $text = [IO.File]::ReadAllText((Join-Path $repo 'Navigation/Types.h'))
    if ($text -notmatch 'AlgorithmVersion\s*=\s*(\d+)') { throw 'В Navigation/Types.h не найден AlgorithmVersion.' }
    [uint32]$Matches[1]
}

function Test-NavigationStale([string]$folder, [string]$marker) {
    if (Test-File $marker) { return $true }
    if (!(Test-Folder $folder)) { return $true }
    $files = @(Get-ChildItem -LiteralPath $folder -Filter '*.nav64' -Recurse -File)
    if (!$files.Count) { return $true }
    $version = Get-NavigationVersion
    foreach ($file in $files) {
        $head = New-Object byte[] 16
        $stream = [IO.File]::OpenRead($file.FullName)
        try { $read = $stream.Read($head, 0, 16) } finally { $stream.Dispose() }
        if ($read -lt 16 -or [BitConverter]::ToUInt32($head, 12) -ne $version) { return $true }
    }
    $false
}

function Update-Navigation([string]$root, [string]$engine, [string]$modFolder, [string]$work, [string]$marker) {
    if (!(Test-File $bakerExe)) { throw 'Нет запекателя навигации. Запустите команду без -NoBuild.' }
    $current = Join-Path $modFolder 'Maps/Nav64'
    $previous = Join-Path $modFolder 'Maps/Nav64.previous'
    [IO.Directory]::CreateDirectory($work) | Out-Null
    # Метка живёт до успешного конца: прерванный пересчёт продолжится при следующем запуске.
    Write-Lines $marker @((Get-Date).ToString('s'))
    if ((Test-Folder $current) -and !(Test-Folder $previous)) { [IO.Directory]::Move($current, $previous) }
    # Запекателю нужны библиотеки движка, поэтому он запускается из Engine64.
    $exe = Join-Path $engine 'EIRebuild64NavBake.exe'
    [IO.File]::Copy($bakerExe, $exe, $true)
    $log = Join-Path $work 'navbake.log'
    Write-Host "Это надолго, компьютер будет занят. Можно прервать: следующий запуск продолжит. Журнал: $log"
    $started = Get-Date; $script:navDone = 0; $script:navFinished = $false
    $writer = New-Object IO.StreamWriter($log, $false, (New-Object Text.UTF8Encoding($false)))
    try {
        & $exe --game-root $root --mod $modFolder --all --output-root $modFolder --report-root $work | ForEach-Object {
            $writer.WriteLine($_)
            if ($_ -match '^MAP_DONE mpr=(\S+)( mob=\S+ variant=ice)?') { $script:navDone++; Write-Host "  $($script:navDone). $($Matches[1])$(if ($Matches[2]) { ', замёрзшее озеро' })" }
            elseif ($_ -match '^BAKE_(BEGIN|DONE)') { Write-Host "  $_"; $script:navFinished = $Matches[1] -eq 'DONE' }
        }
        $code = $LASTEXITCODE
    } finally { $writer.Dispose() }
    # 5: в списке карт мода есть карта без файлов. Играть это не мешает.
    if ($code -eq 5) { Warn 'у части карт из списка мода нет файлов, они пропущены (строки MAP_MISSING выше).' }
    elseif ($code -eq 4 -and $script:navFinished) {
        # Остальные карты готовы. Метка остаётся, и следующий запуск повторит только неудачные.
        Warn 'часть карт не пересчиталась (строки MAP_ERROR выше). Зайти в них нельзя, на остальных играть можно. Пришлите эти строки.'
        return
    }
    elseif ($code -ne 0) { throw "Навигация не пересчитана (код $code, причина в строке BAKE_ERROR выше). Прежние движок и навигацию вернёт tools\test-game.cmd -Rollback" }
    [IO.File]::Delete($marker)
    Write-Host ('Навигация пересчитана за {0:0.0} мин.' -f ((Get-Date) - $started).TotalMinutes)
}

function Restore-Navigation([string]$modFolder, [string]$marker) {
    $current = Join-Path $modFolder 'Maps/Nav64'
    $previous = Join-Path $modFolder 'Maps/Nav64.previous'
    if (!(Test-Folder $previous)) { return }
    $swap = Join-Path $modFolder 'Maps/Nav64.swap'
    # Недосчитанный набор не храним: его нельзя отличить от целого.
    if (Test-File $marker) { Remove-OwnFolder $current }
    if (Test-Folder $current) { [IO.Directory]::Move($current, $swap) }
    [IO.Directory]::Move($previous, $current)
    if (Test-Folder $swap) { [IO.Directory]::Move($swap, $previous) }
    if (Test-File $marker) { [IO.File]::Delete($marker) }
    Write-Host 'Возвращена и навигация карт этой версии.'
}

# Данные игры из Assets: собираем и кладём в корень папки мода, где игра ищет их раньше, чем в res/database.res и lua.
# Файлы мода не меняются. Подробно: docs/architecture/game-data.md.
function Test-DotnetSdk([string]$exe) {
    foreach ($line in @(& $exe --list-sdks)) { if ($line -match '^(\d+)\.' -and [int]$Matches[1] -ge 10) { return $true } }
    $false
}

function Find-Dotnet {
    $own = Join-Path $repo 'dependencies/dotnet/dotnet.exe'
    $installed = Get-Command dotnet -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    foreach ($exe in @($(if ($installed) { $installed.Source }), $own)) {
        if ($exe -and (Test-File $exe) -and (Test-DotnetSdk $exe)) { return $exe }
    }
    ''
}

function Get-Dotnet {
    $exe = Find-Dotnet
    if ($exe) { return $exe }
    $folder = Join-Path $repo 'dependencies/dotnet'
    Write-Host 'Для сборки данных нужен .NET SDK 10, на компьютере его нет. Скачиваю в dependencies/dotnet, это один раз, около 300 МБ.'
    [IO.Directory]::CreateDirectory($folder) | Out-Null
    $script = Join-Path $folder 'dotnet-install.ps1'
    try {
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -Uri 'https://dot.net/v1/dotnet-install.ps1' -OutFile $script -UseBasicParsing
        & $script -Channel 10.0 -InstallDir $folder -NoPath | Out-Host
    } catch { throw "Не удалось скачать .NET SDK 10. Поставьте его сами с https://dotnet.microsoft.com/download и повторите. Причина: $($_.Exception.Message)" }
    $exe = Find-Dotnet
    if (!$exe) { throw 'После скачивания .NET SDK 10 не найден. Поставьте его сами с https://dotnet.microsoft.com/download и повторите.' }
    $exe
}

function Invoke-AssetToolbox([string]$dotnet, [string[]]$arguments, [string]$failure) {
    & $dotnet (Join-Path $repo 'out/AssetToolbox/bin/Release/net10.0/EIRebuild64.AssetToolbox.dll') @arguments --root $repo | Out-Host
    if ($LASTEXITCODE -ne 0) { throw $failure }
}

function Build-AssetToolbox {
    $dotnet = Get-Dotnet
    $env:DOTNET_CLI_TELEMETRY_OPTOUT = '1'; $env:DOTNET_NOLOGO = '1'
    $log = @(& $dotnet build (Join-Path $repo 'tools/AssetToolbox/AssetToolbox.csproj') -c Release -v quiet)
    if ($LASTEXITCODE -ne 0) { $log | Select-Object -Last 15 | Out-Host; throw 'Сборщик данных не собрался, строки выше. Игра не изменена.' }
    $dotnet
}

# Отчёты пишет сама игра: Game/Diagnostics/ASanReporting64.inl.
function Show-MemoryReports([string]$logs, [datetime]$began, [string[]]$journals) {
    $active = $false
    foreach ($journal in $journals) { foreach ($line in [IO.File]::ReadLines($journal)) { if ($line.Contains('SESSION asan_reporting')) { $active = $true; break } } }
    if (!$active) { Warn 'проверка памяти не включилась: в журнале нет строки SESSION asan_reporting. Пришлите журнал.' }
    $folder = Join-Path $logs 'asan'
    $files = @()
    if (Test-Folder $folder) { $files = @(Get-ChildItem -LiteralPath $folder -Filter '*.txt' | Where-Object { $_.LastWriteTime -ge $began -and $_.Length } | Sort-Object Name) }
    $count = 0
    foreach ($file in $files) { if ($file.Name -like 'asan-*') { foreach ($line in [IO.File]::ReadLines($file.FullName)) { if ($line.Contains('= ASAN REPORT =')) { $count++ } } } }
    if ($count) { Warn "разных ошибок памяти: $count. Пришлите файлы ниже и журнал." }
    elseif ($files.Count) { Warn 'отчёт об ошибках памяти есть, но не разобран. Пришлите файлы ниже и журнал.' }
    elseif ($active) { Write-Host 'Ошибок памяти не найдено.' }
    foreach ($file in $files) { Write-Host "Отчёт: $($file.FullName)" }
}

function Start-Game([string]$root, [string]$engine, [string]$modArgument) {
    $start = New-Object Diagnostics.ProcessStartInfo
    $start.FileName = Join-Path $engine 'EIRebuild64.exe'
    $start.WorkingDirectory = $root
    $start.UseShellExecute = $false
    $arguments = @()
    if ($modArgument) { $arguments += "--mod `"$modArgument`"" }
    if ($Diagnostics) { $arguments += '--diagnostics' }
    if ($OldLoading) { $arguments += '--old-loading-screen' }
    $start.Arguments = $arguments -join ' '
    $began = (Get-Date).AddSeconds(-1)
    $process = [Diagnostics.Process]::Start($start)
    Write-Host 'Игра запущена. Когда закончите, выйдите из неё, здесь появится итог по журналу.'
    if ($Diagnostics) { Write-Host 'Диагностика включена: каждые 5 секунд в журнал пишутся замеры.' }
    $process.WaitForExit()
    $code = $process.ExitCode
    $logs = Join-Path $root 'Logs64'
    $journals = @()
    if (Test-Folder $logs) {
        # Длинный сеанс состоит из нескольких файлов: journal-...log, затем .part02.log и дальше.
        $journals = @(Get-ChildItem -LiteralPath $logs -Filter 'journal-*.log' | Where-Object { $_.LastWriteTime -ge $began } | Sort-Object Name)
    }
    Say 'Итог'
    Write-Host ('Игра закрылась через {0:0.0} мин, код выхода {1}.' -f ((Get-Date) - $began).TotalMinutes, $code)
    if ($journals.Count) {
        # Журнал с диагностикой занимает десятки мегабайт, конвейер Get-Content читал бы его слишком долго.
        $bad = @(foreach ($journal in $journals) { foreach ($line in [IO.File]::ReadLines($journal.FullName)) {
            if ($line -cmatch '^\S+ g=\d+ (ERROR \S+|SAVE load_failed|SESSION (mod_required|render_resources_missing)) ') { $line }
        } })
        if ($bad.Count) {
            Warn "ошибок в журнале: $($bad.Count). Первые:"
            $bad | Select-Object -First 5 | ForEach-Object { Write-Host "  $($_.Substring(0, [Math]::Min(300, $_.Length)))" }
        } else { Write-Host 'Ошибок в журнале нет.' }
        foreach ($journal in $journals) { Write-Host "Журнал: $($journal.FullName)" }
        if ($ASan) { Show-MemoryReports $logs $began @($journals | ForEach-Object { $_.FullName }) }
    } else { Warn "новый журнал в $logs не появился, игра не дошла до запуска." }
    if ($code -ne 0) {
        Warn 'игра завершилась с ошибкой. Вернуть прежнюю версию движка: tools\test-game.cmd -Rollback'
        if (!$OldData) { Write-Host 'Проверить, не в данных ли дело: tools\test-game.cmd -NoBuild -OldData' }
    }
    $code
}

try {
    if ($Diagnostics -and ($Check -or $NoRun)) { throw 'Ключ -Diagnostics нужен для запуска игры, с -Check и -NoRun он не сочетается.' }
    if ($OldData -and $Check) { throw 'Ключ -OldData убирает наши данные из мода, с -Check он не сочетается.' }
    if ($Rollback -and ($Check -or $NoBuild -or $Tracy -or $ASan)) { throw 'Ключ -Rollback нельзя сочетать с -Check, -NoBuild, -Tracy и -ASan.' }
    if ($ASan -and $Tracy) { throw 'Ключ -ASan нельзя сочетать с -Tracy.' }
    $saved = @{ game = ''; mod = '' }
    if (Test-File $settingsPath) {
        try {
            $json = [IO.File]::ReadAllText($settingsPath) | ConvertFrom-Json
            $saved.game = [string]$json.game; $saved.mod = [string]$json.mod
        } catch { throw "Не читается файл настроек $settingsPath. Удалите его, команда спросит пути заново." }
    }

    Say 'Тестовая копия игры'
    $wanted = Clean-Path $Game
    if (!$wanted) { $wanted = $saved.game }
    if (!$wanted) { $wanted = Ask 'Папка тестовой копии игры (в ней лежит Engine64)' '-Game' }
    $root = Resolve-Game $wanted
    $engine = Join-Path $root 'Engine64'
    $incoming = Join-Path $root 'Engine64.new'
    $backup = Join-Path $root 'Engine64.previous'
    if ($saved.game -and $saved.game -ne $root -and !$Mod) { $saved.mod = '' }

    # Сохранённый здесь мод важнее выбранного в ReStarter64: игра получит его ключом --mod.
    $modArgument = Clean-Path $Mod
    if (!$modArgument) { $modArgument = $saved.mod }
    $modFolder = $modArgument
    $modSource = 'выбран для test-game'
    if (!$modFolder) { $modFolder = Find-SelectedMod $root; $modSource = 'выбран в ReStarter64' }
    if (!$modFolder) {
        Write-Host 'Мод в настройках игры не выбран.'
        $modFolder = $modArgument = Ask 'Папка мода (в ней лежит config.reg)' '-Mod'
        $modSource = 'выбран для test-game'
    }
    if (![IO.Path]::IsPathRooted($modFolder)) { $modFolder = Join-Path $root $modFolder }
    $modFolder = [IO.Path]::GetFullPath($modFolder).TrimEnd('\', '/')
    if (!(Test-File (Join-Path $modFolder 'config.reg'))) { throw "В папке мода нет config.reg: $modFolder" }
    if ($modArgument) { $modArgument = $modFolder }
    Write-Lines $settingsPath @(@{ game = $root; mod = $modArgument } | ConvertTo-Json)
    Write-Host "Игра: $root"
    Write-Host "Мод:  $modFolder ($modSource)"

    $ini = Join-Path $modFolder 'config/ai.ini'; $reg = Join-Path $modFolder 'config/ai.reg'
    if ((Test-File $ini) -and (Test-File $reg) -and (Get-Item -LiteralPath $ini).LastWriteTime -gt (Get-Item -LiteralPath $reg).LastWriteTime) {
        Warn 'config\ai.ini мода новее, чем ai.reg. Игра читает только ai.reg: если меняли ai.ini, пересоберите его через ini2reg.exe.'
    }
    foreach ($name in 'eid3d_materials/classes.json', 'eid3d_hosted/hosted_plants.bin') {
        if (!(Test-File (Join-Path $engine $name))) { Warn "нет Engine64/$name. Игра запустится, но картинка будет беднее. Возьмите папку из рабочей установки." }
    }
    Assert-NotRunning $engine

    $navWork = Join-Path $root 'NavBake64'
    $navMarker = Join-Path $navWork 'incomplete.txt'
    if ($Rollback) {
        Say 'Возврат прежней версии'
        Restore-Previous $engine $incoming $backup
        Restore-Navigation $modFolder $navMarker
    } else {
        $navStale = Test-NavigationStale (Join-Path $modFolder 'Maps/Nav64') $navMarker
        if (!$OldData) {
            Say 'Данные игры'
            if ($Check) {
                if (!(Find-Dotnet)) { Write-Host '.NET SDK 10 не найден. При запуске без -Check он скачается в dependencies/dotnet.' }
            } else {
                # Собираем до движка: ошибка в данных видна сразу, а не после долгой сборки.
                $dotnet = Build-AssetToolbox
                Invoke-AssetToolbox $dotnet @('build') 'Ошибка в данных, список выше. Игра не изменена.'
            }
        }
        if ($navStale) { Write-Host 'Навигация карт сделана для другой версии движка или не досчитана. После сборки она будет пересчитана.' }
        if (!$NoBuild) {
            $label = Get-SourceLabel
            Say "Сборка: $label"
            $options = @()
            if ($Tracy) { $options += '-Tracy' }
            if ($navStale -and !$ASan) { $options += '-NavBake' }
            if ($ASan) { $options += '-ASan' }
            if ($Check) { $options += '-Check' }
            if ($ASan -and $navStale -and !$Check) {
                # Карты считает обычный запекатель, а он собирается из файлов обычной сборки. С проверкой памяти это шло бы намного дольше.
                Write-Host 'Сначала обычная сборка: она нужна, чтобы пересчитать карты. Потом сборка с AddressSanitizer.'
                Invoke-Build @('-NavBake')
            }
            Invoke-Build $options
            if (!$Check) {
                if ($ASan) { $label += ', AddressSanitizer' }
                if (!(Test-File $builtExe)) { throw "Сборка завершилась, но нет файла $builtExe" }
                Write-Lines $stampPath @((Get-Sha $builtExe), "$label, собрано $(Get-Date -Format 'dd.MM.yyyy HH:mm')")
            }
        }
        if ($Check) { Say 'Всё готово к сборке и запуску. Файлы игры не менялись.'; exit 0 }
        Say 'Установка в игру'
        Assert-NotRunning $engine
        if ($navStale -and !(Test-File $bakerExe)) { throw 'Нет запекателя навигации. Запустите команду без -NoBuild.' }
        $script:engineChanged = $false
        Install-Build $engine $incoming $backup
        if (!$OldData) {
            Invoke-AssetToolbox $dotnet @('install', $modFolder) 'Данные не установлены, причина выше. Поиграть на базе мода: tools\test-game.cmd -NoBuild -OldData'
        }
        # Nav64.previous всегда парная к Engine64.previous. Прежняя пара больше не нужна.
        if ($script:engineChanged -and !(Test-File $navMarker)) { Remove-OwnFolder (Join-Path $modFolder 'Maps/Nav64.previous') }
        if ($navStale) {
            Say 'Пересчёт навигации карт'
            Update-Navigation $root $engine $modFolder $navWork $navMarker
        }
    }
    if ($OldData) {
        Say 'Возврат базы мода'
        Invoke-AssetToolbox (Build-AssetToolbox) @('remove', $modFolder) 'Наши данные не убраны, причина выше.'
        Write-Host 'Запуск без -OldData снова поставит наши данные.'
    }
    if ($NoRun) { Say 'Готово. Игра не запускалась.'; exit 0 }
    Say 'Запуск'
    if ((Start-Game $root $engine $modArgument) -ne 0) { exit 1 }
    exit 0
} catch {
    Write-Host ''
    Write-Host "ОШИБКА: $($_.Exception.Message)" -ForegroundColor Red
    Write-Host "(test-game.ps1, строка $($_.InvocationInfo.ScriptLineNumber))"
    exit 1
}
