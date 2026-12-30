# Убирает объектные файлы, которые старше своего исходника или любого подключённого заголовка. Описание: BUILD.md, «Обычная сборка».
# MSBuild решает, что пересобрать, по своим журналам .tlog. Если запись о файле в журнале неполная, он молча оставляет старый
# объектный файл. Когда в заголовке сменился состав класса, такая игра собирается без ошибок и падает при запуске.
# Поэтому список заголовков здесь берётся из самих исходников, а не из журналов. Файл хранится в UTF-8 с BOM.

# Один путь для слов «такой заголовок»: нижний регистр, прямая черта, без ./ и ../ в начале.
function Get-IncludeTail([string]$include) {
    $include.Replace('\', '/').ToLowerInvariant() -replace '^(\.{1,2}/)+', ''
}

function Get-StaleObjects([string]$RepoRoot) {
    $root = [IO.Path]::GetFullPath($RepoRoot).TrimEnd('\', '/')
    $sources = @{}; $headers = @{}
    $skip = '.git', '.idea', '.vs', 'out', 'obj', 'dependencies', 'Assets', 'docs'
    $folders = @($root) + @([IO.Directory]::GetDirectories($root) | Where-Object { $skip -notcontains [IO.Path]::GetFileName($_) })
    foreach ($folder in $folders) {
        $depth = if ($folder -eq $root) { [IO.SearchOption]::TopDirectoryOnly } else { [IO.SearchOption]::AllDirectories }
        foreach ($file in [IO.Directory]::GetFiles($folder, '*', $depth)) {
            $extension = [IO.Path]::GetExtension($file).ToLowerInvariant()
            $table = if ('.c', '.cc', '.cpp' -contains $extension) { $sources } elseif ('.h', '.hpp', '.inl', '.inc' -contains $extension) { $headers } else { continue }
            $key = if ($table -eq $sources) { [IO.Path]::GetFileNameWithoutExtension($file) } else { [IO.Path]::GetFileName($file) }
            $key = $key.ToLowerInvariant()
            if (!$table.ContainsKey($key)) { $table[$key] = New-Object Collections.Generic.List[string] }
            $table[$key].Add($file)
        }
    }

    $pattern = New-Object Text.RegularExpressions.Regex '(?m)^[ \t]*#[ \t]*include[ \t]*["<]([^">\r\n]+)[">]', 'Compiled'
    $direct = @{}; $written = @{}
    # Заголовок рядом с файлом берётся точно, как у компилятора. Иначе подходят все с таким же концом пути:
    # лишний файл стоит одной лишней пересборки, а пропущенный стоил бы вылета.
    function Get-Direct([string]$file) {
        if ($direct.ContainsKey($file)) { return }
        $found = New-Object Collections.Generic.List[string]
        foreach ($match in $pattern.Matches([IO.File]::ReadAllText($file))) {
            $include = $match.Groups[1].Value.Replace('\', '/')
            $near = [IO.Path]::GetFullPath((Join-Path ([IO.Path]::GetDirectoryName($file)) $include))
            $tail = Get-IncludeTail $include
            $same = $headers[$tail.Substring($tail.LastIndexOf('/') + 1)]
            if (!$same) { if ([IO.File]::Exists($near)) { $found.Add($near) }; continue }
            $exact = @($same | Where-Object { $_ -eq $near })
            if ($exact.Count) { $found.Add($exact[0]); continue }
            foreach ($candidate in $same) { if ($candidate.Replace('\', '/').ToLowerInvariant().EndsWith("/$tail")) { $found.Add($candidate) } }
        }
        $direct[$file] = $found
        $written[$file] = [IO.File]::GetLastWriteTimeUtc($file)
    }

    $objectFolders = @()
    foreach ($base in 'out/obj/x64/Release', 'out/obj/x64/ASan', 'obj') {
        $base = Join-Path $root $base
        if (![IO.Directory]::Exists($base)) { continue }
        # CL.read есть только у проектов, которые компилирует сам MSBuild. LuaJIT собирает свой сценарий, его не трогаем.
        foreach ($log in [IO.Directory]::GetFiles($base, 'CL.read.*.tlog', [IO.SearchOption]::AllDirectories)) {
            $objectFolders += [IO.Path]::GetDirectoryName([IO.Path]::GetDirectoryName($log))
        }
    }
    foreach ($folder in @($objectFolders | Sort-Object -Unique)) {
        foreach ($object in [IO.Directory]::GetFiles($folder, '*.obj')) {
            $name = [IO.Path]::GetFileNameWithoutExtension($object).ToLowerInvariant()
            $files = $sources[$name]
            # Navigation_Query.obj собран из Navigation/Query.cpp.
            if (!$files -and $name.Contains('_')) { $files = $sources[$name.Substring($name.IndexOf('_') + 1)] }
            if (!$files) { continue }
            $built = [IO.File]::GetLastWriteTimeUtc($object)
            $seen = New-Object Collections.Generic.HashSet[string]
            $queue = New-Object Collections.Generic.Stack[string]
            foreach ($file in $files) { if ($seen.Add($file)) { $queue.Push($file) } }
            while ($queue.Count) {
                $file = $queue.Pop()
                Get-Direct $file
                if ($written[$file] -gt $built) { $object; break }
                foreach ($next in $direct[$file]) { if ($seen.Add($next)) { $queue.Push($next) } }
            }
        }
    }
}

function Remove-StaleObjects([string]$RepoRoot) {
    $stale = @(Get-StaleObjects $RepoRoot)
    foreach ($object in $stale) { [IO.File]::Delete($object) }
    if ($stale.Count) { Write-Host "Исходники или заголовки новее прошлой сборки, пересобираю файлов: $($stale.Count)." }
}
